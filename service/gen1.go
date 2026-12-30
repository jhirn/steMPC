package main

// The 32-bit MPCs (Gen1: One, One+, Live, Live II, X, Key and Force). They have an engine of their own (engine-gen1/), which
// answers the same command line as bs_roformer-cli but runs only the models below, with 8-bit weights.

import (
	"context"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"time"
)

var gen1 = runtime.GOARCH == "arm"

// eightBit has the models that engine runs: how large each is once its weights are 8-bit, the memory a split takes, about how many
// seconds 4 s of a sample take on an MPC One+ (timed for sw6, kim and kar-gabox, the others by their number of operations), and how much of the sample it hears at a time, if not the usual 4 s. Karaoke was made for
// 11 s; with 8 it comes closer to that than with 4.
var eightBit = map[string]struct {
	size    int64
	mb      int
	seconds float64
	chunk   int
}{
	"sw6":          {179451520, 90, 38, 0},
	"anvuew":       {53210976, 90, 36, 0},
	"kim":          {233150912, 140, 34, 0},
	"gabox-bs-voc": {163787648, 190, 115, 0},
	"kar-gabox":    {233150912, 250, 36, 2 * chunk},
	"dereverb":     {93292608, 130, 57, 0},
	"deecho2":      {117368736, 100, 25, 0},
	"denoise":      {233150912, 140, 34, 0},
	"crowd":        {233150912, 140, 34, 0},
	"duet-aufr33":  {135311520, 130, 47, 0},
	"viperx-1053":  {101290368, 130, 60, 0},
}

// lineup is the models this MPC can run. The 8-bit ones are models of their own, with their own file, name and record of stems: a card
// or a folder of stems that moves to a Gen2 MPC must not pass them off as the full ones.
func lineup(all []model, dir string) (l []model) {
	if !gen1 {
		return all
	}
	for _, m := range all {
		if m.Eight = eightBit[m.ID].size; m.Eight > 0 {
			m.ID, m.Name, m.Local = m.ID+"-8bit", m.Name+" 8-bit", ""
			m.engine = filepath.Join(dir, "bs_roformer-cli")
			m.chunk = eightBit[strings.TrimSuffix(m.ID, "-8bit")].chunk
			l = append(l, m)
		}
	}
	return
}

// percent keeps what the engine writes, and passes on each "45 %" in it.
type percent struct {
	tail
	at func(p float64)
}

func (w *percent) Write(p []byte) (int, error) {
	w.tail.Write(p)
	var n int
	var sign string
	if k, _ := fmt.Sscanf(w.last(), "%d %1s", &n, &sign); k == 2 && sign == "%" {
		w.at(float64(n) / 100)
	}
	return len(p), nil
}

// toEight turns the downloaded F16 file into the smaller one the Gen1 engine reads, and removes the download.
func (m model) toEight(ctx context.Context, from, to string, progress func(p float64)) error {
	made := to + ".new"
	c := exec.CommandContext(ctx, m.engine, "-make", from, made)
	log := &percent{at: progress}
	progress(0)
	c.Stdout, c.Stderr = log, log
	err := c.Run()
	if ctx.Err() != nil {
		os.Remove(made)
		return ctx.Err()
	}
	if err != nil {
		os.Remove(made)
		return fmt.Errorf("the model couldn't be converted: %v: %s", err, log.last())
	}
	if err := os.Rename(made, to); err != nil {
		return err
	}
	return os.Remove(from)
}

// forModels leaves out what isn't a drive of the user's: a Gen1 MPC has its own partitions in /media too.
func forModels(drives []string) (l []string) {
	for _, d := range drives {
		if n := filepath.Base(d); !gen1 || !strings.HasPrefix(n, "az01-") && !strings.HasPrefix(n, "acvs-") {
			l = append(l, d)
		}
	}
	return
}

// needMB is the free memory a split needs.
func needMB(m model, seconds float64) int {
	if gen1 { // the engine stops when less than 200 MB are free
		return 260 + eightBit[strings.TrimSuffix(m.ID, "-8bit")].mb + int(seconds/60*90)
	}
	return 550 + int(m.Size/1e6) + int(seconds/60*450)
}

// chunkTime is how long a chunk takes, until this run has shown it.
func (m model) chunkTime() time.Duration {
	each := 7. // on an MPC Live III
	if gen1 {
		each = eightBit[strings.TrimSuffix(m.ID, "-8bit")].seconds
	}
	return time.Duration(each * float64(m.chunkSize()) / chunk * float64(time.Second))
}

// progressEvery is how often a split tells the screen how far it is. Drawing the page takes processor time, and on a Gen1 MPC the
// engine uses all four cores.
var progressEvery = func() time.Duration {
	if gen1 {
		return time.Second
	}
	return 250 * time.Millisecond
}()
