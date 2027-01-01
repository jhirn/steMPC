package main

import (
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"
	"time"
)

func TestOwnModels(t *testing.T) {
	s := &service{dir: t.TempDir(), run: t.TempDir(), shelf: shelf{models: models}}
	dir := s.modelDir()
	old := time.Now().Add(-time.Minute)
	put := func(name string, b []byte, at time.Time) {
		os.MkdirAll(dir, 0755)
		p := filepath.Join(dir, name)
		if err := os.WriteFile(p, b, 0644); err != nil {
			t.Fatal(err)
		}
		os.Chtimes(p, at, at)
	}
	whole := testGGUF("bs_roformer", 2, ggmlF16, 5000)
	put("My Mix.gguf", whole, old)
	put("My Mix.txt", []byte("Kick, Snare\n"), old)
	put("bf.gguf", testGGUF("mel_band_roformer", 1, ggmlBF16, 5000), old)
	put("half.gguf", whole[:len(whole)-100], old)
	put("big.gguf", testGGUF("bs_roformer", 9, ggmlF16, 50), old)
	put("copying.gguf", whole, time.Now())
	put("._My Mix.gguf", whole, old)
	put(models[1].ID+".gguf", whole, old) // one of the list, not whole
	s.loadModels()
	s.settle()
	get := func(name string) model {
		t.Helper()
		for _, m := range s.owned {
			if m.Name == name {
				return m
			}
		}
		t.Fatal("not found:", name)
		return model{}
	}
	if len(s.owned) != 4 || len(s.models) != len(models)+4 {
		t.Fatal(len(s.owned), len(s.models))
	}
	if m := get("My Mix"); !slices.Equal(m.names(), []string{"Kick", "Snare"}) || s.model().ID != m.ID {
		t.Fatal(m, "should be the one in use: no other is here")
	}
	if get("half").bad == "" || !strings.Contains(get("big").bad, "9 stems") {
		t.Fatal(get("half").bad, get("big").bad)
	}
	s.command("use " + get("half").ID)
	if s.used != get("My Mix").ID {
		t.Fatal("a broken one was selected")
	}

	// BF16 is converted when it is selected
	if m := get("bf"); !m.raw || !slices.Equal(m.names(), []string{"Stem 1", "Rest"}) {
		t.Fatal(m)
	}
	s.command("use " + get("bf").ID)
	for i := 0; ; i++ {
		s.mu.Lock()
		busy := s.cancel != nil
		s.mu.Unlock()
		if !busy {
			break
		}
		if i > 200 {
			t.Fatal("still converting")
		}
		time.Sleep(10 * time.Millisecond)
	}
	if m := get("bf"); m.raw || s.used != m.ID || s.dlText != "" {
		t.Fatal(m, s.used, s.dlText)
	}

	// other names make it another model, but it stays selected
	was := s.used
	put("bf.txt", []byte("Vocals, Music"), old)
	s.checkDrives()
	if m := get("bf"); m.ID == was || s.used != m.ID || m.Rest != "Music" {
		t.Fatal(m, s.used)
	}
	s.command("open " + s.used)
	s.command("remove")
	s.command("delete")
	if _, err := os.Stat(filepath.Join(dir, "bf.txt")); err == nil || len(s.owned) != 3 || s.used != get("My Mix").ID || s.open {
		t.Fatal("not removed", s.used, s.open)
	}
}

// A model that was taken off Hugging Face can't be downloaded, but it works where it is, also when it comes back from a copy.
func TestGoneFromHuggingFace(t *testing.T) {
	gone := httptest.NewServer(http.NotFoundHandler())
	defer gone.Close()
	file := testGGUF("bs_roformer", 1, ggmlF16, 5000)
	a := model{ID: "a", Name: "A", URL: gone.URL, Size: int64(len(file)), Stems: []string{"Vocals"}, Rest: "Music"}
	b := a
	b.ID, b.Name = "b", "B"
	s := &service{dir: t.TempDir(), run: t.TempDir(), shelf: shelf{models: []model{a, b}}}
	p := b.path(s.modelDir())
	os.MkdirAll(s.modelDir(), 0755)
	os.WriteFile(p, file, 0644)
	s.loadModels()
	s.settle()
	if s.used != "b" || !s.ready(s.model()) {
		t.Fatal("not usable offline")
	}
	s.command("get a")
	for i := 0; i < 100; i++ {
		s.mu.Lock()
		busy := s.cancel != nil
		s.mu.Unlock()
		if !busy {
			break
		}
		time.Sleep(10 * time.Millisecond)
	}
	if s.dlText != "No longer on Hugging Face" || s.used != "b" || !s.ready(s.model()) {
		t.Fatal(s.dlText, s.used)
	}
	os.Rename(p, p+"-copy")
	if s.has(b) {
		t.Fatal("it is gone")
	}
	os.Rename(p+"-copy", p)
	s.checkDrives()
	if !s.has(b) || len(s.owned) != 0 || !slices.Equal(s.byID("b").names(), []string{"Vocals", "Music"}) {
		t.Fatal("a copy put back should be the same model")
	}
}
