package main

import (
	"math"
	"os"
	"testing"
)

func f16Value(h uint16) float64 {
	e, m := int(h>>10&31), float64(h&1023)
	if e == 0 {
		return math.Ldexp(m, -24)
	}
	return math.Ldexp(1+m/1024, e-15)
}

func TestHalfOf(t *testing.T) {
	for i := 0; i < 0x7f80; i++ { // every positive finite number
		v := float64(math.Float32frombits(uint32(i) << 16))
		got := halfOf(uint16(i))
		if v >= 65520 {
			if got != 0x7c00 {
				t.Fatal(v, got)
			}
			continue
		}
		if d := math.Abs(f16Value(got) - v); v >= math.Ldexp(1, -14) && d != 0 || d > math.Ldexp(1, -25) {
			t.Fatal(i, v, f16Value(got))
		}
		if halfOf(uint16(i)|0x8000) != got|0x8000 {
			t.Fatal("sign", i)
		}
	}
}

// With STEMMER_GGUF set to a real model, converts it in place.
func TestConvertReal(t *testing.T) {
	p := os.Getenv("STEMMER_GGUF")
	if p == "" {
		t.Skip()
	}
	if err := toF16(p, func(int64) {}); err != nil {
		t.Fatal(err)
	}
	f, _ := os.Open(p)
	defer f.Close()
	m, err := readGGUF(f)
	t.Log(m.arch, m.stems, len(m.tensors), err)
	for _, x := range m.tensors {
		if x.kind == ggmlBF16 {
			t.Fatal("left over")
		}
	}
}
