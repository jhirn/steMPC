package main

// Reading a model file's header, and turning BF16 weights into F16, the only format the engine's fast kernels take.

import (
	"bufio"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"math"
	"os"
)

const (
	ggmlF32  = 0
	ggmlF16  = 1
	ggmlI32  = 26
	ggmlBF16 = 30
)

type ggufTensor struct {
	kind   uint32
	kindAt int64 // where the header has it
	off, n int64 // in the data; elements
}

type ggufInfo struct {
	arch    string
	stems   int
	tensors []ggufTensor
	data    int64
	size    int64 // how long the whole file has to be
}

type ggufReader struct {
	r   *bufio.Reader
	at  int64
	err error
}

func (g *ggufReader) bytes(n uint64) []byte {
	if g.err == nil && n > 1<<20 {
		g.err = errors.New("not a model file")
	}
	if g.err != nil {
		return nil
	}
	b := make([]byte, n)
	_, g.err = io.ReadFull(g.r, b)
	g.at += int64(n)
	return b
}

func (g *ggufReader) num(size uint64) uint64 {
	var b [8]byte
	copy(b[:], g.bytes(size))
	return binary.LittleEndian.Uint64(b[:])
}

func (g *ggufReader) str() string { return string(g.bytes(g.num(8))) }

var ggufSizes = map[uint64]uint64{0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 4, 6: 4, 7: 1, 10: 8, 11: 8, 12: 8}

// value reads a whole number or a string, and skips over anything else.
func (g *ggufReader) value(kind uint64) (n uint64, s string) {
	switch size := ggufSizes[kind]; {
	case size > 0:
		return g.num(size), ""
	case kind == 8:
		return 0, g.str()
	case kind == 9:
		of, count := g.num(4), g.num(8)
		for i := uint64(0); i < count && g.err == nil; i++ {
			g.value(of)
		}
	default:
		g.err = errors.New("not a model file")
	}
	return
}

func readGGUF(r io.Reader) (m ggufInfo, err error) {
	g := &ggufReader{r: bufio.NewReaderSize(r, 1<<16)}
	if string(g.bytes(4)) != "GGUF" {
		return m, errors.New("not a GGUF model file")
	}
	g.num(4)
	tensors, keys := g.num(8), g.num(8)
	if tensors > 100000 || keys > 10000 {
		return m, errors.New("not a model file")
	}
	align, seen := uint64(32), map[string]uint64{}
	for i := uint64(0); i < keys && g.err == nil; i++ {
		k := g.str()
		n, s := g.value(g.num(4))
		seen[k] = n
		if k == "general.architecture" {
			m.arch = s
		} else if k == "general.alignment" && n > 0 {
			align = n
		}
	}
	for i := uint64(0); i < tensors && g.err == nil; i++ {
		g.str()
		t := ggufTensor{n: 1}
		for d := g.num(4); d > 0 && d < 5 && g.err == nil; d-- {
			t.n *= int64(g.num(8))
		}
		t.kindAt = g.at
		t.kind = uint32(g.num(4))
		t.off = int64(g.num(8))
		m.tensors = append(m.tensors, t)
	}
	if g.err != nil {
		return m, fmt.Errorf("can't read the model: %w", g.err)
	}
	m.data = (g.at + int64(align) - 1) / int64(align) * int64(align)
	if m.arch != "bs_roformer" && m.arch != "mel_band_roformer" || seen[m.arch+".dim"] == 0 {
		return m, errors.New("not a BS-RoFormer or Mel-Band RoFormer model for BSRoformer.cpp")
	}
	m.stems = int(max(1, seen[m.arch+".num_stems"]))
	for _, t := range m.tensors {
		if t.kind != ggmlF32 && t.kind != ggmlF16 && t.kind != ggmlBF16 && t.kind != ggmlI32 {
			return m, errors.New("this version is too compressed: pick the FP16 or BF16 file")
		}
		each := int64(2)
		if t.kind == ggmlF32 || t.kind == ggmlI32 {
			each = 4
		}
		m.size = max(m.size, m.data+t.off+t.n*each)
	}
	return m, nil
}

// halfOf turns a BF16 number (the top half of a 32-bit float) into the nearest F16.
func halfOf(b uint16) uint16 {
	sign, f := b&0x8000, math.Float32frombits(uint32(b&0x7fff)<<16)
	switch {
	case f != f:
		return sign | 0x7e00
	case f >= 65520:
		return sign | 0x7c00
	case f < 1.0/(1<<14): // no exponent left: steps of 2^-24
		return sign | uint16(math.RoundToEven(float64(f)*(1<<24)))
	}
	// BF16 has fewer digits than F16, so nothing is lost here
	x := uint16(b & 0x7fff)
	return sign | (x>>7-112)<<10 | (x&0x7f)<<3
}

// toF16 converts a model's BF16 weights in place. Both take two bytes, so the file keeps its layout and size. progress gets the bytes that
// are on the drive.
func toF16(path string, progress func(done int64)) error {
	f, err := os.OpenFile(path, os.O_RDWR, 0)
	if err != nil {
		return err
	}
	defer f.Close()
	m, err := readGGUF(f)
	if err != nil {
		return err
	}
	var table [1 << 16]uint16
	for i := range table {
		table[i] = halfOf(uint16(i))
	}
	buf := make([]byte, 1<<20)
	var done, waits int64
	for _, t := range m.tensors {
		if t.kind != ggmlBF16 {
			continue
		}
		for at, end := m.data+t.off, m.data+t.off+2*t.n; at < end; {
			b := buf[:min(int64(len(buf)), end-at)]
			if _, err := f.ReadAt(b, at); err != nil {
				return err
			}
			for i := 0; i < len(b); i += 2 {
				binary.LittleEndian.PutUint16(b[i:], table[binary.LittleEndian.Uint16(b[i:])])
			}
			if _, err := f.WriteAt(b, at); err != nil {
				return err
			}
			at += int64(len(b))
			done, waits = done+int64(len(b)), waits+int64(len(b))
			if waits >= 16<<20 { // or all of it is written at the end, while the bar stands still
				if err := f.Sync(); err != nil {
					return err
				}
				waits = 0
				progress(done)
			}
		}
	}
	for _, t := range m.tensors { // last, so that an interrupted conversion isn't taken for a finished one
		if t.kind == ggmlBF16 {
			if _, err := f.WriteAt([]byte{ggmlF16, 0, 0, 0}, t.kindAt); err != nil {
				return err
			}
		}
	}
	return f.Sync()
}
