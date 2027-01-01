package main

import (
	"bytes"
	"context"
	"encoding/hex"
	"fmt"
	"math"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"testing"
	"time"
)

func sine(n int, f, rate float64) []float32 {
	x := make([]float32, n)
	for i := range x {
		x[i] = float32(0.5 * math.Sin(2*math.Pi*f*float64(i)/rate))
	}
	return x
}

func TestWavRoundTrip(t *testing.T) {
	p := filepath.Join(t.TempDir(), "a.wav")
	x, y := sine(5000, 440, 44100), sine(5000, 999, 44100)
	for _, fl := range []bool{true, false} {
		if err := writeWav(p, x, y, fl, 1); err != nil {
			t.Fatal(err)
		}
		l, r, err := readStereo(p)
		if err != nil || len(l) != len(x) {
			t.Fatal(err, len(l))
		}
		for i := range l {
			if math.Abs(float64(l[i]-x[i])) > 3e-7 || math.Abs(float64(r[i]-y[i])) > 3e-7 {
				t.Fatal("sample", i, l[i], x[i])
			}
		}
	}
}

func TestBadWavs(t *testing.T) {
	p := filepath.Join(t.TempDir(), "a.wav")
	for _, b := range []string{"", "RIFF", "RIFF0000WAVE", "RIFF0000WAVEfmt \x04\x00\x00\x00abcd", "RIFF0000WAVEdata\x00\x00\x00\x00", "ID3 something else entirely"} {
		os.WriteFile(p, []byte(b), 0644)
		if _, err := wavHeader(p); err == nil {
			t.Errorf("%q was accepted", b)
		}
	}
}

func TestResample(t *testing.T) {
	for _, from := range []int{22050, 48000, 96000} {
		x := sine(from, 1000, float64(from))
		y, want := resample(x, from, 44100), sine(44100, 1000, 44100)
		var e, z float64
		for i := 2000; i < 42000; i++ {
			d := float64(y[i] - want[i])
			e += d * d
			z += float64(want[i]) * float64(want[i])
		}
		if snr := 10 * math.Log10(z/e); snr < 70 {
			t.Errorf("from %d: SNR %.0f dB", from, snr)
		}
	}
	var p float64 // 30 kHz must not fold back
	for _, v := range resample(sine(96000, 30000, 96000), 96000, 44100)[2000:40000] {
		p = math.Max(p, math.Abs(float64(v)))
	}
	if p > 0.001 {
		t.Error("aliasing", p)
	}
}

func TestStemChoice(t *testing.T) {
	m := models[0]
	is := func(want string, off ...string) {
		t.Helper()
		s := service{settings: settings{Off: off}}
		if got := strings.Join(m.wanted(s.off()), " "); got != want {
			t.Error(off, got)
		}
	}
	is("Drums Bass Vocals Guitar Piano Other")
	is("Drums Vocals Other", "Bass", "Piano", "Guitar")
	is("Drums Bass Vocals Guitar Piano Other", "Drums", "Bass", "Vocals", "Guitar", "Piano", "Other")
}

func TestTree(t *testing.T) {
	s := service{pool: []poolSample{{name: "A", frames: 90}, {name: "A Bass", frames: 90, stem: "Bass", from: "A"}, {name: "A Bass Drums", frames: 90, stem: "Drums", from: "A Bass"},
		{name: "A Drums", frames: 90, stem: "Drums", from: "A"}, {name: "B Bass", frames: 50, stem: "Bass", from: "B"}, {name: "C", frames: 70}}}
	s.settings = settings{ModelSort: 1, PoolSort: 1}
	is := func(want string) {
		t.Helper()
		got := ""
		for _, n := range s.tree() {
			got += strings.Repeat(">", n.deep) + s.pool[n.at].name + []string{"", "+", "-"}[n.fold] + "|"
		}
		if got != want {
			t.Error(got)
		}
	}
	is("A-|>A Bass-|>>A Bass Drums|>A Drums|B Bass|C|")
	s.fold(1)
	is("A-|>A Bass+|>A Drums|B Bass|C|")
	s.fold(1)
	s.dir = t.TempDir()
	s.sortBy(7)
	is("B Bass|C|A-|>A Bass-|>>A Bass Drums|>A Drums|")
	s.fold(2)
	s.fold(0) // nothing under it
	is("B Bass|C|A+|")
	s.sortBy(7)
	is("A+|C|B Bass|")
	s.fold(0)
	s.sortBy(6)
	s.sortBy(6)
	is("C|B Bass|A-|>A Drums|>A Bass-|>>A Bass Drums|")
	s.pool = append(s.pool, poolSample{name: "A Bass Drums Kick", from: "A Bass Drums"}) // from before there was a limit
	is("C|B Bass|A-|>A Drums|>A Bass-|>>A Bass Drums|>>A Bass Drums Kick|")
	for name, want := range map[string]bool{"": false, "A": false, "A Bass": false, "A Bass Drums": true, "A Bass Drums Kick": true, "B Bass": false} {
		if s.name = name; s.tooDeep() != want {
			t.Error(name, "can be split:", want)
		}
	}
	if (poolSample{frames: 44100 * 8}).length() != "8.0 s" || (poolSample{frames: 44100 * 65}).length() != "1:05" {
		t.Error("lengths")
	}
}

// A stem that is folded away is no longer picked: AUDITION and SPLIT would act on something that can't be seen.
func TestFoldDrops(t *testing.T) {
	fresh := func(name string) *service {
		return &service{dir: t.TempDir(), name: name, sample: "/x.wav", preview: 3, phase: "error", settings: settings{PoolSort: 1},
			shelf: shelf{models: models, used: "sw6"}, pool: []poolSample{{name: "A"}, {name: "A Bass", stem: "Bass", from: "A"}, {name: "B"}}}
	}
	s := fresh("A Bass")
	s.fold(0)
	if s.name != "" || s.sample != "" || s.preview != 0 || s.previews != 1 || s.finding != 1 {
		t.Error("still picked or playing", s.name, s.sample, s.preview)
	}
	for _, n := range []string{"A", "B"} { // these can still be seen
		if s = fresh(n); true {
			s.fold(0)
		}
		if s.name != n || s.sample == "" || s.preview != 3 {
			t.Error("dropped", n)
		}
	}
	s = fresh("A Bass") // a split keeps its sample until it is over
	s.cancel = func() {}
	s.fold(0)
	if s.name != "A Bass" || s.sample == "" {
		t.Error("dropped while it splits")
	}
	s.cancel = nil
	s.dropHidden()
	if s.name != "" {
		t.Error("kept after the split")
	}
}

func TestModelSort(t *testing.T) {
	s := service{dir: t.TempDir(), shelf: shelf{models: models, used: "sw6"}}
	s.loadSettings()
	in := func(ok func(a, b model) bool) {
		t.Helper()
		l := s.listed()
		for i := 1; i < len(l); i++ {
			if !ok(l[i-1], l[i]) {
				t.Fatal("not sorted", s.ModelSort, l[i-1].Name, l[i].Name)
			}
		}
	}
	in(func(a, b model) bool { return strings.ToLower(a.Name) <= strings.ToLower(b.Name) })
	s.sortBy(2)
	in(func(a, b model) bool { return a.Size <= b.Size })
	s.sortBy(2)
	in(func(a, b model) bool { return a.Size >= b.Size })
	s.sortBy(3)
	if s.listed()[0].ID != "sw6" {
		t.Error("the most stems come first")
	}
	s.loadSettings()
	if s.ModelSort != 3 {
		t.Error("not remembered")
	}
}

func TestStemNames(t *testing.T) {
	d := t.TempDir()
	sw, kim := model{ID: "sw", Name: "SW", Stems: []string{"Drums", "Bass"}}, model{ID: "kim", Name: "Kim", Stems: []string{"Vocals"}, Rest: "Music"}
	open := func(source string, m model, want string) *batch {
		t.Helper()
		b, err := openBatch(d, "A", source, m)
		if err != nil || b.name(m, m.Stems[0]) != want {
			t.Fatal(b, err)
		}
		return b
	}
	keep := func(b *batch, m model) {
		os.MkdirAll(b.dir, 0755)
		x := sine(100, 440, 44100)
		writeWav(b.file(m, m.Stems[0]), x, x, false, 1)
		b.add(m, m.Stems[0], filepath.Base(b.file(m, m.Stems[0])))
		if err := b.save(); err != nil {
			t.Fatal(err)
		}
	}
	os.MkdirAll(filepath.Join(d, "A"), 0755)
	os.WriteFile(filepath.Join(d, "A", "A Drums.wav"), nil, 0644) // from an older version: no reason to go elsewhere
	keep(open("one", sw, "A Drums (SW)"), sw)
	b := open("one", kim, "A Vocals (Kim)") // another model's stems join them
	keep(b, kim)
	if _, _, ok := b.has(sw, "Drums"); !ok {
		t.Error("the first model's stem is forgotten")
	}
	if _, _, ok := b.has(sw, "Bass"); ok {
		t.Error("a stem that wasn't made")
	}
	two := open("two", sw, "A Drums (SW) 2") // other audio of the same name
	if _, _, ok := two.has(sw, "Drums"); ok {
		t.Error("another sample's stem")
	}
	os.Remove(b.file(sw, "Drums"))
	if _, _, ok := b.has(sw, "Drums"); ok {
		t.Error("a stem whose file is gone")
	}
	os.Remove(filepath.Join(d, "A", recordFile)) // files we know nothing of are not written over
	open("one", kim, "A Vocals (Kim) 2")
	pool := []poolSample{{name: "A Vocals (Kim)", frames: 100}}
	os.MkdirAll(filepath.Join(d, "Samples"), 0755)
	os.Rename(filepath.Join(d, "A"), filepath.Join(d, "x"))
	os.MkdirAll(filepath.Join(d, "Samples", "steMPC"), 0755)
	os.Rename(filepath.Join(d, "x"), filepath.Join(d, "Samples", "steMPC", "A"))
	if markStems(pool, []string{d}); pool[0].stem != "Vocals" || pool[0].from != "A" {
		t.Error("not known as a stem", pool[0])
	}
}

func TestAudioSHA(t *testing.T) {
	p := filepath.Join(t.TempDir(), "a.wav")
	x := sine(1000, 440, 44100)
	sum := func() string { v, err := audioSHA(p); check(t, err); return v }
	check(t, writeWav(p, x, x, false, 1))
	was := sum()
	b, _ := os.ReadFile(p)
	check(t, os.WriteFile(p, append(b, "more"...), 0644)) // something after the audio
	if sum() != was {
		t.Error("changed with what is around the audio")
	}
	x[500] += 0.1
	check(t, writeWav(p, x, x, false, 1))
	if sum() == was {
		t.Error("other audio, same checksum")
	}
}

func check(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}

func TestReports(t *testing.T) {
	var l tail
	for _, w := range []string{"Loading 5 %\n", "[==>  ] 45 %", "\r", "[====>] 91 %\r[=====] 100 %\r", "      \rDone"} {
		l.Write([]byte(w))
	}
	if l.count() != 3 {
		t.Error(l.count())
	}
}

func TestChunks(t *testing.T) {
	for s, want := range map[float64][2]int{1: {1, 1}, 4: {1, 1}, 5: {2, 1}, 15: {4, 2}, 60: {17, 8}} {
		if a, b := chunks(int64(s*44100), chunk), chunks(int64(s*44100), 2*chunk); a != want[0] || b != want[1] {
			t.Error(s, a, b, want)
		}
	}
}

func TestFindFile(t *testing.T) {
	d := t.TempDir()
	put := func(frames int, p ...string) string {
		f := filepath.Join(append([]string{d}, p...)...)
		os.MkdirAll(filepath.Dir(f), 0755)
		x := make([]float32, frames)
		if err := writeWav(f, x, x, false, 1); err != nil {
			t.Fatal(err)
		}
		return f
	}
	put(50, "a", "Samples", "Kick.wav") // another kick
	put(100, "a", "Expansions", "Kick.wav")
	project := put(100, "b", "MPC Documents", "Projects", "X_[ProjectData]", "KICK.WAV")
	put(100, "a", "Packs", "Kick.wav")
	pack := put(100, "b", "Packs", "deep", "Snare.wav")
	put(100, "a", "Expansions", "Hat.wav")
	drives := []string{filepath.Join(d, "a"), filepath.Join(d, "b"), filepath.Join(d, "gone")}
	for _, c := range []struct {
		name   string
		frames int64
		want   string
	}{{"Kick", 100, project}, {"Snare", 100, pack}, {"Hat", 100, ""}, {"Kick", 70, ""}, {"Kick", 0, ""}} {
		if got := findFile(poolSample{name: c.name, frames: c.frames}, nil, drives, false); got != c.want {
			t.Error(c, got)
		}
	}
	if got := findFile(poolSample{name: "Kick", frames: 100}, nil, drives, true); got != filepath.Join(d, "a", "Packs", "Kick.wav") {
		t.Error("a file of its own", got)
	}
	take := put(123, "b", "MPC Documents", "Temporary Files", "Temporary Recordings", "027aaa38.wav")
	if got := findFile(poolSample{name: "New Sample", frames: 123}, nil, drives, false); got != take {
		t.Error("a recording that isn't saved", got)
	}
	if got := findFile(poolSample{name: "New Sample", frames: 123}, nil, drives, true); got != "" {
		t.Error("it isn't a file of its own", got)
	}
	put(123, "b", "MPC Documents", "Temporary Files", "Temporary Recordings", "5f988665.wav")
	if got := findFile(poolSample{name: "New Sample", frames: 123}, nil, drives, false); got != "" {
		t.Error("two of the same length", got)
	}
	if got := stemsFolder(project, drives); got != filepath.Join(d, "b", "Samples", "steMPC") {
		t.Error(got)
	}
	if !natLess("take 2", "take 10") || natLess("take 10", "take 2") {
		t.Error("order")
	}
}

func TestEdited(t *testing.T) {
	d := t.TempDir()
	drives, now := []string{d}, time.Now()
	put := func(v float32, age time.Duration, at ...string) string {
		f := filepath.Join(append([]string{d}, at...)...)
		os.MkdirAll(filepath.Dir(f), 0755)
		x := make([]float32, 100)
		x[3] = v
		if err := writeWav(f, x, x, false, 1); err != nil {
			t.Fatal(err)
		}
		os.Chtimes(f, now.Add(age), now.Add(age))
		return f
	}
	p := poolSample{name: "Loop", frames: 100}
	check := func(what, from, want string) {
		t.Helper()
		if got := current(p, from, drives); got != want {
			t.Error(what, got)
		}
	}
	file := put(0.5, -time.Hour, "Samples", "Loop.wav")
	check("not edited", file, file)
	put(0.5, time.Minute, "MPC Documents", "Projects", "X_[ProjectData]", "Loop.wav")
	check("a copy of it in a project", file, file)
	edit := put(-0.5, 2*time.Minute, "MPC Documents", "Temporary Files", "Temporary Samples", "6994.wav")
	check("edited", file, "")
	check("the edit itself", edit, edit)
	mine := put(-0.5, 3*time.Minute, "MPC Documents", "Projects", "X_[ProjectData]", "Loop.wav")
	xpj := filepath.Join(d, "MPC Documents", "Projects", "X.xpj")
	os.WriteFile(xpj, nil, 0644)
	os.Chtimes(xpj, now.Add(3*time.Minute), now.Add(3*time.Minute))
	check("saved", file, mine)
	os.Remove(edit)
	check("saved, and the temporary file is gone", file, mine)
}

func TestDownload(t *testing.T) {
	body := testGGUF("bs_roformer", 1, ggmlF16, 350000)
	cut := true
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if cut { // the first answer breaks off
			cut = false
			w.Header().Set("Content-Length", strconv.Itoa(len(body)))
			w.Write(body[:300000])
			return
		}
		http.ServeContent(w, r, "m", time.Time{}, bytes.NewReader(body))
	}))
	defer srv.Close()
	d := t.TempDir()
	src := filepath.Join(d, "src")
	os.WriteFile(src, body, 0644)
	sum, _ := fileSHA(src, func(int64) {})
	m := model{ID: "m", URL: srv.URL, SHA256: sum, Size: int64(len(body))}
	if err := m.download(context.Background(), d, func(step, float64) {}); err != nil || !m.installed(d) {
		t.Fatal(err)
	}
	if got, _ := fileSHA(m.path(d), func(int64) {}); got != sum {
		t.Fatal("wrong content")
	}
	m.ID, m.SHA256 = "bad", "00"
	if err := m.download(context.Background(), d, func(step, float64) {}); err == nil || m.installed(d) {
		t.Fatal("a wrong checksum was accepted")
	}
	if _, err := os.Stat(m.path(d) + ".part"); err == nil {
		t.Fatal("the bad part file was kept")
	}
}

func TestAsk(t *testing.T) {
	d := t.TempDir()
	s := &service{dir: "../plugin", script: filepath.Join(d, "dev")}
	if err := s.installScript(); err != nil {
		t.Fatal(err)
	}
	job := filepath.Join(s.script, "pool-job")
	go func() { // a script that takes both
		for i := 0; i < 50; i++ {
			b, _ := os.ReadFile(job)
			if f := jobParts(b); len(f) == 5 && f[1] == "add" && f[2] == "2f61206220632e776176:612062" {
				s.heard("stempc: answer " + f[0] + ";2;ok;end")
				return
			}
			time.Sleep(20 * time.Millisecond)
		}
	}()
	if n, _, err := s.ask(context.Background(), "add", []made{{"/a b c.wav", "a b"}, {"/d.wav", "d"}}, 5*time.Second); n != 2 || err != nil {
		t.Fatal(n, err)
	}
	if b, _ := os.ReadFile(job); string(b) != noJob {
		t.Fatalf("job left behind: %s", b)
	}
	if _, _, err := s.ask(context.Background(), "stop", nil, 300*time.Millisecond); err == nil {
		t.Fatal("no answer should be an error")
	}
}

// newTestService has a stand-in engine that returns the input as every stem, and a one-byte model.
func newTestService(t *testing.T) (*service, string) {
	d := t.TempDir()
	music := filepath.Join(d, "music")
	for _, p := range []string{"models", "run", "dev", "music"} {
		if err := os.Mkdir(filepath.Join(d, p), 0755); err != nil {
			t.Fatal(err)
		}
	}
	os.WriteFile(filepath.Join(d, "bs_roformer-cli"), []byte("#!/bin/sh\n[ -e \"$(dirname \"$0\")/slow\" ] && exec sleep 30\necho >> \"$(dirname \"$0\")/runs\"\nfor i in 0 1 2 3 4 5; do cp \"$2\" \"${3%.wav}_stem_$i.wav\"; done\n"), 0755)
	m := models[0]
	m.Size = 1
	os.WriteFile(m.path(filepath.Join(d, "models")), []byte("x"), 0644)
	x := sine(48000, 440, 48000)
	for i := range x {
		x[i] *= 0.4
	}
	if err := writeWav(filepath.Join(music, "My Beat.wav"), x, x, false, 1); err != nil {
		t.Fatal(err)
	}
	s := &service{dir: d, run: filepath.Join(d, "run"), script: filepath.Join(d, "dev"), shelf: shelf{models: []model{m}, used: m.ID, look: m.ID}, link: 1, seen: time.Now()}
	s.drives = func() []string { return []string{music} }
	s.pool = []poolSample{{name: "My Beat", frames: 48000, path: filepath.Join(music, "My Beat.wav")}}
	t.Cleanup(func() { // before the folder goes: nothing left running may write to it
		s.mu.Lock()
		time.Sleep(20 * time.Millisecond)
	})
	s.settle()
	return s, music
}

func (s *service) waitPhase(t *testing.T, want string) {
	t.Helper()
	for i := 0; i < 600; i++ {
		s.mu.Lock()
		p, busy := s.phase, s.cancel != nil
		s.mu.Unlock()
		if p == want && (busy == (want == "work")) {
			return
		}
		time.Sleep(20 * time.Millisecond)
	}
	t.Fatalf("phase %s (%s, %s), want %s", s.phase, s.status, s.detail, want)
}

func jobParts(b []byte) []string {
	v := strings.TrimSuffix(strings.TrimPrefix(string(b), "return \""), "\"\n")
	return strings.Split(v, ";")
}

// oldScript is whether the stand-in is the script of a version that couldn't delete.
func (s *service) oldScript() bool {
	_, err := os.Stat(filepath.Join(s.dir, "old-script"))
	return err == nil
}

// scriptStandIn answers every job as MPC's script would.
func scriptStandIn(ctx context.Context, s *service) {
	pool := []string{hex.EncodeToString([]byte("My Beat")) + ",48000"}
	last := ""
	for ctx.Err() == nil {
		b, _ := os.ReadFile(filepath.Join(s.script, "pool-job"))
		f := jobParts(b)
		if len(f) >= 3 && f[0] != last && f[len(f)-1] == "end" {
			last = f[0]
			if f[1] == "add" {
				for _, x := range f[2 : len(f)-1] {
					_, name, _ := strings.Cut(x, ":")
					pool = append(pool, name+",48000")
				}
			} else if f[1] == "remove" && !s.oldScript() {
				for _, x := range f[2 : len(f)-1] {
					_, name, _ := strings.Cut(x, ":")
					pool = slices.DeleteFunc(pool, func(p string) bool { return strings.HasPrefix(p, name+",") })
				}
			} else if f[1] == "list" {
				s.heard("stempc: part " + f[0] + ";" + strings.Join(pool, "|"))
			}
			s.heard("stempc: answer " + f[0] + ";" + strconv.Itoa(max(1, len(f)-3)) + ";ok;end")
		}
		time.Sleep(10 * time.Millisecond)
	}
}

func TestWholeSplit(t *testing.T) {
	s, music := newTestService(t)
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	s.command("row 1")
	s.command("opt 4")
	s.command("opt 5")
	s.command("start")
	s.waitPhase(t, "done")
	if s.status != "4 stems added to the pool" || s.link != 1 {
		t.Fatal(s.status, s.detail, s.link)
	}
	for _, n := range []string{"Drums", "Bass", "Vocals", "Other"} {
		w, err := wavHeader(filepath.Join(music, "Samples", "steMPC", "My Beat", "My Beat "+n+" (BS-RoFormer SW).wav"))
		if err != nil || w.bits != 24 || w.channels != 2 || w.rate != engineRate {
			t.Error(n, w, err)
		}
	}
	for i := 0; i < 100; i++ { // the stems show up in the list
		s.mu.Lock()
		n := len(s.pool)
		s.mu.Unlock()
		if n == 5 {
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	for _, p := range s.pool {
		if (p.stem == "") != (p.name == "My Beat") {
			t.Error("wrongly marked", p)
		}
	}
	if len(s.pool) != 5 || s.name != "My Beat" {
		t.Fatal(s.pool, s.name)
	}
	runs := func(want int) {
		t.Helper()
		if b, _ := os.ReadFile(filepath.Join(s.dir, "runs")); len(b) != want {
			t.Fatal("engine runs", len(b), "want", want)
		}
	}
	again := func(status, detail string, n int) {
		t.Helper()
		s.command("start")
		s.waitPhase(t, "done")
		if s.status != status || s.detail != detail {
			t.Fatal(s.status, s.detail)
		}
		runs(n)
	}
	again("Already in the pool", "Made before with BS-RoFormer SW", 1) // nothing to do
	s.mu.Lock()
	s.pool = slices.DeleteFunc(s.pool, func(p poolSample) bool { return p.stem == "Bass" }) // taken out of the project
	s.mu.Unlock()
	again("1 stem added to the pool", "Made before with BS-RoFormer SW", 1) // from the file
	s.command("opt 4")                                                      // one more is wanted: only that one is new
	for i := 0; i < 100; i++ {
		s.mu.Lock()
		n := len(s.pool)
		s.mu.Unlock()
		if n >= 5 {
			break
		}
		time.Sleep(20 * time.Millisecond)
	}
	again("1 stem added to the pool", "", 2)
	if l, _ := filepath.Glob(filepath.Join(music, "Samples", "steMPC", "*", "*.wav")); len(l) != 5 {
		t.Fatal(l)
	}
	if left, _ := filepath.Glob(filepath.Join(s.dir, "work-*")); len(left) != 0 {
		t.Fatal("left behind", left)
	}
}

func TestCancel(t *testing.T) {
	s, music := newTestService(t)
	os.WriteFile(filepath.Join(s.dir, "slow"), nil, 0644)
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	s.command("start")
	if s.status != "Pick a sample first" {
		t.Fatal(s.status)
	}
	s.command("row 1")
	s.command("start")
	s.waitPhase(t, "work")
	time.Sleep(600 * time.Millisecond)
	s.command("row 1") // ignored while it works
	s.command("cancel")
	s.waitPhase(t, "ready")
	if left, _ := filepath.Glob(filepath.Join(s.dir, "work-*")); len(left) != 0 {
		t.Fatal("left behind", left)
	}
	if e, _ := os.ReadDir(music); len(e) != 1 {
		t.Fatal("a cancelled split left files", e)
	}
}

func TestLinkAndPending(t *testing.T) {
	s, music := newTestService(t)
	s.link = 0
	s.checkLink()
	if s.link != -1 || !strings.Contains(s.detail, "Restart MPC") {
		t.Fatal(s.detail)
	}
	// stems from a split made before MPC knew the script: kept, and added later with one press
	p := filepath.Join(music, "My Beat.wav")
	s.stems, s.pending = []made{{p, "My Beat Drums"}, {filepath.Join(music, "gone.wav"), "Gone"}}, true
	s.keepStems()
	s.stems, s.pending = nil, false
	s.loadStems()
	s.settle()
	if s.phase != "saved" || len(s.stems) != 1 {
		t.Fatal(s.phase, s.stems)
	}
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	s.command("pool")
	s.waitPhase(t, "done")
	if s.status != "1 stem added to the pool" || s.link != 1 {
		t.Fatal(s.status, s.link)
	}
	s.loadStems()
	if s.pending {
		t.Fatal("still pending")
	}
}

func TestPoolList(t *testing.T) {
	s, music := newTestService(t)
	h := func(v string) string { return hex.EncodeToString([]byte(v)) }
	file := filepath.Join(music, "My Beat.wav")
	pool := func(names ...string) { // MPC answers one "list" with these, all one second long
		go func() {
			for i := 0; i < 300; i++ {
				b, _ := os.ReadFile(filepath.Join(s.script, "pool-job"))
				if f := jobParts(b); len(f) == 3 && f[1] == "list" {
					s.heard("stempc: part other;" + h("Not ours") + ",5")
					for _, n := range names {
						s.heard("stempc: part " + f[0] + ";" + h(n) + ",48000")
					}
					s.heard("stempc: answer " + f[0] + ";" + strconv.Itoa(len(names)) + ";list;end")
					return
				}
				time.Sleep(10 * time.Millisecond)
			}
		}()
		s.readPool()
	}
	s.pool = nil
	pool("Loop 10", "my beat", "Loop 2")
	if len(s.pool) != 3 || s.pool[0].name != "Loop 2" || s.pool[2].name != "my beat" {
		t.Fatal(s.pool)
	}
	wait := func(phase string) {
		t.Helper()
		for i := 0; i < 300; i++ {
			s.mu.Lock()
			done := s.phase == phase && s.status != "Looking for its file"
			s.mu.Unlock()
			if done {
				return
			}
			time.Sleep(10 * time.Millisecond)
		}
		t.Fatal(phase, s.phase, s.status, s.detail)
	}
	s.command("row 1") // no such file
	wait("error")
	if s.sample != "" || !strings.Contains(s.detail, "Save the project") {
		t.Fatal(s.sample, s.detail)
	}
	s.command("row 3")
	wait("ready")
	if s.sample != file || s.name != "my beat" || s.pool[2].path != file {
		t.Fatal(s.sample, s.name, s.pool)
	}
	pool("my beat", "One more") // still there: stays picked
	if s.sample != file || s.pool[0].path != file {
		t.Fatal(s.sample, s.pool)
	}
	many := []string{}
	for i := 0; i < 20; i++ {
		many = append(many, fmt.Sprintf("S%d", i))
	}
	s.focus = "S17"
	pool(many...) // another project, and a sample to scroll to
	if s.sample != "" || s.name != "" || !strings.Contains(s.last, "show=S17\n") || strings.Count(s.last, "pool=0\t") != 20 {
		t.Fatal(s.sample, s.name, s.last)
	}
	pool()
	if !strings.Contains(s.last, "path=No samples in this project yet\nhint=Load one") {
		t.Fatal(s.last)
	}
}

func TestAudition(t *testing.T) {
	s, _ := newTestService(t)
	plays := func(want int) {
		t.Helper()
		waitFor(t, s, "the preview", func() bool { return s.preview == want })
	}
	s.command("row 1 me")
	if s.previews != 0 || s.sample == "" {
		t.Fatal("audition is off")
	}
	s.command("audition me") // plays what is picked
	plays(1)
	st, err := os.Stat(filepath.Join(s.run, "preview.raw"))
	if err != nil || s.playTo != "me" || st.Size() < 44000*4 || st.Size()%4 != 0 {
		t.Fatal(err, s.playTo)
	}
	s.command("stop")
	plays(0)
	s.command("row 1 me")
	plays(3)
	s.command("audition me")
	if s.preview != 0 || s.Audition {
		t.Fatal("still playing")
	}
	s.command("audition me")
	again := &service{dir: s.dir, run: s.run, shelf: shelf{models: s.models}}
	again.loadModels()
	if !again.Audition {
		t.Fatal("not remembered")
	}
}

func TestPace(t *testing.T) {
	p := &pace{n: 4, first: 7 * time.Second}
	last := 0.0
	for ms := 0; ms <= 40000; ms += 250 { // 10 s a chunk
		at := time.Duration(ms) * time.Millisecond
		got, left := p.at(at, ms/10000)
		if got < last || got > 1 {
			t.Fatal("went back", ms, last, got)
		}
		last = got
		if ms < 10000 && left != 0 {
			t.Fatal("a time before anything was measured", left)
		}
		if want := 40*time.Second - at; ms >= 10000 && ms < 39000 && (left-want).Abs() > time.Second {
			t.Fatal(ms, left, want)
		}
	}
	if last != 1 {
		t.Fatal(last)
	}
}

func TestExeNow(t *testing.T) {
	d := filepath.Join(t.TempDir(), "plugins", "ours")
	exe := filepath.Join(d, "stemmerd")
	os.MkdirAll(d, 0755)
	os.WriteFile(exe, []byte("1"), 0755)
	was, _ := os.Stat(exe)
	check := func(want exeState, what string) {
		t.Helper()
		if got := exeNow(exe, was); got != want {
			t.Errorf("%s: %d, want %d", what, got, want)
		}
	}
	check(exeSame, "untouched")
	os.WriteFile(exe, []byte("22"), 0755)
	check(exeReplaced, "updated")
	os.RemoveAll(d)
	check(exeGone, "uninstalled")
	os.Remove(filepath.Dir(d))
	check(exeSame, "drive pulled out")
}

func TestRemoveScript(t *testing.T) {
	s := &service{dir: "../plugin", script: filepath.Join(t.TempDir(), "dev")}
	if err := s.installScript(); err != nil {
		t.Fatal(err)
	}
	s.removeScript()
	if _, err := os.Stat(s.script); err == nil {
		t.Fatal("still there")
	}
}

func TestUninstalled(t *testing.T) {
	f := filepath.Join(t.TempDir(), "MPC.settings")
	old := settingsFiles
	settingsFiles = []string{f}
	defer func() { settingsFiles = old }()
	for text, want := range map[string]bool{
		`<PROPERTIES><PLUGIN uid="53744d70"/></PROPERTIES>`: false, // an update
		`<PROPERTIES><PLUGIN uid="1"/></PROPERTIES>`:        true,
		`<PROPERTIES><PLUGIN uid="1"`:                       false, // half written
	} {
		os.WriteFile(f, []byte(text), 0644)
		if uninstalled() != want {
			t.Error(text, "should be", want)
		}
	}
	os.Remove(f)
	if uninstalled() {
		t.Error("no settings file: not sure, so no")
	}
}

func TestTurnedOff(t *testing.T) {
	f := filepath.Join(t.TempDir(), "MPC.settings")
	old := settingsFiles
	settingsFiles = []string{f}
	defer func() { settingsFiles = old }()
	s := &service{run: t.TempDir(), dir: t.TempDir(), shelf: shelf{models: models}}
	value := func(name, v string) string {
		return `  <VALUE name="Enhancements.` + name + `" val="` + v + `"/>` + "\n"
	}
	for _, c := range [][3]string{
		{"1", "1", "Restart MPC to see your samples"},
		{"1", "0", "Turn on Unverified Controller Scripts"},
		{"0", "1", "Turn on Enhancements"},
	} {
		os.WriteFile(f, []byte(value("Enabled", c[0])+value("UnverifiedControllerScripts", c[1])), 0644)
		s.setLink(false)
		if title, _ := s.poolTitle(); title != c[2] {
			t.Error(c, title)
		}
	}
	os.Remove(f) // can't tell
	s.setLink(false)
	if title, _ := s.poolTitle(); title != "Restart MPC to see your samples" {
		t.Error(title)
	}
	if s.setLink(true); s.setting != "" {
		t.Error("it is there, so nothing is off")
	}
}

func TestStoresAndCleanUp(t *testing.T) {
	d := t.TempDir()
	card := filepath.Join(d, "card")
	os.MkdirAll(card, 0755)
	attached := []string{card}
	m := model{ID: "m", Name: "M", Size: 3}
	s := &service{dir: filepath.Join(d, "plugin"), script: filepath.Join(d, "script"), shelf: shelf{models: []model{m}, used: "m"}}
	s.drives = func() []string { return attached }
	os.MkdirAll(s.modelDir(), 0755)
	if s.place(s.store()) != "Internal" {
		t.Fatal(s.place(s.store()))
	}
	s.nextStore()
	if s.place(s.store()) != "card" || s.home(m) != filepath.Join(card, driveDir) {
		t.Fatal(s.place(s.store()), s.home(m))
	}
	os.MkdirAll(s.store(), 0755)
	os.WriteFile(m.path(s.store()), []byte("abc"), 0644)
	s.nextStore()
	if s.place(s.store()) != "Internal" || !s.has(m) {
		t.Fatal("a model is found wherever it is", s.place(s.store()), s.has(m))
	}
	s.nextStore()
	attached = nil
	if s.place(s.store()) != "Internal" || s.has(m) {
		t.Fatal("drive pulled out", s.place(s.store()), s.has(m))
	}
	s.phase, s.run = "ready", d
	s.checkDrives()
	if s.phase != "model" {
		t.Fatal("its only model went with the drive", s.phase)
	}
	attached = []string{card}
	if s.checkDrives(); s.phase != "ready" || !s.has(m) {
		t.Fatal("the drive is back", s.phase)
	}
	own := filepath.Join(d, driveDir) // on the plugin's own drive, from when steMPC was somewhere else
	os.MkdirAll(own, 0755)
	os.Rename(m.path(filepath.Join(card, driveDir)), m.path(own))
	attached = []string{d}
	if !s.has(m) || len(s.stores()) != 1 {
		t.Fatal("not found on the plugin's own drive", s.stores())
	}
	os.Rename(m.path(own), m.path(filepath.Join(card, driveDir)))
	os.Remove(own)
	attached = []string{card}
	s.Drive = card
	if n, used, _ := s.disk(); n != 1 || used != 3 {
		t.Fatal("space on the drive", n, used)
	}
	s.Drive = ""
	if n, used, _ := s.disk(); n != 1 || used != 0 {
		t.Fatal("space inside", n, used)
	}
	mine := filepath.Join(s.modelDir(), "mine.txt")
	os.WriteFile(mine, nil, 0644)
	os.WriteFile(filepath.Join(card, driveDir, "My own.gguf"), nil, 0644)
	s.cleanUp()
	if l, _ := os.ReadDir(filepath.Join(card, driveDir)); len(l) != 1 || l[0].Name() != "My own.gguf" {
		t.Error("only the user's own model should be left on the drive", l)
	}
	if l, _ := os.ReadDir(s.modelDir()); len(l) != 1 {
		t.Error("only what isn't ours should be left", l)
	}
}

// Every kind of stem has a picture of its own, and the lists in Go, C and Python agree.
func TestIcons(t *testing.T) {
	art, _ := os.ReadFile("../plugin/art/make_art.py")
	var drawn []string
	for _, m := range regexp.MustCompile(`(?m)^    "(\w+)": '<`).FindAllStringSubmatch(string(art), -1) {
		drawn = append(drawn, m[1])
	}
	if got := strings.ToLower(strings.Join(icons, " ")); got != strings.Join(drawn, " ") {
		t.Error("make_art.py draws", drawn, "not", got)
	}
	c, _ := os.ReadFile("../plugin/engine.c")
	conf, _ := os.ReadFile("../plugin/layout.conf")
	if !strings.Contains(string(c), fmt.Sprintf("#define ICONS %d\n", len(icons))) || strings.Count(string(conf), fmt.Sprintf("frames=%d\n", 2*len(icons)+1)) != 13 {
		t.Error("ICONS in engine.c or frames in layout.conf")
	}
	for _, m := range models {
		for _, n := range m.names() {
			if !slices.Contains(icons, n) {
				t.Error("no picture for", n, "of", m.Name)
			}
		}
	}
}

func TestSplitOffWhenDone(t *testing.T) {
	s := &service{dir: t.TempDir(), sample: "/x.wav", name: "A", phase: "done", shelf: shelf{models: models, used: "sw6"}}
	os.MkdirAll(s.modelDir(), 0755)
	m := s.model()
	os.WriteFile(m.path(s.modelDir()), nil, 0644)
	os.Truncate(m.path(s.modelDir()), m.Size)
	if s.toggle(0); s.phase != "ready" {
		t.Error("another choice of stems should turn it on again", s.phase)
	}
}
