package main

import (
	"context"
	"fmt"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestUnpool(t *testing.T) {
	s, music := newTestService(t)
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	size := func(n int) {
		t.Helper()
		waitFor(t, s, "the pool", func() bool { return len(s.pool) == n && s.cancel == nil })
	}
	state := func(want ...string) {
		t.Helper()
		for _, w := range want {
			if !s.says(w) {
				t.Fatalf("no %q in\n%s", w, s.last)
			}
		}
	}
	sure := func() { // a second touch, not the first one twice
		s.command("start")
		s.command("start")
		state("phase=dsure")
		s.mu.Lock()
		s.asked = s.asked.Add(-askFor)
		s.mu.Unlock()
		s.command("start")
	}
	s.command("row 1")
	s.command("start")
	s.waitPhase(t, "done")
	size(7)
	s.command("unpool")
	state("merge=unpool", "phase=empty", "status=Pick samples to remove", "opt1=")
	s.command("start")
	state("phase=empty")
	s.command("row 2")
	s.command("row 3")
	state("phase=dready")
	s.command("start")
	state("phase=dsure", "status=Remove 2 samples?")
	s.command("cancel")
	state("phase=dready")
	s.command("start")
	s.command("row 3") // another choice: asks again
	state("phase=dready")
	s.command("start")
	state("status=Remove 1 sample?")
	s.command("merge") // the modes take turns
	state("merge=merge", "status=Pick stems to merge")
	s.command("unpool")
	state("merge=unpool", "status=Pick samples to remove")

	old := filepath.Join(s.dir, "old-script")
	os.WriteFile(old, nil, 0644) // MPC still has the script from before an update
	s.command("row 2")
	name := s.picks[0]
	sure()
	s.waitPhase(t, "error")
	state("phase=error", "detail=restart MPC once, then try again")
	if len(s.pool) != 7 {
		t.Fatal(s.pool)
	}
	os.Remove(old)
	sure()
	s.waitPhase(t, "ready")
	state("merge=off", "phase=ready")
	size(6)
	for _, p := range s.pool {
		if p.name == name {
			t.Fatal("still there")
		}
	}
	if _, err := os.Stat(filepath.Join(music, "Samples", "steMPC", "My Beat", name+".wav")); err != nil {
		t.Fatal("its file is gone", err)
	}
	s.command("unpool") // the sample that is picked for a split, with a stem
	s.command("row 1")
	s.command("row 2")
	sure()
	s.waitPhase(t, "ready")
	size(4)
	if s.name != "" || s.sample != "" || !strings.Contains(s.last, "status=Pick a sample") {
		t.Fatal(s.name, s.last)
	}
	if _, err := os.Stat(filepath.Join(music, "My Beat.wav")); err != nil {
		t.Fatal("its file is gone", err)
	}
}

func TestUnpoolOnlyWithAFile(t *testing.T) {
	s, music := newTestService(t)
	ctx, stop := context.WithCancel(context.Background())
	defer stop()
	go scriptStandIn(ctx, s)
	waitFor(t, s, "the pool", func() bool { return len(s.pool) > 0 && s.cancel == nil })
	s.mu.Lock()
	in := filepath.Join(music, "X_[ProjectData]")
	check(t, os.MkdirAll(in, 0755))
	check(t, os.Rename(filepath.Join(music, "My Beat.wav"), filepath.Join(in, "My Beat.wav")))
	at := 1
	for i, n := range s.tree() {
		s.pool[n.at].path = ""
		if s.pool[n.at].name == "My Beat" {
			s.pool[n.at].path = filepath.Join(in, "My Beat.wav") // found there when it was split
			at = i + 1
		}
	}
	s.mu.Unlock()
	s.command("unpool")
	s.command(fmt.Sprint("row ", at))
	s.waitPhase(t, "error")
	if !s.says("status=Only in this project") || len(s.picks) != 0 {
		t.Fatal(s.picks, s.last)
	}
	s.command("start")
	if !s.says("status=Pick samples to remove") {
		t.Fatal(s.last)
	}
	check(t, os.Rename(filepath.Join(in, "My Beat.wav"), filepath.Join(music, "My Beat.wav")))
	s.command(fmt.Sprint("row ", at))
	waitFor(t, s, "the pick", func() bool { return len(s.picks) == 1 })
}
