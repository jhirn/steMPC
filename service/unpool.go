package main

// Removing: samples taken out of the project's pool. Their files stay where they are, so only samples that have a file of their own can
// go. A recording that was never saved is only in the pool. One that is only in a saved project may go from there too when it is saved again.

import (
	"context"
	"errors"
	"fmt"
	"slices"
	"time"
)

// unpoolPhase is what the screen shows while removing.
func (s *service) unpoolPhase() (phase, status, detail string) {
	switch {
	case s.phase == "work" && !s.dlBusy:
		return "mwork", s.status, ""
	case s.phase == "error":
		return "error", s.status, s.detail
	case len(s.seeking) > 0:
		return "empty", "Looking for its file", ""
	case len(s.picks) == 0:
		return "empty", "Pick samples to remove", ""
	case !s.asked.IsZero():
		return "dsure", "Remove " + count(len(s.picks), "sample") + "?", "Pads that use them go silent"
	}
	return "dready", "", ""
}

const askFor = 600 * time.Millisecond // a second touch sooner than this is the first one still

// canUnpool picks a sample to remove once a file of its own is found; s.mu is held.
func (s *service) canUnpool(p poolSample, picked func()) {
	if p.path != "" && !inProject(p.path) && p.is(p.path) {
		picked()
		return
	}
	if s.seeking[p.name] {
		return
	}
	if s.seeking == nil {
		s.seeking = map[string]bool{}
	}
	seeking := s.seeking // another one when the mode is left
	seeking[p.name] = true
	go func() {
		path := findFile(p, nil, s.drives(), true)
		s.mu.Lock()
		defer s.mu.Unlock()
		defer s.publish()
		delete(seeking, p.name)
		i := slices.IndexFunc(s.pool, func(x poolSample) bool { return x.name == p.name && x.frames == p.frames })
		if s.mode != unpooling || s.seeking == nil || i < 0 || s.cancel != nil {
			return
		}
		if path == "" {
			s.fail("Only in this project", "Save it as a sample first")
			return
		}
		s.pool[i].path = path
		picked()
	}()
}

// askToUnpool asks first, and removes when it is told to again.
func (s *service) askToUnpool() {
	switch {
	case len(s.seeking) > 0:
	case len(s.picks) == 0:
		s.settle() // it was TRY AGAIN
	case s.asked.IsZero():
		s.settle()
		s.asked = time.Now()
	case time.Since(s.asked) >= askFor:
		s.asked = time.Time{}
		s.phase, s.status, s.preview = "work", "Removing", 0
		s.previews++
		s.background(s.doUnpool)
	}
}

// doUnpool has the script take the picked samples out of the project, and looks at what is left: the script that MPC has loaded may be
// the one from before an update, which doesn't know how.
func (s *service) doUnpool(ctx context.Context) error {
	s.mu.Lock()
	names := slices.Clone(s.picks)
	for _, p := range s.pool {
		if slices.Contains(names, p.name) && !p.is(p.path) { // gone since it was picked
			s.mu.Unlock()
			return errors.New("a file is gone, pick them again")
		}
	}
	s.mu.Unlock()
	if n, _, err := s.ask(ctx, "stop", nil, 4*time.Second); err != nil {
		return errors.New("restart MPC once, then try again")
	} else if n == 0 {
		return errors.New("stop playback first")
	}
	var l []made
	for _, n := range names {
		l = append(l, made{n, n})
	}
	if _, _, err := s.ask(ctx, "remove", l, 25*time.Second); err != nil && ctx.Err() == nil {
		return errors.New("MPC didn't answer")
	}
	_, text, err := s.ask(context.Background(), "list", nil, 30*time.Second)
	if err != nil {
		return errors.New("MPC didn't answer")
	}
	left, there := 0, map[string]bool{}
	for _, p := range parsePool(text) {
		there[p.name] = true
		if slices.Contains(names, p.name) {
			left++
		}
	}
	if left == len(names) {
		return errors.New("restart MPC once, then try again")
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	s.mode, s.picks = "", nil
	s.pool = slices.DeleteFunc(slices.Clone(s.pool), func(p poolSample) bool { return slices.Contains(names, p.name) && !there[p.name] })
	if slices.Contains(names, s.name) && !there[s.name] {
		s.sample, s.name = "", ""
	}
	s.settle() // SPLIT can bring stems back from their files
	if left > 0 {
		s.fail(fmt.Sprintf("MPC kept %d of %d", left, len(names)), "")
	}
	go s.readPool()
	return nil
}
