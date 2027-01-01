package main

// The project's sample pool as the plugin lists it, and the files behind it.

import (
	"cmp"
	"context"
	"encoding/hex"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"
	"time"
)

// poolSample is a sample in the project. MPC tells its name and length, not where its file is; findFile looks for that.
type poolSample struct {
	name   string
	frames int64
	path   string
	stem   string // what it is, if steMPC made it
	from   string // and the file name of the sample it was made from
}

// parsePool reads the script's list: "<name in hex>,<frames>|...".
func parsePool(v string) (l []poolSample) {
	for _, one := range strings.Split(v, "|") {
		name, n, _ := strings.Cut(one, ",")
		if b, err := hex.DecodeString(name); err == nil && len(b) > 0 {
			frames, _ := strconv.ParseInt(n, 10, 64)
			l = append(l, poolSample{name: string(b), frames: frames})
		}
	}
	return
}

// is tells whether a file holds this sample: the right length, which MPC may count at its own sample rate.
func (p poolSample) is(path string) bool {
	w, err := wavHeader(path)
	if err != nil || p.frames == 0 {
		return false
	}
	return w.frames == p.frames || (w.frames*engineRate/int64(w.rate)-p.frames+2)/5 == 0
}

// readPool asks MPC what is in the project. The files are looked for later, one at a time, when a sample is picked.
func (s *service) readPool() {
	_, text, err := s.ask(context.Background(), "list", nil, 30*time.Second)
	s.setLink(err == nil)
	if err != nil {
		return
	}
	l := parsePool(text)
	sort.SliceStable(l, func(i, j int) bool { return natLess(strings.ToLower(l[i].name), strings.ToLower(l[j].name)) })
	markStems(l, s.drives())
	s.mu.Lock()
	defer s.mu.Unlock()
	defer s.publish()
	known := map[string]poolSample{}
	for _, p := range s.pool {
		known[p.name] = p
	}
	for n := range known {
		if !slices.ContainsFunc(l, func(p poolSample) bool { return p.name == n }) {
			s.again() // maybe one of its stems was taken out
			break
		}
	}
	picked := false
	for i, p := range l {
		if k := known[p.name]; k.frames == p.frames {
			if k.path != "" {
				l[i].path = k.path
			}
			picked = picked || p.name == s.name
		}
	}
	s.pool = l
	s.dropPicks()
	if !picked && s.sample != "" && s.cancel == nil { // another project
		s.sample, s.name, s.preview = "", "", 0
		if s.phase == "ready" || s.phase == "error" {
			s.settle()
		}
	}
}

// opened is when the plugin's screen comes up. Samples may have been edited meanwhile, so what is known of their files is
// checked again when they are picked, and the picked one right away, so that its old audio isn't split.
func (s *service) opened() {
	s.readPool()
	s.mu.Lock()
	defer s.mu.Unlock()
	s.recheck = map[string]bool{}
	for _, p := range s.pool {
		s.recheck[p.name] = true
		if path := s.sample; path != "" && p.name == s.name && s.cancel == nil {
			s.locate(p, func(now, _ string) {
				if now == path || s.sample != path || s.cancel != nil {
					return
				}
				s.sample, s.name, s.preview = "", "", 0
				s.settle()
			})
		}
	}
}

// node is a row of the list: a sample, with the stems made from it under it.
type node struct {
	at   int // in s.pool
	deep int // 1 a stem, 2 a stem of a stem
	fold int // 0 nothing under it, 1 closed, 2 open
}

const maxDeep = 2 // stems at this level can't be split

// tooDeep is whether the picked sample is a stem that can't be split further.
func (s *service) tooDeep() bool {
	return slices.ContainsFunc(s.tree(), func(n node) bool { return n.deep >= maxDeep && s.pool[n.at].name == s.name })
}

// tree is the list as it is shown: sorted, stems under their sample, without what is folded away.
func (s *service) tree() (l []node) {
	order := make([]int, len(s.pool))
	at := map[string]int{}
	for i, p := range s.pool {
		order[i] = i // s.pool is sorted by name
		at[fileName(p.name)] = i
	}
	if s.PoolSort == 2 || s.PoolSort == -2 {
		slices.SortStableFunc(order, func(a, b int) int { return cmp.Compare(s.pool[a].frames, s.pool[b].frames) })
	}
	if s.PoolSort < 0 {
		slices.Reverse(order)
	}
	under := map[int][]int{}
	var tops []int
	for _, i := range order {
		if j, ok := at[s.pool[i].from]; ok && s.pool[i].from != "" && len(s.pool[j].name) < len(s.pool[i].name) {
			under[j] = append(under[j], i)
		} else {
			tops = append(tops, i)
		}
	}
	var add func(i, deep int)
	add = func(i, deep int) {
		n := node{at: i, deep: min(deep, maxDeep)} // older projects may have stems further down: they stay at the last level
		closed := false
		if under[i] != nil && deep < maxDeep {
			closed = s.folded[s.pool[i].name]
			n.fold = map[bool]int{true: 1, false: 2}[closed]
		}
		l = append(l, n)
		if !closed {
			for _, k := range under[i] {
				add(k, deep+1)
			}
		}
	}
	for _, i := range tops {
		add(i, 0)
	}
	return
}

// fold opens or closes a sample of the list.
func (s *service) fold(row int) {
	if t := s.tree(); row >= 0 && row < len(t) && t[row].fold > 0 {
		name := s.pool[t[row].at].name
		if s.folded == nil {
			s.folded = map[string]bool{}
		}
		s.folded[name] = !s.folded[name]
		s.dropHidden()
	}
}

// dropHidden lets go of the picked sample when it is folded away, so nothing acts on one that can't be seen. A split that
// is running keeps its sample; this is called again after it.
func (s *service) dropHidden() {
	if s.cancel == nil {
		s.dropPicks()
	}
	at := slices.IndexFunc(s.pool, func(p poolSample) bool { return p.name == s.name })
	if s.cancel != nil || at < 0 || slices.ContainsFunc(s.tree(), func(n node) bool { return n.at == at }) {
		return
	}
	s.sample, s.name, s.preview = "", "", 0
	s.finding++  // its file may still be looked for,
	s.previews++ // or be on its way to play
	if s.phase == "ready" || s.phase == "error" {
		s.settle()
	}
}

// length puts a sample's length into words. MPC counts at its own sample rate.
func (p poolSample) length() string {
	switch t := float64(p.frames) / engineRate; {
	case p.frames == 0:
		return ""
	case t < 59.95:
		return fmt.Sprintf("%.1f s", t)
	default:
		return fmt.Sprintf("%d:%02d", int(t+.5)/60, int(t+.5)%60)
	}
}

// pick chooses a sample of the list; s.mu is held.
func (s *service) pick(i int) {
	if i < 0 || i >= len(s.pool) {
		return
	}
	p := s.pool[i]
	s.sample, s.name = "", p.name
	s.finding++
	id := s.finding
	s.settle()
	if s.phase == "ready" {
		s.status = "Looking for its file"
	}
	s.locate(p, func(path, problem string) {
		if id != s.finding || s.cancel != nil {
			return // another one was picked
		}
		if path == "" {
			s.name = ""
			s.fail(problem, "Save the project in MPC, then pick it again")
			return
		}
		s.choose(path)
	})
}

// locate looks for a sample's file and calls found with it, or with "" and why, at once or later; s.mu is held then, as it
// is now.
func (s *service) locate(p poolSample, found func(path, problem string)) {
	if p.path != "" && !s.recheck[p.name] && p.is(p.path) {
		found(p.path, "")
		return
	}
	places := []string{}
	for _, f := range s.stems {
		places = append(places, filepath.Dir(f.Path))
	}
	go func() {
		start := time.Now()
		path, problem := p.path, ""
		if path == "" || unsaved(path) || !p.is(path) {
			path = findFile(p, places, s.drives(), false)
		}
		if path == "" {
			problem = "No file found for " + p.name
		} else if path = current(p, path, s.drives()); path == "" {
			problem = "This project has unsaved edits"
		}
		log.Printf("looked for a pool sample's file for %.1f s, found: %v", time.Since(start).Seconds(), path != "")
		s.mu.Lock()
		defer s.mu.Unlock()
		if path != "" {
			delete(s.recheck, p.name)
		}
		for i := range s.pool {
			if path != "" && s.pool[i].name == p.name && s.pool[i].frames == p.frames {
				s.pool[i].path = path
			}
		}
		found(path, problem)
		s.publish()
	}()
}

// markStems finds out which samples are stems from here: a split's folder has the sample's name, and its files that name,
// the stem's and the model's. The newest file of a name and length counts.
func markStems(l []poolSample, drives []string) {
	type file struct {
		path, stem, from string
		at               time.Time
	}
	stems := map[string][]file{}
	for _, d := range drives {
		files, _ := filepath.Glob(filepath.Join(d, "Samples", "steMPC", "*", "*.wav"))
		for _, p := range files {
			st, err := os.Stat(p)
			name, base := strings.TrimSuffix(filepath.Base(p), ".wav"), filepath.Base(filepath.Dir(p))
			if err != nil {
				continue
			}
			if !strings.HasPrefix(name, base+" ") {
				base = numbered.ReplaceAllString(base, "")
			}
			stem, ok := strings.CutPrefix(name, base+" ")
			if ok {
				stems[name] = append(stems[name], file{p, byModel.ReplaceAllString(numbered.ReplaceAllString(stem, ""), ""), base, st.ModTime()})
			}
		}
	}
	for i := range l {
		var best file
		for _, f := range stems[l[i].name] {
			if f.at.After(best.at) && l[i].is(f.path) {
				best = f
			}
		}
		l[i].path, l[i].stem, l[i].from = best.path, best.stem, best.from
	}
}

var (
	numbered = regexp.MustCompile(` \d+$`)
	byModel  = regexp.MustCompile(` \(.*\)$`)
)

// play previews a sample of the list for the plugin that asked (there may be more than one). It doesn't pick it.
func (s *service) play(i int, to string) {
	if i < 0 || i >= len(s.pool) {
		return
	}
	p := s.pool[i]
	s.previews++
	id := s.previews
	s.preview = 0
	s.locate(p, func(path, problem string) {
		if id != s.previews {
			return
		}
		if path == "" {
			s.fail(problem, "Save the project in MPC, then play it again")
			return
		}
		go s.doPreview(path, to, id)
	})
}

func (s *service) choose(path string) {
	w, err := wavHeader(path)
	if err != nil {
		s.name = ""
		s.fail("Can't use this sample", err.Error())
		return
	}
	s.sample, s.info = path, w
	s.settle()
}

func (s *service) fail(status, detail string) {
	if s.phase != "model" {
		s.phase, s.status, s.detail = "error", status, detail
	}
}

func drives() (d []string) {
	if _, err := os.Stat("/nvme"); err == nil {
		d = append(d, "/nvme")
	}
	m, _ := os.ReadDir("/media")
	for _, e := range m {
		p := filepath.Join("/media", e.Name())
		if sub, err := os.ReadDir(p); err == nil && len(sub) > 0 {
			d = append(d, p)
		}
	}
	return
}

// Libraries of tens of thousands of files, and programs: not gone through. A sample from there has a file of its own once
// the project is saved.
var skipped = map[string]bool{"Expansions": true, "Synths": true, "VST2 Plugins": true, "Features": true, "Launchers": true, "System Volume Information": true}

const driveTime = 10 * time.Second

// findFile looks for a sample's file by name and length: in the given places, in each drive's Samples and MPC Documents
// (saved projects) folders, then in the rest of the drives. It stops at the first match.
// With own, a project's copy or a temporary file doesn't count. Without, a recording that isn't saved yet is the last resort.
func findFile(want poolSample, places, drives []string, own bool) (found string) {
	if want.frames == 0 {
		return ""
	}
	look := func(root string, skip map[string]bool) bool {
		end := time.Now().Add(driveTime)
		filepath.WalkDir(root, func(p string, e os.DirEntry, err error) error {
			switch {
			case time.Now().After(end):
				return filepath.SkipAll
			case err != nil:
				return nil
			case e.IsDir():
				if p != root && (strings.HasPrefix(e.Name(), ".") || skip[e.Name()] && filepath.Dir(p) == root || own && inProject(p+"/")) {
					return filepath.SkipDir
				}
				return nil
			}
			x := filepath.Ext(p)
			if l := strings.ToLower(x); (l == ".wav" || l == ".wave") && strings.EqualFold(strings.TrimSuffix(e.Name(), x), want.name) && want.is(p) {
				found = p
				return filepath.SkipAll
			}
			return nil
		})
		return found != ""
	}
	for _, d := range places {
		if look(d, nil) {
			return
		}
	}
	rest := map[string]bool{"Samples": true, "MPC Documents": true}
	for k := range skipped {
		rest[k] = true
	}
	for _, sub := range []string{"Samples", "MPC Documents"} {
		for _, d := range drives {
			if look(filepath.Join(d, sub), nil) {
				return
			}
		}
	}
	for _, d := range drives {
		if look(d, rest) {
			return
		}
	}
	if !own {
		return findUnsaved(want, drives)
	}
	return
}

// findUnsaved looks for a recording from after the last save. MPC has it on a drive already, but under a name of its own, so
// only the length tells which it is. With two of that length it can't be told, and none is returned.
func findUnsaved(want poolSample, drives []string) (found string) {
	for _, d := range drives {
		l, _ := filepath.Glob(filepath.Join(d, "MPC Documents", "Temporary Files", "*", "*.wav"))
		for _, p := range l {
			if w, err := wavHeader(p); err == nil && w.frames == want.frames {
				if found != "" {
					return ""
				}
				found = p
			}
		}
	}
	return
}

// started is about when MPC did. A copy in a project saved before that may be from another project than the open one.
var started = time.Now()

// current checks a file found by name and length against edits like Reverse and Normalize, which change neither. MPC writes
// an edited sample to a temporary file, and to the project's folder when that is saved. It returns the file to use, or ""
// when there is an edit of this length that isn't saved: its file doesn't say which sample it is.
func current(want poolSample, path string, drives []string) string {
	if unsaved(path) {
		if findUnsaved(want, drives) != path {
			return ""
		}
		return path
	}
	mod := func(p string) time.Time {
		if i, err := os.Stat(p); err == nil {
			return i.ModTime()
		}
		return time.Time{}
	}
	newest := mod(path)
	var saved time.Time // the last time a project was
	for _, d := range drives {
		filepath.WalkDir(filepath.Join(d, "MPC Documents"), func(p string, e os.DirEntry, err error) error {
			if err != nil || e.IsDir() {
				return nil
			}
			x := filepath.Ext(p)
			switch {
			case strings.EqualFold(x, ".xpj"):
				if t := mod(p); t.After(saved) {
					saved = t
				}
			case strings.EqualFold(x, ".wav") && strings.EqualFold(strings.TrimSuffix(e.Name(), x), want.name) && inProject(p) && !unsaved(p):
				if t := mod(p); t.After(started) && t.After(newest) && want.is(p) && !sameAudio(p, path) {
					path, newest = p, t
				}
			}
			return nil
		})
	}
	for _, d := range drives {
		l, _ := filepath.Glob(filepath.Join(d, "MPC Documents", "Temporary Files", "Temporary Samples", "*.wav"))
		for _, p := range l {
			if w, err := wavHeader(p); err == nil && w.frames == want.frames && mod(p).After(saved) && !sameAudio(p, path) {
				return ""
			}
		}
	}
	return path
}

// sameAudio compares what two files of a length sound like; the one MPC wrote may have other bits per sample.
func sameAudio(a, b string) bool {
	al, ar, err := readStereoMax(a, previewSeconds)
	if err != nil {
		return false
	}
	bl, br, err := readStereoMax(b, previewSeconds)
	if err != nil || len(al) != len(bl) {
		return false
	}
	for i := range al {
		if d, e := al[i]-bl[i], ar[i]-br[i]; max(d, -d, e, -e) > 0.002 {
			return false
		}
	}
	return true
}

// unsaved is whether MPC has a file there only until the project is saved.
func unsaved(path string) bool { return strings.Contains(path, "/Temporary Files/") }

// inProject is whether a file belongs to a project, or is there only until one is saved.
func inProject(path string) bool {
	return strings.Contains(path, "Data]/") || unsaved(path)
}

// stemsFolder is where a sample's stems are saved: on its own drive, not beside it, since that may be a project's folder,
// which belongs to MPC.
func stemsFolder(sample string, drives []string) string {
	for _, d := range drives {
		if strings.HasPrefix(sample, d+"/") {
			return filepath.Join(d, "Samples", "steMPC")
		}
	}
	return filepath.Join(filepath.Dir(sample), "steMPC")
}

func (s *service) poolTitle() (title, hint string) {
	switch {
	case s.link < 0 && s.setting != "":
		return "Turn on " + strings.TrimPrefix(s.setting, "Enable "), "It's in Preferences > Enhancements. Then restart MPC"
	case s.link < 0:
		return "Restart MPC to see your samples", "Unverified Controller Scripts has to be on in Preferences > Enhancements"
	case s.link == 0:
		return "Reading the sample pool", ""
	case len(s.pool) == 0:
		return "No samples in this project yet", "Load one with MPC's Browser and it shows up here"
	}
	return "", ""
}

// natLess sorts "take 2" before "take 10".
func natLess(a, b string) bool {
	dig := func(c byte) bool { return c >= '0' && c <= '9' }
	for a != "" && b != "" {
		if dig(a[0]) && dig(b[0]) {
			i, j := 0, 0
			for i < len(a) && dig(a[i]) {
				i++
			}
			for j < len(b) && dig(b[j]) {
				j++
			}
			x, y := strings.TrimLeft(a[:i], "0"), strings.TrimLeft(b[:j], "0")
			if len(x) != len(y) {
				return len(x) < len(y)
			}
			if x != y {
				return x < y
			}
			a, b = a[i:], b[j:]
			continue
		}
		if a[0] != b[0] {
			return a[0] < b[0]
		}
		a, b = a[1:], b[1:]
	}
	return len(a) < len(b)
}
