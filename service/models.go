package main

import (
	"context"
	"crypto/sha256"
	_ "embed"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"os"
	"path/filepath"
	"syscall"
	"time"
)

// model is a file on Hugging Face at a pinned revision. Rest is what remains of the sample once the engine's Stems are
// taken out; "" for a model whose stems already add up to all of it.
type model struct {
	ID, Name, By, Repo, Rev, File string
	SHA256, URL, Local            string
	Size                          int64
	Eight                         int64    `json:"-"` // its size on a Gen1 MPC, where it is kept with 8-bit weights; 0 on others
	engine                        string   // what makes that one
	chunk                         int      // how much of a sample it hears at a time, if not the usual 4 s
	Stems                         []string // the engine's output order
	Rest, About, Licence          string
	Group                         string // instruments, vocals or cleanup
	Old                           bool   // no longer offered; listed only where it is installed
	own                           bool   // a file the user put there (own.go)
	raw                           bool   // and its weights still have to be converted
	bad                           string // or why it can't be used
}

//go:embed catalog.json
var catalogJSON []byte

// models is written by tools/models/catalog.py. The first is the default.
var models = func() (l []model) {
	if err := json.Unmarshal(catalogJSON, &l); err != nil {
		panic(err)
	}
	return
}()

func (m model) url() string {
	if m.URL != "" {
		return m.URL
	}
	return "https://huggingface.co/" + m.Repo + "/resolve/" + m.Rev + "/" + (&url.URL{Path: m.File}).EscapedPath()
}

func (m model) path(dir string) string {
	if m.Local != "" {
		return filepath.Join(dir, m.Local)
	}
	return filepath.Join(dir, m.ID+".gguf")
}

// installed means the full size is there: the checksum was checked before the file got its name.
func (m model) installed(dir string) bool {
	st, err := os.Stat(m.path(dir))
	return err == nil && m.kept() > 0 && st.Size() == m.kept()
}

// kept is the size of the file that stays on the drive.
func (m model) kept() int64 {
	if m.Eight > 0 {
		return m.Eight
	}
	return m.Size
}

func fileSHA(path string, progress func(done int64)) (string, error) {
	f, err := os.Open(path)
	if err != nil {
		return "", err
	}
	defer f.Close()
	h, b := sha256.New(), make([]byte, 1<<20)
	for done := int64(0); ; {
		n, err := f.Read(b)
		h.Write(b[:n])
		if done += int64(n); err == io.EOF {
			break
		} else if err != nil {
			return "", err
		}
		progress(done)
	}
	return hex.EncodeToString(h.Sum(nil)), nil
}

// step is what a download is at. Only a Gen1 MPC converts.
type step int

const (
	fetching step = iota
	checking
	converting
)

var errGone = errors.New("No longer on Hugging Face")

// room is the free space a download needs. On a Gen1 MPC the download and the converted model are both there for a while.
func (m model) room() int64 { return m.Size + m.Eight + 50<<20 }

// download resumes a part file, checks the checksum, then puts the model in place. progress gets each step and how
// much of it is done, from 0 to 1.
func (m model) download(ctx context.Context, dir string, progress func(s step, done float64)) error {
	if err := os.MkdirAll(dir, 0755); err != nil {
		return err
	}
	part, checked := m.path(dir)+".part", m.path(dir)+".gen1"
	convert := func() error {
		return m.toEight(ctx, checked, m.path(dir), func(p float64) { progress(converting, p) })
	}
	var have int64
	done := false // a checked download that only has to be converted
	if st, err := os.Stat(checked); err == nil && m.Eight > 0 {
		if done = st.Size() == m.Size; done {
			have = m.Size
		} else {
			os.Remove(checked)
		}
	}
	if st, err := os.Stat(part); err == nil && !done {
		have = st.Size()
	}
	if have > m.Size {
		os.Remove(part)
		have = 0
	}
	var fs syscall.Statfs_t
	if syscall.Statfs(dir, &fs) == nil {
		if free := int64(fs.Bavail) * int64(fs.Bsize); free < m.room()-have {
			return fmt.Errorf("%s needed, %s free", mb(m.room()-have), mb(free))
		}
	}
	if done {
		return convert()
	}
	for try := 0; have < m.Size; try++ {
		n, err := m.fetch(ctx, part, have, func(n int64) { progress(fetching, float64(n)/float64(m.Size)) })
		if n > have {
			try = 0
		}
		have = n
		if ctx.Err() != nil {
			return ctx.Err()
		}
		if err == errGone {
			return err
		}
		if err != nil && try >= 4 {
			return fmt.Errorf("download failed: %w", err)
		}
		if have < m.Size {
			select {
			case <-time.After(2 * time.Second):
			case <-ctx.Done():
				return ctx.Err()
			}
		}
	}
	// the first part of checking is the checksum, the rest the number format
	const first = .25
	sum, err := fileSHA(part, func(n int64) { progress(checking, first*float64(n)/float64(m.Size)) })
	if err != nil {
		return err
	}
	if sum != m.SHA256 {
		os.Remove(part)
		return errors.New("the downloaded model is not the expected file; it was deleted")
	}
	if err := toF16(part, func(n int64) { progress(checking, first+(1-first)*float64(n)/float64(m.Size)) }); err != nil {
		os.Remove(part)
		return err
	}
	if m.Eight > 0 {
		// under a name of its own: its checksum is another one now, so a conversion that was broken off has to skip that check
		if err := os.Rename(part, checked); err != nil {
			return err
		}
		return convert()
	}
	return os.Rename(part, m.path(dir))
}

func (m model) fetch(ctx context.Context, part string, have int64, progress func(int64)) (int64, error) {
	ctx, stop := context.WithCancel(ctx)
	defer stop()
	stall := time.AfterFunc(30*time.Second, stop)
	defer stall.Stop()
	req, err := http.NewRequestWithContext(ctx, "GET", m.url(), nil)
	if err != nil {
		return have, err
	}
	req.Header.Set("User-Agent", "stempc")
	if have > 0 {
		req.Header.Set("Range", fmt.Sprintf("bytes=%d-", have))
	}
	res, err := http.DefaultClient.Do(req)
	if err != nil {
		return have, err
	}
	defer res.Body.Close()
	flag := os.O_CREATE | os.O_WRONLY | os.O_APPEND
	switch res.StatusCode {
	case 206:
	case 200:
		flag, have = os.O_CREATE|os.O_WRONLY|os.O_TRUNC, 0
	case 401, 403, 404, 410: // what Hugging Face says about a model that was deleted or made private
		return have, errGone
	default:
		return have, fmt.Errorf("the server answered %s", res.Status)
	}
	f, err := os.OpenFile(part, flag, 0644)
	if err != nil {
		return have, err
	}
	defer f.Close()
	b := make([]byte, 256<<10)
	for {
		n, e := res.Body.Read(b)
		if n > 0 {
			stall.Reset(30 * time.Second)
			if have+int64(n) > m.Size {
				return have, errors.New("the file is larger than expected")
			}
			if _, err := f.Write(b[:n]); err != nil {
				return have, err
			}
			have += int64(n)
			progress(have)
		}
		if e == io.EOF {
			return have, nil
		}
		if e != nil {
			return have, e
		}
	}
}
