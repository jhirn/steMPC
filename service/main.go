// stemmerd: steMPC's background service. It downloads the model, runs the separation engine and hands the finished stems
// to the controller script, which adds them to the project's sample pool. The plugin is only its screen: it reads
// /run/stempc/state and sends short commands to /run/stempc/cmd.sock.
package main

import (
	"fmt"
	"log"
	"net"
	"os"
	"os/signal"
	"path/filepath"
	"strings"
	"syscall"
	"time"
)

var version = "dev"

func main() {
	log.SetFlags(0)
	exe, err := os.Executable()
	if err != nil {
		log.Fatal(err)
	}
	was, err := os.Stat(exe)
	if err != nil {
		log.Fatal(err)
	}
	s := &service{dir: filepath.Dir(exe), run: "/run/stempc", shelf: shelf{models: lineup(models, filepath.Dir(exe))}, seen: time.Now()}
	if v := os.Getenv("STEMMER_RUN"); v != "" {
		s.run = v
	}
	sock := filepath.Join(s.run, "cmd.sock")
	if len(os.Args) == 2 && os.Args[1] == "version" {
		fmt.Println(version)
		return
	}
	if len(os.Args) > 1 { // stemmerd <command>: send it to the running service
		c, err := net.Dial("unixgram", sock)
		if err != nil {
			log.Fatal(err)
		}
		if _, err = c.Write([]byte(strings.Join(os.Args[1:], " "))); err != nil {
			log.Fatal(err)
		}
		return
	}
	if err := os.MkdirAll(s.run, 0755); err != nil {
		log.Fatal(err)
	}
	lock, err := os.OpenFile(filepath.Join(s.run, "lock"), os.O_CREATE|os.O_RDWR, 0644)
	if err != nil {
		log.Fatal(err)
	}
	if syscall.Flock(int(lock.Fd()), syscall.LOCK_EX|syscall.LOCK_NB) != nil {
		return // already running
	}
	old, _ := filepath.Glob(filepath.Join(s.dir, "work-*")) // left by a run that was cut off
	for _, d := range old {
		os.RemoveAll(d)
	}
	os.Remove(sock)
	conn, err := net.ListenPacket("unixgram", sock)
	if err != nil {
		log.Fatal(err)
	}
	s.script = os.Getenv("STEMMER_SCRIPT")
	if err := s.installScript(); err != nil {
		log.Print("controller script: ", err)
	}
	go s.listen()
	s.listening.Store(true)
	s.drives = drives
	s.loadModels()
	s.loadStems()
	s.settle()
	s.publish()

	quit := make(chan os.Signal, 1)
	signal.Notify(quit, syscall.SIGTERM, syscall.SIGINT)
	go func() {
		t := time.NewTicker(5 * time.Second)
		gone, next := 0, false
		for {
			select {
			case <-quit:
			case <-t.C:
				s.mu.Lock()
				busy := s.cancel != nil
				s.mu.Unlock()
				leave := false
				switch exeNow(exe, was) {
				case exeReplaced:
					leave, next = !busy, true
				case exeGone:
					if gone++; gone >= 6 && uninstalled() { // 30 s, in case it is being put back
						s.cleanUp()
						leave = true
					}
				default:
					gone = 0
				}
				if !leave {
					s.checkDrives()
					s.checkLink()
					continue
				}
			}
			s.mu.Lock()
			if s.cancel != nil {
				s.cancel()
			}
			s.mu.Unlock()
			for i := 0; i < 20; i++ {
				time.Sleep(100 * time.Millisecond)
				s.mu.Lock()
				free := s.cancel == nil
				s.mu.Unlock()
				if free {
					break
				}
			}
			os.Remove(sock)
			os.Remove(filepath.Join(s.run, "state"))
			if next { // carry on as the updated one
				log.Print(syscall.Exec(exe, os.Args, os.Environ()))
			}
			os.Exit(0)
		}
	}()
	b := make([]byte, 1024)
	for {
		n, _, err := conn.ReadFrom(b)
		if err != nil {
			log.Fatal(err)
		}
		s.command(string(b[:n]))
	}
}
