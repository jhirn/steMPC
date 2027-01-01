package main

// Models the user put in a folder themselves: any GGUF file there that isn't one of the list. What to call its stems can
// be in a text file of the same name, "Vocals, Drums" in the order the model makes them, because the model doesn't say.

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"
)

const settled = 10 * time.Second // how long a file must have been left alone: it may still be being copied

func namesFile(p string) string { return strings.TrimSuffix(p, filepath.Ext(p)) + ".txt" }

// fileNames are what the files of these models can be called, also those of a Gen1 MPC.
func fileNames(l []model) map[string]bool {
	n := map[string]bool{}
	for _, m := range l {
		n[m.ID+".gguf"], n[m.ID+"-8bit.gguf"], n[filepath.Base(m.path(""))] = true, true, true
	}
	return n
}

// ready means it can split now.
func (s *service) ready(m model) bool { return s.has(m) && m.bad == "" && !m.raw }

// findOwn looks for the user's own models, and tells whether anything changed. The Gen1 engine only runs models it was fitted to.
func (s *service) findOwn() bool {
	if gen1 {
		return false
	}
	rest := slices.DeleteFunc(slices.Clone(s.models), func(m model) bool { return m.own })
	known := fileNames(rest)
	var found []model
	for _, dir := range s.shelves() {
		l, _ := os.ReadDir(dir)
		for _, e := range l {
			n := e.Name()
			if known[n] || strings.HasPrefix(n, ".") || !strings.HasSuffix(n, ".gguf") {
				continue
			}
			if m, ok := s.ownModel(filepath.Join(dir, n)); ok {
				known[n] = true
				found = append(found, m)
			}
		}
	}
	same := slices.EqualFunc(found, s.owned, func(a, b model) bool { return a.ID == b.ID })
	s.owned, s.models = found, append(rest, found...)
	if s.open && s.looked().ID != s.look { // its page has nothing to show any more
		s.open = false
	}
	return !same
}

// ownModel reads what a file says about itself. Its id changes when the file or the names do, so that stems made before aren't
// taken for those of another model.
func (s *service) ownModel(p string) (m model, ok bool) {
	st, err := os.Stat(p)
	if err != nil || !st.Mode().IsRegular() {
		return
	}
	if age := time.Since(st.ModTime()); age >= 0 && age < settled {
		return
	}
	names, _ := os.ReadFile(namesFile(p))
	n := filepath.Base(p)
	sum := sha256.Sum256(fmt.Appendf(nil, "%s\n%d\n%d\n%s", n, st.Size(), st.ModTime().Unix(), names))
	id := "own-" + hex.EncodeToString(sum[:8])
	for _, m := range s.owned {
		if m.ID == id {
			return m, true
		}
	}
	m = model{ID: id, Name: strings.TrimSuffix(n, ".gguf"), Local: n, Size: st.Size(), own: true, About: "Your own model"}
	f, err := os.Open(p)
	if err != nil {
		return
	}
	defer f.Close()
	g, err := readGGUF(f)
	switch {
	case err != nil:
		m.bad = err.Error()
	case st.Size() < g.size:
		m.bad = "the file isn't complete"
	case g.stems > maxStems:
		m.bad = fmt.Sprintf("it makes %d stems: the limit is %d", g.stems, maxStems)
	}
	if m.bad != "" {
		m.bad = strings.ToUpper(m.bad[:1]) + m.bad[1:]
		m.About = m.bad
		return m, true
	}
	m.raw = slices.ContainsFunc(g.tensors, func(t ggufTensor) bool { return t.kind == ggmlBF16 })
	m.Stems, m.Rest = stemNames(string(names), g.stems)
	return m, true
}

// stemNames are what the user called the stems. One name more than the model makes is for what is left over.
func stemNames(text string, n int) (l []string, rest string) {
	for _, x := range strings.FieldsFunc(text, func(r rune) bool { return r == ',' || r == '\n' || r == '\r' }) {
		if x = strings.TrimSpace(x); x != "" && !slices.Contains(l, fileName(x)) {
			l = append(l, fileName(x))
		}
	}
	if len(l) == n+1 && len(l) <= maxStems {
		return l[:n], l[n]
	}
	if len(l) != n {
		l = nil
		for i := range n {
			l = append(l, fmt.Sprintf("Stem %d", i+1))
		}
	}
	if n == 1 {
		rest = "Rest"
	}
	return
}

// doConvert gives the model on show the number format the engine is fast with, in a copy that then takes its place, and selects it.
func (s *service) doConvert(ctx context.Context) error {
	s.mu.Lock()
	m := s.looked()
	p := m.path(s.home(m))
	s.mu.Unlock()
	show := func(done float64) {
		s.mu.Lock()
		defer s.mu.Unlock()
		s.dlProg = done
		s.publish()
	}
	made := p + ".new"
	defer os.Remove(made) // not there any more when it went well
	if err := copyFile(ctx, p, made, func(n int64) { show(.5 * float64(n) / float64(m.Size)) }); err != nil {
		return err
	}
	if err := toF16(made, func(n int64) { show(.5 + .5*float64(n)/float64(m.Size)) }); err != nil {
		return err
	}
	if ctx.Err() != nil {
		return ctx.Err()
	}
	old := time.Now().Add(-2 * settled) // it is whole, no need to wait
	os.Chtimes(made, old, old)
	if err := os.Rename(made, p); err != nil {
		return err
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	s.findOwn()
	for _, x := range s.owned {
		if x.Local == m.Local && s.ready(x) {
			s.look, s.used = x.ID, x.ID
			s.keepChoice()
			if s.phase == "model" {
				s.settle()
			}
		}
	}
	return nil
}

func copyFile(ctx context.Context, from, to string, progress func(done int64)) error {
	in, err := os.Open(from)
	if err != nil {
		return err
	}
	defer in.Close()
	out, err := os.Create(to)
	if err != nil {
		return err
	}
	defer out.Close()
	for done := int64(0); ; {
		n, err := io.CopyN(out, in, 16<<20)
		if done += n; err == io.EOF {
			return out.Sync()
		} else if err != nil {
			return err
		}
		if ctx.Err() != nil {
			return ctx.Err()
		}
		progress(done)
	}
}
