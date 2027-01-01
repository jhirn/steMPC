package main

import (
	"cmp"
	"context"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"slices"
	"strconv"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

type service struct {
	mu       sync.Mutex
	dir, run string
	script   string // the controller script's folder in MPC's Devices folder
	shelf
	pool     []poolSample
	folded   map[string]bool // samples whose stems aren't shown
	focus    string          // the plugin scrolls to this sample when it shows up
	finding  int             // number of the last search for a file
	recheck  map[string]bool // samples that may have been edited since their file was found
	drives   func() []string
	stems    []made // of the last split; kept across restarts
	pending  bool   // they are not in the pool yet
	phase    string // model, ready, work, done, saved, error
	status   string
	detail   string
	prog     float64
	sample   string // the picked sample's file
	name     string // and its name in the pool
	info     wavInfo
	mode     string          // what the list is there to pick for: "" a split, merging or removing
	picks    []string        // the names of what is picked to merge or remove
	asked    time.Time       // when it asked whether to remove them; zero: it hasn't
	seeking  map[string]bool // samples to remove whose files are looked for
	cancel   context.CancelFunc
	preview  int // number of the last preview, for playTo; 0 = stopped
	previews int
	playTo   string
	settings
	seen      time.Time
	last      string
	jobs      int
	asking    sync.Mutex // one job for the script at a time
	ear       sync.Mutex // for the next three: the job being asked, and what came back
	job       string
	answer    chan int
	parts     []string
	listening atomic.Bool
	link      int    // is the controller script there: 0 not known yet, 1 yes, -1 no
	setting   string // the setting that keeps it from loading, if that is why
}

// settle sets the phase for when nothing is going on.
func (s *service) settle() {
	s.prog, s.detail = 0, ""
	if !s.has(s.model()) {
		s.phase, s.status = "model", ""
		return
	}
	if s.pending && len(s.stems) > 0 {
		s.phase, s.status = "saved", count(len(s.stems), "stem")+" saved, not in the pool yet"
		s.detail = "Press ADD TO POOL to add them to this project"
		if s.link < 0 {
			s.detail = "Restart MPC once, then press ADD TO POOL"
			if s.setting != "" {
				s.detail = s.setting + " is off"
			}
		}
		return
	}
	s.phase, s.status = "ready", "Pick a sample"
	if s.sample != "" {
		s.status = "Ready"
	}
	if s.link < 0 {
		s.detail = "Restart MPC once so stems can reach the pool"
		if s.setting != "" {
			s.detail = s.setting + " is off"
		}
	}
}

// row writes one line of a list for the plugin: is it lit, then its columns.
func row(o *strings.Builder, list string, on bool, cells ...string) {
	fmt.Fprintf(o, "%s=%d", list, map[bool]int{true: 1}[on])
	for _, c := range cells {
		o.WriteString("\t" + clean(c))
	}
	o.WriteByte('\n')
}

func (s *service) publish() {
	s.snap = s.takeSnapshot()
	defer func() { s.snap = nil }()
	var o strings.Builder
	put := func(k, v string) { fmt.Fprintf(&o, "%s=%s\n", k, clean(v)) }
	phase := s.phase
	if phase == "ready" && s.sample == "" {
		phase = "empty"
	}
	status := s.status
	if phase == "ready" && s.tooDeep() {
		phase, status = "empty", "Already split twice"
	}
	detail := s.detail
	switch s.mode {
	case merging:
		phase, status = s.mergePhase()
	case unpooling:
		phase, status, detail = s.unpoolPhase()
	}
	put("merge", cmp.Or(s.mode, "off"))
	put("phase", phase)
	put("status", status)
	put("detail", detail)
	put("progress", fmt.Sprintf("%.3f", s.prog))
	put("preview", strconv.Itoa(s.preview))
	put("playto", s.playTo)
	s.putModels(put, &o)
	title, hint := s.poolTitle()
	if len(s.pool) > 0 { // it is written over the empty list
		title, hint = "", ""
	}
	put("path", title)
	put("hint", hint)
	put("show", s.focus)
	put("audition", map[bool]string{true: "on", false: "off"}[s.Audition])
	put("msort", strconv.Itoa(s.ModelSort))
	put("psort", strconv.Itoa(s.PoolSort))
	for _, t := range s.tree() {
		p := s.pool[t.at]
		var at [maxDeep + 1]string // the screen has a text for each level
		at[t.deep] = p.name
		on, mark := p.name == s.name, s.mark(t)
		if s.mode != "" {
			on = mark == 2
			if t.deep > 0 || s.mode == unpooling {
				t.fold = 0 // its box is there
			}
		}
		row(&o, "pool", on, at[0], strconv.Itoa(iconOf(p.stem)), at[1], strconv.Itoa(t.fold), p.length(), at[2], strconv.Itoa(mark))
	}
	if o.String() == s.last {
		return
	}
	s.last = o.String()
	if err := writeAtomic(filepath.Join(s.run, "state"), s.last); err != nil {
		log.Print(err)
	}
}

func (s *service) command(c string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	defer s.publish()
	s.seen = time.Now()
	f := strings.Fields(c)
	if len(f) == 0 {
		return
	}
	arg, n := "", 0
	if len(f) > 1 {
		arg = f[1]
		n, _ = strconv.Atoi(arg)
	}
	switch f[0] {
	case "group":
		if n > 0 && n <= len(groups) {
			s.group = n - 1
		}
		return
	case "sort":
		s.sortBy(n)
		return
	case "fold":
		s.fold(n - 1)
		return
	case "back":
		s.open, s.sure = false, false
		return
	case "stop":
		s.previews++ // one that is on its way isn't wanted either
		s.preview = 0
		return
	case "open": // while one comes in, only that one can be opened
		if s.dlBusy && arg == s.look {
			s.open = true
			return
		}
	case "cancel":
		s.asked = time.Time{}
		if s.cancel != nil {
			s.cancel()
			if !s.dlBusy {
				s.status = "Cancelling"
			}
		}
		return
	}
	if s.cancel != nil {
		return
	}
	switch f[0] {
	case "row": // "row 3 <plugin>"
		t := s.tree()
		if n < 1 || n > len(t) {
			return
		}
		if s.mode != "" {
			to := ""
			if len(f) > 2 {
				to = f[2]
			}
			s.tick(t[n-1], to)
			return
		}
		i := t[n-1].at
		s.pick(i)
		if s.Audition && len(f) > 2 {
			s.play(i, f[2])
		}
	case "audition": // "audition <plugin>"
		s.Audition = !s.Audition
		s.saveSettings()
		if !s.Audition {
			s.previews++
			s.preview = 0
		} else if i := slices.IndexFunc(s.pool, func(p poolSample) bool { return p.name == s.name }); i >= 0 {
			s.play(i, arg)
		}
	case merging, unpooling:
		s.setMode(f[0])
	case "opt":
		if s.mode != "" {
			if s.mode == merging && n > 0 && n <= len(s.picks) {
				s.picks = slices.Delete(s.picks, n-1, n)
			}
			return
		}
		s.toggle(n - 1)
	case "open":
		s.lookAt(strings.TrimPrefix(c, "open "))
	case "use": // the one on show, or "use <id>" from the list
		if arg == "" {
			arg = s.look
		}
		s.useModel(s.byID(arg))
	case "store":
		s.nextStore()
	case "remove", "keep", "delete":
		s.discard(f[0])
	case "download", "get": // the one on show, or "get <id>" from the list
		if arg != "" {
			if s.byID(arg).ID != arg {
				return
			}
			s.look = arg
		}
		if m := s.looked(); m.Size > 0 && !m.own && !s.has(m) {
			s.dlBusy, s.sure, s.dlText, s.dlProg = true, false, "Connecting", 0
			s.background(s.doDownload)
		}
	case "pool":
		if len(s.stems) > 0 && s.phase != "model" {
			s.phase, s.status = "work", "Adding to the sample pool"
			s.background(func(ctx context.Context) error { s.finish(ctx, ""); return nil })
		}
	case "start":
		switch {
		case s.mode == unpooling:
			s.askToUnpool()
		case s.mode == merging:
			if len(s.picks) > 1 {
				s.phase, s.status, s.preview = "work", "Merging", 0
				s.previews++
				s.background(s.doMerge)
			}
		case s.phase == "model":
		case !s.has(s.model()): // its drive was pulled out
			gone := s.model().Name
			if s.pickInstalled(); s.phase == "ready" {
				s.detail = gone + " isn't on this MPC now"
			}
		case s.sample == "":
			s.status = "Pick a sample first"
		case s.tooDeep():
			s.settle()
		default:
			s.phase, s.status, s.preview = "work", "Starting", 0
			s.previews++
			s.background(s.doSplit)
		}
	}
}

// settings are what the user chose, kept with the models since that folder outlives an update.
type settings struct {
	Audition bool     // play a sample when it is picked
	Off      []string // stems that aren't wanted
	// The column each list is sorted by, from 1; negative is the other way round.
	ModelSort, PoolSort int
	Drive               string // for downloads; "" is the plugin's own folder
}

func (s *service) saveSettings() {
	b, _ := json.Marshal(s.settings)
	writeAtomic(filepath.Join(s.modelDir(), "settings"), string(b))
}

func (s *service) loadSettings() {
	b, _ := os.ReadFile(filepath.Join(s.modelDir(), "settings"))
	json.Unmarshal(b, &s.settings)
	if s.ModelSort == 0 {
		s.ModelSort = 1
	}
	if s.PoolSort == 0 {
		s.PoolSort = 1
	}
}

// sortBy sorts by the header that was touched: 1 to 5 are the models' columns, 6 and 7 the samples'. Again turns it round.
func (s *service) sortBy(n int) {
	by := &s.ModelSort
	if n > 5 {
		by, n = &s.PoolSort, n-5
	}
	if n < 1 || by == &s.PoolSort && n > 2 {
		return
	}
	if *by == n || *by == -n {
		*by = -*by
	} else {
		*by = n
	}
	s.saveSettings()
}

func (s *service) off() map[string]bool {
	m := map[string]bool{}
	for _, n := range s.Off {
		m[n] = true
	}
	return m
}

// toggle switches a stem of the model in use on or off. The last one stays on.
func (s *service) toggle(i int) {
	m := s.model()
	if i < 0 || i >= len(m.shown()) {
		return
	}
	name, on := m.shown()[i], m.wanted(s.off())
	if !slices.Contains(on, name) {
		s.Off = slices.DeleteFunc(s.Off, func(n string) bool { return n == name })
	} else if len(on) > 1 {
		s.Off = append(s.Off, name)
	}
	s.saveSettings()
	s.again()
}

// again makes SPLIT work after a split, once something has changed that could give other stems. Until then it is off.
func (s *service) again() {
	if s.phase == "done" {
		s.settle()
	}
}

// iconOf is the place of a stem's picture in the plugin's strips; 0 is none.
func iconOf(stem string) int {
	if stem == "" {
		return 0
	}
	if i := slices.Index(icons, stem); i >= 0 {
		return i + 1
	}
	return slices.Index(icons, "Other") + 1
}

// icons are the stems' pictures, in the order of ICONS in plugin/art/make_art.py.
var icons = []string{"Drums", "Bass", "Vocals", "Guitar", "Piano", "Music", "Other", "Melody", "Rhythm", "Lead", "Backing", "Male", "Female", "Voice", "Breath",
	"Dry", "Reverb", "Echo", "Clean", "Noise", "Crowd"}

const previewSeconds = 60

// doPreview decodes the start of a sample for the plugin that asked (there may be more than one) to play.
func (s *service) doPreview(path, to string, id int) {
	l, r, err := readStereoMax(path, previewSeconds)
	if err == nil {
		err = writeRaw(filepath.Join(s.run, "preview.raw"), l, r)
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if id == s.previews {
		if err != nil {
			s.fail("Can't play this sample", err.Error())
		} else if s.phase != "work" {
			s.preview, s.playTo = id, to
		}
	}
	s.publish()
}

// background runs a job; s.mu is held by the caller.
func (s *service) background(job func(context.Context) error) {
	ctx, cancel := context.WithCancel(context.Background())
	s.cancel = cancel
	if !s.dlBusy {
		s.prog, s.detail = 0, ""
	}
	go func() {
		err := job(ctx)
		stopped := ctx.Err() != nil
		cancel()
		s.mu.Lock()
		defer s.mu.Unlock()
		s.cancel, s.seen = nil, time.Now()
		dl := s.dlBusy
		s.dlBusy = false
		switch {
		case dl: // the SPLIT tab stays as it is, unless its first model came in
			s.dlText, s.dlProg = "", 0
			if err != nil && !stopped {
				log.Print(err)
				s.dlText = err.Error()
			} else if err == nil && !s.has(s.model()) { // the first one
				s.useModel(s.looked())
			}
		case stopped && s.phase != "saved":
			s.settle()
			if s.phase == "ready" {
				s.status = "Cancelled"
			}
		case err != nil:
			log.Print(err)
			s.phase, s.status, s.detail, s.prog = "error", "That didn't work", err.Error(), 0
		}
		s.dropHidden()
		s.publish()
	}()
}

func (s *service) show(phase, status, detail string, p float64) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.phase, s.status, s.detail, s.prog = phase, status, detail, p
	s.publish()
}

func (s *service) doDownload(ctx context.Context) error {
	s.mu.Lock()
	m := s.looked()
	dir := s.home(m)
	s.mu.Unlock()
	show := func(text string, p float64) {
		s.mu.Lock()
		defer s.mu.Unlock()
		s.dlText, s.dlProg = text, p
		s.publish()
	}
	var shown time.Time
	last := fetching
	return m.download(ctx, dir, func(at step, p float64) {
		if at == last && time.Since(shown) < 300*time.Millisecond {
			return
		}
		shown, last = time.Now(), at
		text := fmt.Sprintf("%.0f of %d MB", p*float64(m.Size)/1e6, m.Size/1000000)
		switch at {
		case checking:
			text = "Checking the download"
		case converting:
			text = "Converting it for this MPC"
		}
		show(text, p)
	})
}

// finish puts the last stems into the pool.
func (s *service) finish(ctx context.Context, note string) {
	s.show("work", "Adding to the sample pool", "", 0.99)
	s.mu.Lock()
	files := s.stems
	s.mu.Unlock()
	n, window, err := s.ask(ctx, "add", files, 25*time.Second)
	if err == nil {
		s.setLink(true)
	} else if errors.Is(err, errNoScript) {
		s.setLink(false)
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if err == nil && n == len(files) {
		s.pending, s.focus = false, files[0].Name
		delete(s.folded, s.name) // so they are seen
		s.keepStems()
		go s.readPool()
		s.phase, s.status, s.detail, s.prog = "done", count(n, "stem")+" added to the pool", note, 1
	} else {
		s.settle()
		if err == nil {
			s.detail = fmt.Sprintf("MPC took %d of %d. Press ADD TO POOL to try again.", n, len(files))
			if b, _ := hex.DecodeString(window); len(b) > 0 {
				s.detail = fmt.Sprintf("Close MPC's %s window, then press ADD TO POOL", b)
			}
		}
	}
	s.publish()
}

type keptStems struct {
	Pending bool
	Stems   []made
}

func (s *service) keepStems() {
	b, _ := json.Marshal(keptStems{s.pending, s.stems})
	writeAtomic(filepath.Join(s.dir, "last-stems"), string(b))
}

func (s *service) loadStems() {
	var k keptStems
	b, _ := os.ReadFile(filepath.Join(s.dir, "last-stems"))
	if json.Unmarshal(b, &k) != nil {
		return
	}
	for _, f := range k.Stems {
		if _, err := os.Stat(f.Path); err == nil {
			s.stems = append(s.stems, f)
		}
	}
	s.pending = k.Pending && len(s.stems) > 0
}

func count(n int, what string) string {
	if n != 1 {
		what += "s"
	}
	return fmt.Sprintf("%d %s", n, what)
}

func human(d time.Duration) string {
	if d < 100*time.Second {
		return fmt.Sprintf("%d s", int(d.Seconds()+.5))
	}
	return fmt.Sprintf("%.1f min", d.Minutes())
}

func clean(v string) string {
	return strings.Map(func(r rune) rune {
		if r < 32 {
			return ' '
		}
		return r
	}, v)
}

func writeAtomic(p, v string) error {
	if err := os.WriteFile(p+".new", []byte(v), 0644); err != nil {
		return err
	}
	return os.Rename(p+".new", p)
}
