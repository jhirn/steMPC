package main

// What the MERGE and REMOVE buttons do: they turn the pool's list into one to pick from. Merging adds up stems of one sample into a new
// one, see doMerge. Removing takes samples out of the project, see doUnpool.

import (
	"context"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"regexp"
	"slices"
	"strconv"
	"strings"
	"time"
)

// the modes, as the plugin knows them too
const (
	merging   = "merge"
	unpooling = "unpool" // "delete" is about a model
)

const maxPicks = maxStems // when merging: the picked ones are shown in the boxes of a model's stems

func (s *service) picked(p poolSample) bool { return slices.Contains(s.picks, p.name) }

// canMerge is whether a row of the list can be picked: a stem that lines up with those picked already.
func (s *service) canMerge(n node) bool {
	p := s.pool[n.at]
	if n.deep == 0 || p.stem == "" || p.path == "" || len(s.picks) >= maxPicks {
		return false
	}
	i := slices.IndexFunc(s.pool, s.picked)
	return i < 0 || p.frames == s.pool[i].frames && p.from == s.pool[i].from && filepath.Dir(p.path) == filepath.Dir(s.pool[i].path)
}

// mark is what the list shows on a row in a mode: nothing, a box, a ticked box, or a row that can't be picked.
func (s *service) mark(n node) int {
	switch {
	case s.mode == "":
		return 0
	case s.picked(s.pool[n.at]):
		return 2
	case s.mode == unpooling || s.canMerge(n):
		return 1
	}
	return 3
}

// setMode starts a mode, or leaves it when it is on. A stem that is picked for a split is the first one to merge.
func (s *service) setMode(m string) {
	if m == s.mode {
		m = ""
	}
	s.mode, s.picks, s.asked = m, nil, time.Time{}
	s.seeking = nil
	s.again()
	if s.phase == "error" {
		s.settle()
	}
	if m != merging {
		return
	}
	for _, n := range s.tree() {
		if s.pool[n.at].name == s.name && s.canMerge(n) {
			s.picks = []string{s.name}
			return
		}
	}
}

// tick picks a row, or lets go of it.
func (s *service) tick(n node, to string) {
	p := s.pool[n.at]
	s.asked = time.Time{}
	switch {
	case s.picked(p):
		s.picks = slices.DeleteFunc(s.picks, func(x string) bool { return x == p.name })
		s.previews++
		s.preview = 0
	case s.mode == unpooling:
		if s.Audition && to != "" {
			s.play(n.at, to)
		}
		s.settle()
		s.canUnpool(p, func() {
			if !s.picked(p) {
				s.picks, s.asked = append(s.picks, p.name), time.Time{}
			}
		})
	case s.canMerge(n):
		s.picks = append(s.picks, p.name)
		if s.Audition && to != "" {
			s.play(n.at, to)
		}
	default:
		return
	}
	if s.phase == "error" {
		s.settle()
	}
}

// dropPicks lets go of picked samples that are folded away or no longer in the project.
func (s *service) dropPicks() {
	if len(s.picks) == 0 {
		return
	}
	there := map[string]bool{}
	for _, n := range s.tree() {
		there[s.pool[n.at].name] = n.deep > 0 || s.mode == unpooling
	}
	before := len(s.picks)
	s.picks = slices.DeleteFunc(s.picks, func(x string) bool { return !there[x] })
	if len(s.picks) != before {
		s.asked = time.Time{} // it was about other samples
	}
}

// mergePhase is what the screen shows while merging.
func (s *service) mergePhase() (phase, status string) {
	switch {
	case s.phase == "work" && !s.dlBusy:
		return "mwork", s.status
	case s.phase == "error":
		return "error", s.status
	case len(s.picks) == 0:
		return "empty", "Pick stems to merge"
	case len(s.picks) == 1:
		return "empty", "Pick one more"
	}
	return "mready", ""
}

var modelOf = regexp.MustCompile(`\(([^()]*)\)(?: \d+)?$`)

// mergedName puts a merged stem's name together: the sample, each stem once and in the usual order, and the model.
func mergedName(l []poolSample) string {
	var stems []string
	by := ""
	for i, p := range l {
		for _, n := range strings.Split(p.stem, " + ") {
			if !slices.Contains(stems, n) {
				stems = append(stems, n)
			}
		}
		of := "Merged"
		if m := modelOf.FindStringSubmatch(p.name); m != nil {
			of = m[1]
		}
		if i > 0 && of != by {
			of = "Merged"
		}
		by = of
	}
	what := strings.Join(model{Stems: stems}.shown(), " + ")
	if len(l[0].from)+len(what)+len(by) > 200 { // a file's name can't be longer than 255
		what = count(len(stems), "stem")
	}
	return fmt.Sprintf("%s %s (%s)", l[0].from, what, by)
}

// mix adds up the stems' audio. gain keeps the sum from clipping.
func mix(ctx context.Context, l []poolSample, progress func(float64)) (sum stem, gain float32, err error) {
	for i, p := range l {
		if ctx.Err() != nil {
			return sum, 0, ctx.Err()
		}
		progress(float64(i) / float64(len(l)+1))
		var x stem
		if x.l, x.r, err = readStereo(p.path); err != nil {
			return sum, 0, fmt.Errorf("can't read %s: %w", p.name, err)
		}
		if i == 0 {
			sum = x
			continue
		}
		if len(x.l) != len(sum.l) {
			return sum, 0, errors.New("the stems aren't equally long")
		}
		for j := range x.l {
			sum.l[j] += x.l[j]
			sum.r[j] += x.r[j]
		}
	}
	gain = 1
	if top := sum.peak(); top > 1 {
		gain = 1 / top
	}
	return sum, gain, nil
}

// doMerge makes one sample of the picked stems and puts it into the pool. The stems stay as they are.
func (s *service) doMerge(ctx context.Context) error {
	s.mu.Lock()
	var l []poolSample
	for _, n := range s.picks {
		if i := slices.IndexFunc(s.pool, func(p poolSample) bool { return p.name == n }); i >= 0 {
			l = append(l, s.pool[i])
		}
	}
	inPool := map[string]string{}
	for _, p := range s.pool {
		inPool[p.name] = p.path
	}
	s.mu.Unlock()
	if len(l) < 2 {
		return errors.New("pick two stems or more")
	}
	if need := int(l[0].frames*16>>20) + 50; memAvailableMB() < need {
		return fmt.Errorf("not enough free memory: %d MB needed", need)
	}
	sum, gain, err := mix(ctx, l, func(p float64) { s.show("work", "Merging", "", p) })
	if err != nil {
		return err
	}
	dir := filepath.Dir(l[0].path)
	tmp := filepath.Join(dir, ".merged.new")
	defer os.Remove(tmp)
	if err := writeWav(tmp, sum.l, sum.r, false, gain); err != nil {
		return fmt.Errorf("can't save the merged stem: %w", err)
	}
	if ctx.Err() != nil {
		return ctx.Err()
	}
	sha, err := audioSHA(tmp)
	if err != nil {
		return err
	}
	// Projects may use a file of this name with other audio, so that one is left alone and this one gets a number. The folder
	// has one too when another sample has the same name.
	base, n := mergedName(l), 1
	if v, ok := strings.CutPrefix(filepath.Base(dir), l[0].from+" "); ok {
		if k, err := strconv.Atoi(v); err == nil {
			n = k
		}
	}
	var f made
	for ; ; n++ {
		f.Name = base
		if n > 1 {
			f.Name += fmt.Sprintf(" %d", n)
		}
		f.Path = filepath.Join(dir, f.Name+".wav")
		if at, ok := inPool[f.Name]; ok && at != f.Path {
			continue
		}
		if _, err := os.Lstat(f.Path); os.IsNotExist(err) {
			if err := os.Rename(tmp, f.Path); err != nil {
				return fmt.Errorf("can't save the merged stem: %w", err)
			}
			break
		} else if err != nil {
			return err
		}
		if old, err := audioSHA(f.Path); err == nil && old == sha {
			break
		}
	}
	_, there := inPool[f.Name]
	s.mu.Lock()
	s.mode, s.picks = "", nil
	if there {
		s.focus = f.Name
		s.phase, s.status, s.detail, s.prog = "done", "Already in the pool", "", 1
		s.mu.Unlock()
		return nil
	}
	if !s.pending { // else those still have to go to the pool as well
		s.stems = nil
	}
	s.stems, s.pending = append(slices.Clone(s.stems), f), true
	s.keepStems()
	s.mu.Unlock()
	s.finish(ctx, "")
	return nil
}
