package main

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"runtime/debug"
	"slices"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
)

const (
	chunk      = 176400 // 4 s: what the MPC was tuned on
	xfade      = 14336
	maxSeconds = 360
	silence    = 0.001
)

// names are the stems a model gives, what is left over included.
func (m model) names() []string {
	if m.Rest == "" {
		return m.Stems
	}
	return append(append([]string(nil), m.Stems...), m.Rest)
}

const maxStems = 6 // of one model, on the screen

// usual is the order the stems are shown in; others come after these, as the model has them.
var usual = []string{"Drums", "Bass", "Vocals", "Guitar", "Piano"}

// shown are the stems a model gives, in the order of the screen.
func (m model) shown() []string {
	l := slices.Clone(m.names())
	place := func(n string) int {
		if i := slices.Index(usual, n); i >= 0 {
			return i
		}
		return len(usual)
	}
	slices.SortStableFunc(l, func(a, b string) int { return place(a) - place(b) })
	return l
}

// wanted are the stems that aren't switched off; all of them when none is left.
func (m model) wanted(off map[string]bool) (l []string) {
	for _, n := range m.shown() {
		if !off[n] {
			l = append(l, n)
		}
	}
	if len(l) == 0 {
		return m.shown()
	}
	return
}

type stem struct{ l, r []float32 }

func (s stem) peak() float32 {
	var p float32
	for i := range s.l {
		p = max(p, s.l[i], -s.l[i], s.r[i], -s.r[i])
	}
	return p
}

// chunkSize is how many frames the engine takes at a time.
func (m model) chunkSize() int {
	if m.chunk > 0 {
		return m.chunk
	}
	return chunk
}

func chunks(frames int64, size int) int {
	if frames <= int64(size) {
		return 1
	}
	return int(math.Ceil(float64(frames-xfade) / float64(size-xfade)))
}

func memAvailableMB() int {
	b, _ := os.ReadFile("/proc/meminfo")
	for _, l := range strings.Split(string(b), "\n") {
		if f := strings.Fields(l); len(f) > 1 && f[0] == "MemAvailable:" {
			n, _ := strconv.Atoi(f[1])
			return n / 1024
		}
	}
	return 1 << 20 // not Linux: no check
}

type made struct{ Path, Name string }

// separate makes the wanted stems of a sample. It returns each one's file, and the stems left out for being silent.
func separate(ctx context.Context, dir, file string, m model, want []string, src string, b *batch, progress func(float64, time.Duration, string)) (files map[string]string, silent []string, err error) {
	w, err := wavHeader(src)
	if err != nil {
		return nil, nil, err
	}
	if w.seconds() > maxSeconds {
		return nil, nil, fmt.Errorf("too long: the limit is %d minutes", maxSeconds/60)
	}
	if need := needMB(m, w.seconds()); memAvailableMB() < need {
		return nil, nil, fmt.Errorf("not enough free memory: %d MB needed", need)
	}
	work, err := os.MkdirTemp(dir, "work-")
	if err != nil {
		return nil, nil, err
	}
	defer os.RemoveAll(work)
	var fs syscall.Statfs_t // the sample and each stem, as 32-bit stereo at the engine's rate
	if need := int64(w.seconds()*engineRate*8) * int64(1+len(m.Stems)); syscall.Statfs(work, &fs) == nil && int64(fs.Bavail)*int64(fs.Bsize) < need+(20<<20) {
		return nil, nil, fmt.Errorf("not enough space beside the plugin: %d MB needed", need>>20+20)
	}
	progress(0, 0, "Reading")
	l, r, err := readStereo(src)
	if err != nil {
		return nil, nil, err
	}
	in := filepath.Join(work, "in.wav")
	if err = writeWav(in, l, r, true, 1); err != nil {
		return nil, nil, err
	}
	frames := len(l)
	l, r = nil, nil
	if gen1 {
		debug.FreeOSMemory() // the engine needs it more
	}
	if err = runEngine(ctx, dir, file, in, filepath.Join(work, "out.wav"), m, chunks(int64(frames), m.chunkSize()), func(p float64, left time.Duration) { progress(0.01+0.96*p, left, "Separating") }); err != nil {
		return nil, nil, err
	}
	progress(0.97, 0, "Saving")
	// one stem in memory at a time: six of a long sample would fill a Gen1 MPC's
	read := func(i int) (o stem, err error) {
		p := filepath.Join(work, fmt.Sprintf("out_stem_%d.wav", i))
		if len(m.Stems) == 1 {
			p = filepath.Join(work, "out.wav")
		}
		if o.l, o.r, err = readStereo(p); err != nil {
			return o, fmt.Errorf("the engine's output is missing: %w", err)
		}
		if len(o.l) != frames {
			return o, errors.New("the engine's output has the wrong length")
		}
		return o, nil
	}
	load := func(name string) (o stem, err error) {
		if i := slices.Index(m.Stems, name); i >= 0 {
			return read(i)
		}
		if o.l, o.r, err = readStereo(in); err != nil { // the rest: what the stems leave of the sample
			return
		}
		for i := range m.Stems {
			x, err := read(i)
			if err != nil {
				return o, err
			}
			for j := range o.l {
				o.l[j] -= x.l[j]
				o.r[j] -= x.r[j]
			}
		}
		return
	}
	// one gain for everything the model makes, so stems keep their balance, also with those of another run
	peaks, top := map[string]float32{}, float32(0)
	for _, n := range m.names() {
		o, err := load(n)
		if err != nil {
			return nil, nil, err
		}
		peaks[n] = o.peak()
		top = max(top, peaks[n])
	}
	gain := float32(1)
	if top > 1 {
		gain = 1 / top
	}
	if err = os.MkdirAll(b.dir, 0755); err != nil {
		return nil, nil, fmt.Errorf("can't save the stems: %w", err)
	}
	files = map[string]string{}
	for _, n := range want {
		if ctx.Err() != nil {
			return files, nil, ctx.Err()
		}
		if peaks[n] < silence {
			silent = append(silent, n)
			continue
		}
		o, err := load(n)
		if err != nil {
			return files, nil, err
		}
		files[n] = b.file(m, n)
		if err = writeWav(files[n], o.l, o.r, false, gain); err != nil {
			return files, nil, err
		}
	}
	return files, silent, nil
}

// fileName is a sample's name as a file can have it.
func fileName(n string) string {
	n = strings.Trim(strings.Map(func(r rune) rune {
		if r < 32 || strings.ContainsRune(`/\:*?"<>|`, r) {
			return '_'
		}
		return r
	}, n), " .")
	if n == "" {
		return "Sample"
	}
	return n
}

func runEngine(ctx context.Context, dir, file, in, out string, m model, n int, progress func(float64, time.Duration)) error {
	args := []string{filepath.Join(dir, "bs_roformer-cli"), file, in, out, "--chunk-size", strconv.Itoa(m.chunkSize()), "--overlap", "1"}
	if ts, err := exec.LookPath("taskset"); err == nil && runtime.NumCPU() >= 8 {
		args = append([]string{ts, "ff"}, args...) // all eight cores: the fast ones (4-7) do most of it, the slow ones help
	}
	c := exec.Command(args[0], args[1:]...)
	c.Env = append(os.Environ(), "BSR_FORCE_CPU=1", "BSR_THREADS=8", "BSR_BIG=4", "BSR_PIN=4,5,6,7,0,1,2,3", "BSR_XFADE="+strconv.Itoa(xfade))
	if gen1 {
		c.Env = append(c.Env, "BSR_THREADS=4") // it gives each one a core itself
	}
	c.SysProcAttr = &syscall.SysProcAttr{Setpgid: true}
	log := &tail{}
	c.Stdout, c.Stderr = log, log
	if err := c.Start(); err != nil {
		return fmt.Errorf("the engine didn't start: %w", err)
	}
	syscall.Setpriority(syscall.PRIO_PGRP, c.Process.Pid, 10)
	done := make(chan error, 1)
	go func() { done <- c.Wait() }()
	start := time.Now()
	pace := &pace{n: n, first: m.chunkTime()}
	tick := time.NewTicker(progressEvery)
	defer tick.Stop()
	for {
		select {
		case err := <-done:
			if ctx.Err() != nil {
				return ctx.Err()
			}
			if err != nil {
				return fmt.Errorf("the engine stopped: %v: %s", err, log.last())
			}
			return nil
		case <-ctx.Done():
			syscall.Kill(-c.Process.Pid, syscall.SIGKILL)
			<-done
			return ctx.Err()
		case <-tick.C:
			progress(pace.at(time.Since(start), log.count()))
		}
	}
}

// pace turns the engine's reports, one for each chunk it has finished, into a steady percentage and the time left. Every
// chunk takes the same time, the last too, however little of the sample is in it. The time is measured on this run: until
// the first chunk is done there is none to show.
type pace struct {
	n, done int
	first   time.Duration // how long a chunk is expected to take
	at0     time.Duration // when the last chunk finished
	each    time.Duration
}

func (p *pace) at(t time.Duration, done int) (float64, time.Duration) {
	if done = min(done, p.n); done > p.done {
		p.done, p.at0, p.each = done, t, t/time.Duration(done)
	}
	if p.done >= p.n {
		return 1, 0
	}
	each, left := p.first, time.Duration(0)
	if p.each > 0 {
		each = p.each
		left = max(time.Second, time.Duration(p.n-p.done)*each-(t-p.at0))
	}
	part := float64(t-p.at0) / float64(each)
	if part > 0.9 { // late: slower and slower, never there
		part = 1 - 0.1*math.Exp(-(part-0.9)/0.1)
	}
	return (float64(p.done) + part) / float64(p.n), left
}

// tail keeps the end of the engine's output, and counts its progress reports ("45 %\r").
type tail struct {
	b       []byte
	reports int
	mu      sync.Mutex
}

func (t *tail) Write(p []byte) (int, error) {
	t.mu.Lock()
	defer t.mu.Unlock()
	from := max(0, len(t.b)-1) // a report may come in two pieces
	t.b = append(t.b, p...)
	t.reports += bytes.Count(t.b[from:], []byte("%\r"))
	if len(t.b) > 4096 {
		t.b = append([]byte(nil), t.b[len(t.b)-2048:]...)
	}
	return len(p), nil
}

func (t *tail) count() int {
	t.mu.Lock()
	defer t.mu.Unlock()
	return t.reports
}

func (t *tail) last() string {
	t.mu.Lock()
	defer t.mu.Unlock()
	f := strings.FieldsFunc(string(t.b), func(r rune) bool { return r == '\n' || r == '\r' })
	if len(f) == 0 {
		return ""
	}
	return strings.TrimSpace(f[len(f)-1])
}
