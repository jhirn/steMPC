package main

// The link to the controller script (../plugin/script/stempc.lua), the only way into the project's sample pool.

import (
	"bufio"
	"context"
	"encoding/hex"
	"errors"
	"fmt"
	"log"
	"os"
	"os/exec"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"time"
)

var errNoScript = errors.New("restart MPC once, then press ADD TO POOL")

// a job is a line of Lua: loadfile is the only way MPC leaves scripts to read a file
func jobFile(text string) string { return "return \"" + text + "\"\n" }

var noJob = jobFile("0;end")

// heard takes a line the script printed: "stempc: answer <id>;<n>;<note>;end", or before that "stempc: part <id>;<text>". Unasked, "stempc: pool"
// says that the pool changed.
func (s *service) heard(line string) {
	kind, rest, _ := strings.Cut(strings.TrimPrefix(line, "stempc: "), " ")
	f := strings.Split(strings.TrimSpace(rest), ";")
	s.ear.Lock()
	defer s.ear.Unlock()
	switch {
	case kind == "pool": // it changed; before a plugin was opened nobody needs to know
		if s.listening.Load() && f[0] == "opened" {
			go s.opened()
		} else if s.listening.Load() {
			go s.readPool()
		}
	case kind == "part" && len(f) == 2 && f[0] == s.job:
		s.parts = append(s.parts, f[1])
	case kind == "answer" && len(f) == 4 && f[0] == s.job && f[3] == "end":
		if n, err := strconv.Atoi(f[1]); err == nil && s.answer != nil {
			s.answer <- n
			s.answer = nil
		}
	}
}

// listen follows MPC's output in the system log, for heard.
func (s *service) listen() {
	for {
		c := exec.Command("journalctl", "-f", "-n", "0", "-o", "cat", "-u", "acvs", "-u", "inmusic-mpc")
		c.SysProcAttr = childOf()
		out, err := c.StdoutPipe()
		if err == nil {
			err = c.Start()
		}
		if err == nil {
			l := bufio.NewScanner(out)
			l.Buffer(nil, 1<<20)
			for l.Scan() {
				if strings.HasPrefix(l.Text(), "stempc: ") {
					s.heard(l.Text())
				}
			}
			c.Process.Kill()
			err = c.Wait()
		}
		log.Print("reading MPC's log: ", err)
		time.Sleep(5 * time.Second)
	}
}

// ask leaves a job for the controller script and waits for its answer: a number and, for "list", text.
func (s *service) ask(ctx context.Context, what string, files []made, wait time.Duration) (int, string, error) {
	s.asking.Lock()
	defer s.asking.Unlock()
	s.jobs++
	id := fmt.Sprintf("%d-%d", time.Now().Unix(), s.jobs)
	job := id + ";" + what
	for _, f := range files {
		job += ";" + hex.EncodeToString([]byte(f.Path)) + ":" + hex.EncodeToString([]byte(f.Name))
	}
	answer := make(chan int, 1)
	s.ear.Lock()
	s.job, s.answer, s.parts = id, answer, nil
	s.ear.Unlock()
	file := filepath.Join(s.script, "pool-job")
	if err := writeAtomic(file, jobFile(job+";end")); err != nil {
		return 0, "", err
	}
	defer writeAtomic(file, noJob)
	select {
	case <-ctx.Done():
		return 0, "", ctx.Err()
	case n := <-answer:
		s.ear.Lock()
		defer s.ear.Unlock()
		return n, strings.Join(s.parts, "|"), nil
	case <-time.After(wait):
	}
	return 0, "", errNoScript
}

func (s *service) setLink(ok bool) {
	link, off := -1, ""
	if ok {
		link = 1
	} else {
		off = turnedOff()
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if link != s.link || off != s.setting {
		s.link, s.setting = link, off
		if s.cancel == nil && s.phase == "ready" {
			s.settle()
		}
		s.publish()
	}
}

// checkLink finds out, while the plugin is open and nothing runs, whether MPC has loaded the controller script, so the
// screen can say so before a split rather than after it.
func (s *service) checkLink() {
	s.mu.Lock()
	want := s.link != 1 && s.cancel == nil && time.Since(s.seen) < 10*time.Second
	s.mu.Unlock()
	if want {
		_, _, err := s.ask(context.Background(), "ping", nil, 2*time.Second)
		s.setLink(err == nil)
		if err == nil {
			s.readPool()
		}
	}
}

var scriptFiles = []string{"stempc.lua", "stempc.ini"}

// settingsFiles are where MPC keeps its list of plugins, as in Open MPC's installer.
var settingsFiles = []string{"/media/az01-internal/Settings/*/MPC.settings", "/data/Settings/*/MPC.settings"}

// turnedOff is the setting steMPC needs that is off in MPC's preferences; "" when none is, or when it can't tell.
func turnedOff() string {
	for _, g := range settingsFiles {
		l, _ := filepath.Glob(g)
		for _, f := range l {
			b, _ := os.ReadFile(f)
			for _, x := range [][2]string{{"Enabled", "Enable Enhancements"}, {"UnverifiedControllerScripts", "Unverified Controller Scripts"}} {
				if strings.Contains(string(b), `<VALUE name="Enhancements.`+x[0]+`" val="0"/>`) {
					return x[1]
				}
			}
		}
	}
	return ""
}

// uninstalled is whether MPC's list of plugins no longer has steMPC. An update leaves it there. When in doubt it is false.
func uninstalled() bool {
	seen := false
	for _, g := range settingsFiles {
		l, _ := filepath.Glob(g)
		for _, f := range l {
			b, err := os.ReadFile(f)
			if err != nil || !strings.Contains(string(b), "</PROPERTIES>") || strings.Contains(string(b), ` uid="53744d70"`) {
				return false
			}
			seen = true
		}
	}
	return seen
}

// cleanUp removes what an uninstall leaves behind: the models, wherever they are, the settings and the controller script. Open
// MPC's own tools keep a plugin's models folder; the uninstaller in our zip (tools/release/finish_zip.py) does the same as this. Only our own files go. The stems are the user's, and stay.
func (s *service) cleanUp() {
	s.removeScript()
	ours := fileNames(models) // the user's own stay
	for n := range fileNames(slices.DeleteFunc(slices.Clone(s.models), func(m model) bool { return m.own })) {
		ours[n] = true
	}
	for _, d := range s.shelves() {
		for n := range ours {
			for _, e := range []string{"", ".part", ".gen1", ".new"} {
				os.Remove(filepath.Join(d, n+e))
			}
		}
		for _, f := range []string{"in-use", "settings", "own.json"} {
			os.Remove(filepath.Join(d, f))
		}
		os.Remove(d) // this and the next only when empty
	}
	os.Remove(s.dir)
}

// removeScript takes our own files out of MPC's Devices folder, after the plugin was uninstalled.
func (s *service) removeScript() {
	for _, f := range append([]string{"pool-job"}, scriptFiles...) {
		os.Remove(filepath.Join(s.script, f))
	}
	os.Remove(s.script) // only when empty
}

type exeState int

const (
	exeSame exeState = iota
	exeReplaced
	exeGone
)

// exeNow tells whether the plugin was updated or taken away under the running service. It counts as gone only while the folder
// above it is there: a drive that was pulled out is not an uninstall.
func exeNow(exe string, was os.FileInfo) exeState {
	now, err := os.Stat(exe)
	switch {
	case err == nil && now.Size() == was.Size() && now.ModTime().Equal(was.ModTime()):
		return exeSame
	case err == nil:
		return exeReplaced
	}
	if _, err := os.Stat(filepath.Dir(filepath.Dir(exe))); err != nil {
		return exeSame
	}
	return exeGone
}

// installScript puts the controller script into MPC's Devices folder. MPC loads it the next time it starts.
func (s *service) installScript() error {
	for _, root := range []string{"/nvme", "/storage", "/data/UserData", "/sdcard"} {
		if _, err := os.Stat(root); err == nil && s.script == "" {
			s.script = filepath.Join(root, "MPC Documents", "Devices", "steMPC")
		}
	}
	if err := os.MkdirAll(s.script, 0755); err != nil {
		return err
	}
	for _, f := range scriptFiles {
		b, err := os.ReadFile(filepath.Join(s.dir, "script", f))
		if err != nil {
			return err
		}
		if have, _ := os.ReadFile(filepath.Join(s.script, f)); string(have) != string(b) {
			if err := writeAtomic(filepath.Join(s.script, f), string(b)); err != nil {
				return err
			}
		}
	}
	return writeAtomic(filepath.Join(s.script, "pool-job"), noJob)
}
