package main

import (
	"context"
	"math"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
)

func TestMergedName(t *testing.T) {
	p := func(stem, model string) poolSample {
		return poolSample{name: "My Beat " + stem + " (" + model + ")", stem: stem, from: "My Beat"}
	}
	for want, l := range map[string][]poolSample{
		"My Beat Bass + Other (SW)":           {p("Other", "SW"), p("Bass", "SW")},
		"My Beat Drums + Bass + Other (SW)":   {p("Bass + Other", "SW"), p("Drums", "SW")},
		"My Beat Drums + Bass (Merged)":       {p("Bass", "SW"), p("Drums", "Kim")},
		"My Beat Drums + Bass + Dry (Merged)": {p("Bass", "SW"), p("Drums", "Kim"), p("Dry", "Kim")},
		"My Beat Drums + Bass (SW)":           {{name: "My Beat Bass (SW) 2", stem: "Bass", from: "My Beat"}, p("Drums", "SW")},
	} {
		if n := mergedName(l); n != want {
			t.Error(n, "want", want)
		}
	}
	long := []poolSample{p(strings.Repeat("a", 120), "SW"), p(strings.Repeat("b", 120), "SW")}
	if n := mergedName(long); n != "My Beat 2 stems (SW)" {
		t.Error(n)
	}
}

func TestMix(t *testing.T) {
	d := t.TempDir()
	x := sine(4000, 440, engineRate)
	for i := range x {
		x[i] *= .8 // two fit, three would clip
	}
	var l []poolSample
	for _, n := range []string{"a", "b", "c"} {
		p := filepath.Join(d, n+".wav")
		check(t, writeWav(p, x, x, false, 1))
		l = append(l, poolSample{name: n, path: p})
	}
	quiet := func(float64) {}
	sum, gain, err := mix(context.Background(), l[:2], quiet)
	if err != nil || gain != 1 {
		t.Fatal(gain, err)
	}
	for i := range x {
		if math.Abs(float64(sum.l[i]-2*x[i])) > 1e-5 || sum.l[i] != sum.r[i] {
			t.Fatal("not the sum", i, sum.l[i], x[i])
		}
	}
	if sum, gain, err = mix(context.Background(), l, quiet); err != nil || gain >= 1 || math.Abs(float64(sum.peak()*gain-1)) > 1e-5 {
		t.Fatal("would clip", gain, err)
	}
	check(t, writeWav(l[1].path, x[:3000], x[:3000], false, 1))
	if _, _, err = mix(context.Background(), l, quiet); err == nil {
		t.Fatal("different lengths")
	}
	os.Remove(l[2].path)
	if _, _, err = mix(context.Background(), []poolSample{l[0], l[2]}, quiet); err == nil {
		t.Fatal("no such file")
	}
}

func TestMerge(t *testing.T) {
	s, music := newTestService(t)
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	at := func(name string) string { // the command for a row
		s.mu.Lock()
		defer s.mu.Unlock()
		for i, n := range s.tree() {
			if s.pool[n.at].name == name {
				return "row " + string(rune('1'+i))
			}
		}
		t.Fatal("not in the list", name)
		return ""
	}
	size := func(n int) {
		t.Helper()
		waitFor(t, s, "the pool", func() bool { return len(s.pool) == n })
	}
	state := func(want ...string) {
		t.Helper()
		s.mu.Lock()
		defer s.mu.Unlock()
		for _, w := range want {
			if !strings.Contains(s.last, w+"\n") {
				t.Fatalf("no %q in\n%s", w, s.last)
			}
		}
	}
	drums, bass, other := "My Beat Drums (BS-RoFormer SW)", "My Beat Bass (BS-RoFormer SW)", "My Beat Other (BS-RoFormer SW)"
	s.command("row 1")
	s.command("start")
	s.waitPhase(t, "done")
	size(7)

	s.command("merge")
	state("phase=empty", "status=Pick stems to merge", "merge=merge", "opt1=")
	s.command(at("My Beat")) // not a stem
	s.command("start")
	if len(s.picks) != 0 || s.cancel != nil || s.name != "My Beat" {
		t.Fatal(s.picks, s.name)
	}
	s.command(at(other))
	state("status=Pick one more", "opt1=Other", "opt1_on=1", "opt2=")
	s.command("start")
	if s.cancel != nil {
		t.Fatal("one isn't enough")
	}
	s.command(at(bass))
	s.command(at(drums))
	state("phase=mready", "opt3=Drums")
	s.command("opt 3") // the box lets go of it
	s.command(at(drums))
	s.command(at(drums)) // and so does its row
	state("phase=mready", "opt2=Bass", "opt3=")
	before, _ := filepath.Glob(filepath.Join(music, "Samples", "steMPC", "My Beat", "*"))
	s.command("start")
	s.waitPhase(t, "done")
	name := "My Beat Bass + Other (BS-RoFormer SW)"
	file := filepath.Join(music, "Samples", "steMPC", "My Beat", name+".wav")
	if s.status != "1 stem added to the pool" || s.mode != "" || s.focus != name {
		t.Fatal(s.status, s.detail, s.focus)
	}
	size(8)
	if i := slices.IndexFunc(s.pool, func(p poolSample) bool { return p.name == name }); i < 0 || s.pool[i].from != "My Beat" || s.pool[i].stem != "Bass + Other" || s.pool[i].path != file {
		t.Fatal(s.pool)
	}
	one, _, err := readStereo(filepath.Join(filepath.Dir(file), bass+".wav"))
	check(t, err)
	both, _, err := readStereo(file)
	check(t, err)
	for i := range one { // the stand-in for the engine makes every stem the same
		if math.Abs(float64(both[i]-2*one[i])) > 1e-5 {
			t.Fatal("not the sum", i, both[i], one[i])
		}
	}
	if after, _ := filepath.Glob(filepath.Join(filepath.Dir(file), "*")); len(after) != len(before)+1 {
		t.Fatal("left behind", after)
	}
	if left, _ := filepath.Glob(filepath.Join(filepath.Dir(file), ".merged*")); len(left) != 0 {
		t.Fatal("left behind", left)
	}

	pick := func(names ...string) {
		s.command("merge")
		for _, n := range names {
			s.command(at(n))
		}
	}
	pick(bass, other) // the same again
	s.command("start")
	s.waitPhase(t, "done")
	if s.status != "Already in the pool" {
		t.Fatal(s.status)
	}
	x := sine(44100, 200, 44100) // another one of that name is left alone
	check(t, writeWav(file, x, x, false, .1))
	pick(bass, other)
	s.command("start")
	s.waitPhase(t, "done")
	if w, err := audioSHA(file); err != nil || s.stems[0].Name != name+" 2" {
		t.Fatal(w, err, s.stems)
	}
	size(9)

	pick(bass, other) // folded away: not picked any more
	s.command("fold 1")
	state("phase=empty", "status=Pick stems to merge")
	s.command("fold 1")
	s.command("merge")
	state("merge=off", "umodel=BS-RoFormer SW")
	s.command(at(bass))
	s.command("merge") // what is picked for a split is the first one
	state("opt1=Bass", "status=Pick one more")
	s.command(at(other))
	os.Remove(filepath.Join(filepath.Dir(file), other+".wav"))
	s.command("start")
	s.waitPhase(t, "error")
	state("phase=error", "merge=merge")
	s.command(at(other))
	state("phase=empty", "status=Pick one more")
}

func TestCanMerge(t *testing.T) {
	s := &service{pool: []poolSample{
		{name: "A", frames: 10},
		{name: "A Bass (M)", frames: 10, path: "/s/A/1.wav", stem: "Bass", from: "A"},
		{name: "A Bass (M) Dry (N)", frames: 10, path: "/s/A Bass (M)/1.wav", stem: "Dry", from: "A Bass (M)"},
		{name: "A Drums (M)", frames: 10, path: "/s/A/2.wav", stem: "Drums", from: "A"},
		{name: "A Drums (M) 2", frames: 10, path: "/s/A 2/2.wav", stem: "Drums", from: "A"},
		{name: "A Vocals (M)", frames: 9, path: "/s/A/3.wav", stem: "Vocals", from: "A"},
		{name: "B", frames: 10},
		{name: "B Bass (M)", frames: 10, path: "/s/B/1.wav", stem: "Bass", from: "B"},
		{name: "C Bass (M)", frames: 10, path: "/s/C/1.wav", stem: "Bass", from: "C"}, // its sample is gone
	}, mode: merging}
	marks := func(want string) {
		t.Helper()
		got := ""
		for _, n := range s.tree() {
			got += string(rune('0' + s.mark(n)))
		}
		if got != want {
			t.Error(got, "want", want)
		}
	}
	marks("311111313")
	s.picks = []string{"A Bass (M)"}
	marks("323133333")
	s.mode = ""
	marks("000000000")
}
