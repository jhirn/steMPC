package main

import (
	"context"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func asGen1(t *testing.T) {
	was := gen1
	gen1 = true
	t.Cleanup(func() { gen1 = was })
}

func pick(t *testing.T, l []model, id string) model {
	t.Helper()
	for _, m := range l {
		if m.ID == id {
			return m
		}
	}
	t.Fatal("no", id)
	return model{}
}

func TestLineup(t *testing.T) {
	was := gen1
	gen1 = false
	full := lineup(models, "")
	gen1 = was
	asGen1(t)
	l := lineup(models, "")
	if len(l) != len(eightBit) || l[0].ID != "sw6-8bit" || l[0].Name != "BS-RoFormer SW 8-bit" || l[0].Eight != eightBit["sw6"].size {
		t.Fatal(l)
	}
	kim, kar := pick(t, l, "kim-8bit"), pick(t, l, "kar-gabox-8bit")
	if k := kim; k.ID != "kim-8bit" || k.Name != "Mel-Band Kim 8-bit" || k.Eight != eightBit["kim"].size || len(k.Stems) != 1 || k.Rest != "Music" {
		t.Fatal(k)
	}
	if k := kar; k.ID != "kar-gabox-8bit" || k.Name != "Karaoke by Gabox 8-bit" || k.Eight != eightBit["kar-gabox"].size || len(k.Stems) != 1 || k.Rest != "Backing" || k.chunkSize() != 352800 || kim.chunkSize() != 176400 {
		t.Fatal(k)
	}
	if a, b := needMB(l[0], 60), needMB(kim, 60); a != 440 || b != 490 {
		t.Error("memory for a split", a, b)
	}
	for _, m := range models { // every model that isn't an old one
		if _, ok := eightBit[m.ID]; ok == m.Old {
			t.Error("offered on Gen1:", m.ID, ok)
		}
	}
	if a, b := kar.chunkTime(), pick(t, l, "duet-aufr33-8bit").chunkTime(); a != 72*time.Second || b != 47*time.Second {
		t.Error("time for a chunk", a, b)
	}
	// other MPCs have every model, in full, whatever a Gen1 MPC left on the same card
	if len(full) != len(models) {
		t.Fatal("models are missing")
	}
	d := t.TempDir()
	for _, e := range l {
		if f, err := os.Create(e.path(d)); err != nil || f.Truncate(e.Eight) != nil || f.Close() != nil || !e.installed(d) {
			t.Fatal(e.ID, err)
		}
	}
	b := batch{dir: d, base: "My Beat", n: 1}
	x := make([]float32, 10)
	writeWav(b.file(l[0], "Drums"), x, x, false, 1)
	b.add(l[0], "Drums", filepath.Base(b.file(l[0], "Drums")))
	if _, _, ok := b.has(l[0], "Drums"); !ok {
		t.Error("a Gen1 MPC doesn't find its own stem")
	}
	for i, m := range full {
		if m.Eight != 0 || m.chunkSize() != chunk || m.ID != models[i].ID || m.Name != models[i].Name || m.Size != models[i].Size || m.path(d) != models[i].path(d) || m.installed(d) {
			t.Error("not the full model", m)
		}
		if _, _, ok := b.has(m, "Drums"); ok || b.file(m, "Drums") == b.file(l[0], "Drums") {
			t.Error("a stem of the 8-bit model passes for one of", m.ID)
		}
	}
}

// One card with models of both kinds: each MPC finds its own, also while the screen is drawn from a snapshot.
func TestSharedDrive(t *testing.T) {
	asGen1(t)
	card := filepath.Join(t.TempDir(), "My Card")
	on := func() []string { return []string{"/media/acvs-synths", "/media/az01-internal", card} }
	eight := &service{dir: t.TempDir(), drives: on, shelf: shelf{models: lineup(models, "")}}
	full := &service{dir: t.TempDir(), drives: on, shelf: shelf{models: models}}
	if l := eight.stores(); len(l) != 2 || l[1] != filepath.Join(card, driveDir) {
		t.Error("places to download to", l)
	}
	dir := filepath.Join(card, driveDir)
	os.MkdirAll(dir, 0755)
	put := func(m model) {
		f, err := os.Create(m.path(dir))
		if err != nil || f.Truncate(m.kept()) != nil || f.Close() != nil {
			t.Fatal(err)
		}
	}
	check := func(what string, wantEight, wantFull bool) {
		t.Helper()
		for _, snap := range []bool{false, true} {
			for _, c := range []struct {
				s    *service
				want bool
			}{{eight, wantEight}, {full, wantFull}} {
				if snap {
					c.s.snap = c.s.takeSnapshot()
				}
				if c.s.has(c.s.models[0]) != c.want {
					t.Error(what, c.s.models[0].Name, "snapshot", snap)
				}
				c.s.snap = nil
			}
		}
	}
	check("nothing", false, false)
	put(eight.models[0])
	check("8-bit", true, false)
	put(full.models[0])
	check("both", true, true)
	os.Remove(eight.models[0].path(dir))
	check("full", false, true)
}

// The download is F16; what stays is the smaller file the engine made from it.
func TestDownloadGen1(t *testing.T) {
	asGen1(t)
	body := testGGUF("bs_roformer", 6, ggmlF16, 1000)
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.Write(body) }))
	defer srv.Close()
	d := t.TempDir()
	dir := filepath.Join(d, "models")
	src := filepath.Join(d, "src")
	os.WriteFile(src, body, 0644)
	sum, _ := fileSHA(src, func(int64) {})
	cli := func(text string) { os.WriteFile(filepath.Join(d, "bs_roformer-cli"), []byte("#!/bin/sh\n"+text), 0755) }
	left := func() string {
		l, _ := os.ReadDir(dir)
		n := []string{}
		for _, e := range l {
			n = append(n, e.Name())
		}
		return strings.Join(n, " ")
	}
	m := model{ID: "m-8bit", URL: srv.URL, SHA256: sum, Size: int64(len(body)), Eight: 5, engine: filepath.Join(d, "bs_roformer-cli")}
	cli("echo half > \"$3\"; echo 'no good'; exit 1\n")
	if err := m.download(context.Background(), dir, func(step, float64) {}); err == nil || !strings.Contains(err.Error(), "no good") || m.installed(dir) || left() != "m-8bit.gguf.gen1" {
		t.Fatal(err, left())
	}
	ctx, stop := context.WithTimeout(context.Background(), 300*time.Millisecond)
	defer stop()
	cli("echo half > \"$3\"; exec sleep 30\n")
	if err := m.download(ctx, dir, func(step, float64) {}); err != ctx.Err() || err == nil || left() != "m-8bit.gguf.gen1" {
		t.Fatal(err, left())
	}
	cli("[ \"$1\" = -make ] && cmp -s \"$2\" \"" + src + "\" && echo four > \"$3\" && printf ' 40 %%\\r100 %%\\r'\n")
	reached := map[step]float64{}
	if err := m.download(context.Background(), dir, func(s step, p float64) {
		if p < reached[s] || p > 1 {
			t.Error("the bar goes back", s, p)
		}
		reached[s] = p
	}); err != nil {
		t.Fatal(err)
	}
	if reached[converting] != 1 || !m.installed(dir) || left() != "m-8bit.gguf" {
		t.Fatal(reached, left())
	}
}

// Stems made in two runs keep their balance: a loud one that isn't wanted yet still counts for the gain.
func TestSplitGen1(t *testing.T) {
	asGen1(t)
	s, music := newTestService(t)
	loud, _, err := readStereo(filepath.Join(music, "My Beat.wav"))
	if err != nil {
		t.Fatal(err)
	}
	for i := range loud {
		loud[i] = 1.6
	}
	if err := writeWav(filepath.Join(s.dir, "loud.wav"), loud, loud, true, 1); err != nil {
		t.Fatal(err)
	}
	// Bass is loud, the others are the sample itself
	os.WriteFile(filepath.Join(s.dir, "bs_roformer-cli"), []byte("#!/bin/sh\nd=$(dirname \"$0\")\necho $BSR_THREADS >> $d/runs\nfor i in 1 2 3 4 5; do cp \"$2\" \"${3%.wav}_stem_$i.wav\"; done\ncp $d/loud.wav \"${3%.wav}_stem_0.wav\"\n"), 0755)
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	dir := filepath.Join(music, "Samples", "steMPC", "My Beat")
	peak := func(stem string) float32 {
		t.Helper()
		l, r, err := readStereo(filepath.Join(dir, "My Beat "+stem+" (BS-RoFormer SW).wav"))
		if err != nil {
			t.Fatal(err)
		}
		return stemPeak(l, r)
	}
	s.command("row 1")
	for _, o := range []string{"opt 2", "opt 4", "opt 5", "opt 6"} { // leaves Drums and Vocals
		s.command(o)
	}
	s.command("start")
	s.waitPhase(t, "done")
	l, _ := filepath.Glob(filepath.Join(dir, "*.wav"))
	if s.status != "2 stems added to the pool" || len(l) != 2 {
		t.Fatal(s.status, s.detail, l)
	}
	if p := peak("Vocals"); p < 0.12 || p > 0.13 { // 0.2 / 1.6
		t.Error("Vocals", p)
	}
	s.command("opt 2") // Bass too
	s.command("start")
	s.waitPhase(t, "done")
	if p := peak("Bass"); p < 0.99 || p > 1 {
		t.Error("Bass", p)
	}
	if b, _ := os.ReadFile(filepath.Join(s.dir, "runs")); string(b) != "4\n4\n" {
		t.Error("runs with threads", string(b))
	}
}

func stemPeak(l, r []float32) float32 { return stem{l, r}.peak() }

// The list has the room an installed model takes, not the size of its download.
func TestSizes(t *testing.T) {
	asGen1(t)
	s, _ := newTestService(t)
	s.models = lineup(models, "")
	kim := s.byID("kim-8bit")
	s.command("open kim-8bit")
	s.publish()
	if !strings.Contains(s.last, "\tMel-Band Kim 8-bit\t457/233 MB\t") || !s.says("dsize=457 MB download, 233 MB converted") || !s.says("dltext=Needs 743 MB free") {
		t.Fatal(s.last)
	}
	os.WriteFile(kim.path(s.modelDir()), nil, 0644)
	os.Truncate(kim.path(s.modelDir()), kim.Eight)
	s.publish()
	if !strings.Contains(s.last, "\tMel-Band Kim 8-bit\t233 MB\t") || !s.says("dsize=233 MB") {
		t.Fatal(s.last)
	}
}

// The bar moves in each step of a download, on the page of the model and on the list.
func TestBar(t *testing.T) {
	asGen1(t)
	d := t.TempDir()
	src := filepath.Join(d, "src")
	os.WriteFile(src, testGGUF("bs_roformer", 1, ggmlBF16, 20<<20), 0644)
	size := int64(0)
	if i, err := os.Stat(src); err == nil {
		size = i.Size()
	}
	var sums, turned []int64
	if _, err := fileSHA(src, func(n int64) { sums = append(sums, n) }); err != nil {
		t.Fatal(err)
	}
	if err := toF16(src, func(n int64) { turned = append(turned, n) }); err != nil {
		t.Fatal(err)
	}
	if len(sums) != int((size+1<<20-1)>>20) || sums[len(sums)-1] != size || len(turned) != 2 || turned[1] != 32<<20 {
		t.Error(sums, turned, size)
	}
	at := []float64{}
	w := percent{at: func(p float64) { at = append(at, p) }}
	for _, s := range []string{"  7 %\r", " 40 ", "%\r", "a note\n", "100 %\r"} {
		w.Write([]byte(s))
	}
	if len(at) != 3 || at[0] != .07 || at[1] != .4 || at[2] != 1 {
		t.Error(at)
	}
	s, _ := newTestService(t)
	s.dlBusy, s.dlProg, s.dlText, s.look = true, .5, "Converting it for this MPC", s.models[0].ID
	s.publish()
	if !s.says("act=loading") || !s.says("dlprogress=0.500") || !s.says("dltext=Converting it for this MPC") {
		t.Error(s.last)
	}
	s.open = true
	s.publish()
	if !s.says("act=busy") {
		t.Error(s.last)
	}
}

// A conversion that was broken off goes on from the checked download: nothing is fetched again. Most models come as BF16, so that file
// no longer has the checksum of the download.
func TestResumeConversion(t *testing.T) {
	asGen1(t)
	body, asked := testGGUF("mel_band_roformer", 1, ggmlBF16, 5000), 0
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { asked++; w.Write(body) }))
	defer srv.Close()
	d := t.TempDir()
	src, eng := filepath.Join(d, "src"), filepath.Join(d, "bs_roformer-cli")
	os.WriteFile(src, body, 0644)
	sum, _ := fileSHA(src, func(int64) {})
	s := &service{dir: d, shelf: shelf{models: []model{{ID: "m-8bit", URL: srv.URL, SHA256: sum, Size: int64(len(body)), Eight: 5, engine: eng}}}}
	m := s.models[0]
	stopped := func() {
		t.Helper()
		os.WriteFile(eng, []byte("#!/bin/sh\nexec sleep 30\n"), 0755)
		ctx, stop := context.WithTimeout(context.Background(), 300*time.Millisecond)
		defer stop()
		if err := m.download(ctx, s.modelDir(), func(step, float64) {}); err != ctx.Err() || err == nil {
			t.Fatal(err)
		}
		for _, snap := range []*snapshot{nil, s.takeSnapshot()} {
			if s.snap = snap; s.action(m) != "part" {
				t.Error("no way to resume", s.action(m), snap != nil)
			}
		}
		s.snap = nil
	}
	stopped()
	stopped() // also the second time
	works := func() { os.WriteFile(eng, []byte("#!/bin/sh\necho four > \"$3\"\n"), 0755) }
	works()
	if err := m.download(context.Background(), s.modelDir(), func(at step, _ float64) {
		if at != converting {
			t.Error("does more than convert", at)
		}
	}); err != nil || !m.installed(s.modelDir()) || asked != 1 {
		t.Fatal(err, "asked", asked)
	}
	if l, _ := os.ReadDir(s.modelDir()); len(l) != 1 {
		t.Error("left behind", l)
	}
	os.Remove(m.path(s.modelDir()))
	stopped()
	s.look = m.ID
	s.discard("remove")
	s.discard("delete")
	if l, _ := filepath.Glob(filepath.Join(s.modelDir(), "*.gguf*")); len(l) != 0 {
		t.Error("discarding leaves", l)
	}
	works()
	os.WriteFile(m.path(s.modelDir())+".gen1", []byte("x"), 0644) // not a whole one
	if err := m.download(context.Background(), s.modelDir(), func(step, float64) {}); err != nil || !m.installed(s.modelDir()) {
		t.Error(err)
	}
}

// Without enough space a download doesn't start, and the list says why as well as the model's page.
func TestNoRoom(t *testing.T) {
	asGen1(t)
	s, _ := newTestService(t)
	s.models = []model{{ID: "big-8bit", Name: "Big", URL: "http://127.0.0.1:1/", Size: 1 << 50, Eight: 1 << 49}}
	s.command("get big-8bit")
	waitFor(t, s, "the refusal", func() bool { return !s.dlBusy && s.cancel == nil })
	if !s.says("act=failed") || !strings.Contains(s.dlText, "1688849.9 GB needed, ") || !strings.HasSuffix(s.dlText, " free") || !s.says("dltext="+s.dlText) {
		t.Fatal(s.dlText, s.last)
	}
	s.command("open big-8bit")
	if !s.says("act=none") || !s.says("dltext="+s.dlText) {
		t.Fatal(s.last)
	}
}
