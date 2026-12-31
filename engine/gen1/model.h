// The network and the split around it, for one family of models. stems.cpp includes this once for each, in a namespace that has
// KIND (what the file calls the family), BANDS and DIM (how wide a token is).
static int HOP = 0, STEMS = 0, LAYERS = 0; // from the file
static std::string stem_name(int s) { static const char *const six[] = {"Bass", "Drums", "Other", "Vocals", "Guitar", "Piano"}; return STEMS == 6 ? six[s] : "Stem " + std::to_string(s + 1); } // for tests
constexpr int HID = DIM * 4;
struct Layer { Weight qkv, gate, out, in, ff; std::vector<float> g1, gateb, g2, inb, ffb, end; // end: Mel-Band models normalize after every layer
    bool all8() const { return qkv.eight && out.eight && in.eight && ff.eight; }
    void load(Gguf &m, const std::string &p) {
        auto act = [&](const char *n) -> const float * { auto i = ACT.find(p + n); return CAL || i == ACT.end() ? nullptr : i->second.data(); };
        g1 = m.get(p + "_attn_norm.weight", DIM); g2 = m.get(p + "_ff_norm.weight", DIM); gateb = m.get(p + "_attn_gate.bias", HEADS); inb = m.get(p + "_ff_in.bias", HID); ffb = m.get(p + "_ff_out.bias", DIM); if (m.t.count(p + "_norm.weight")) end = m.get(p + "_norm.weight", DIM);
        qkv.load(m, p + "_attn_qkv.weight", 3 * IN, DIM, e8('q'), act("q")); gate.set(m.get(p + "_attn_gate.weight", HEADS * DIM), HEADS, DIM, false); out.load(m, p + "_attn_out.weight", DIM, IN, e8('o'), act("o"));
        in.load(m, p + "_ff_in.weight", HID, DIM, e8('i'), act("i")); ff.load(m, p + "_ff_out.weight", DIM, HID, e8('f'), act("f"));
        if (CAL) { auto on = [&](Weight &w, const char *n, int k) { auto &v = ACT[p + n]; v.resize(k); w.rec = &v; }; on(qkv, "q", DIM); on(out, "o", IN); on(in, "i", DIM); on(ff, "f", HID); } }
};

// one sequence of S tokens with float attention, x changed in place; its matrices may be in either form
static void layer(const Layer &L, const Rope &R, Work &w, int S) {
    float *x = w.x.p, *n = w.n.get((size_t)BIG * DIM), *qkv = w.qkv.get((size_t)S * 3 * IN), *gt = w.gate.get(S * HEADS), *o = w.o.get((size_t)S * IN), *y = w.y.get((size_t)BIG * DIM); Part P(w.part);
    for (int a = 0; a < S; a += ROWS) { const int c = std::min(ROWS, S - a); float *qb = qkv + (size_t)a * 3 * IN, *gb = gt + (size_t)a * HEADS;
        for (int i = 0; i < c; i++) norm(x + (size_t)(a + i) * DIM, L.g1.data(), n + i * DIM, DIM);
        P.to(P_NORM); L.qkv.mul(c, n, DIM, qb, 3 * IN, w.tmp); P.to(P_QKV); L.gate.mul(c, n, DIM, gb, HEADS, w.tmp);
        for (int i = 0; i < c; i++) { for (int h = 0; h < 2 * HEADS; h++) turn(qb + (size_t)i * 3 * IN + h * DH, &R.c[(a + i) * DH / 2], &R.s[(a + i) * DH / 2]);
            for (int h = 0; h < HEADS; h += 4) st(gb + i * HEADS + h, vsigmoid(ld(gb + i * HEADS + h) + ld(&L.gateb[h]))); } }
    P.to(P_NORM); constexpr int QB = 32; float *sc = w.s.get((size_t)QB * S);
    for (int h = 0; h < HEADS; h++) { const float *q = qkv + h * DH; w.K.rows(q + IN, 3 * IN, S, DH, 12, 384); w.V.cols8(q + 2 * IN, 3 * IN, DH, S, 384);
        for (int t = 0; t < S; t += QB) { const int c = std::min(QB, S - t);
            gemm(w.K, c, q + (size_t)t * 3 * IN, 3 * IN, sc, S, w.tmp); for (int i = 0; i < c; i++) softmax(sc + (size_t)i * S, S, 1.f / 8);
            gemm(w.V, c, sc, S, o + (size_t)t * IN + h * DH, IN, w.tmp); } }
    P.to(P_ATT);
    for (int a = 0; a < S; a += FEW) { const int c = std::min(FEW, S - a); float *ob = o + (size_t)a * IN, *xb = x + (size_t)a * DIM;
        for (int i = 0; i < c; i++) for (int h = 0; h < HEADS; h++) { float *r = ob + (size_t)i * IN + h * DH; const float v = gt[(a + i) * HEADS + h]; for (int k = 0; k < DH; k += 4) st(r + k, ld(r + k) * v); }
        P.to(P_NORM); L.out.mul(c, ob, IN, y, DIM, w.tmp); P.to(P_OUT); for (int i = 0; i < c * DIM; i += 4) st(xb + i, ld(xb + i) + ld(y + i)); }
    float *hd = w.h.get((size_t)BIG * HID); f4 top[4] = {};
    for (int a = 0; a < S; a += FEW) { const int c = std::min(FEW, S - a);
        for (int i = 0; i < c; i++) norm(x + (size_t)(a + i) * DIM, L.g2.data(), n + i * DIM, DIM);
        P.to(P_NORM); L.in.mul(c, n, DIM, hd, HID, w.tmp); P.to(P_IN); for (int i = 0; i < c; i++) { float *r = hd + (size_t)i * HID; gelu(r, L.inb.data(), r, HID, top); }
        P.to(P_GELU); L.ff.mul(c, hd, HID, y, DIM, w.tmp); P.to(P_FF); for (int i = 0; i < c; i++) { float *r = x + (size_t)(a + i) * DIM; for (int k = 0; k < DIM; k += 4) st(r + k, ld(r + k) + ld(y + i * DIM + k) + ld(&L.ffb[k])); if (!L.end.empty()) norm(r, L.end.data(), r, DIM); } }
    P.to(P_NORM);
}

// The same in whole numbers. A sequence goes through three steps, each cut into pieces that don't depend on each other: norm and gates (a few rows
// a piece), attention (a head a piece) and the rest (a few rows a piece). A piece works on little enough memory to stay in the cache; the results
// don't depend on who does which.
struct Job {
    const Layer *L = nullptr; const Rope *R = nullptr; float *x = nullptr; size_t step = 0; int S = 0; Buf qx, sx, gate, o;
    std::atomic<uint64_t> word{0}; std::atomic<int> done{0}; // word: which step this is, counted up; its kind (2 bits), its pieces (12) and the next one to do (12)
    int pieces(int kind) const { return kind == 1 ? HEADS : kind ? (S + FEW - 1) / FEW : (S + ROWS - 1) / ROWS; }
    void start(const Layer &l, const Rope &r, float *at, size_t apart, int s) { L = &l; R = &r; x = at; step = apart; S = s; int8_t *q = (int8_t *)qx.get((size_t)(S + 2) * DIM / 4); float *c = sx.get(S + 1); gate.get(S * HEADS); o.get((size_t)S * IN); memset(q + (size_t)S * DIM, 0, DIM); c[S] = 0; }
    void open(int kind) { done.store(0); word.store(((word.load() >> 32) + 1) << 32 | (uint64_t)kind << 24 | (uint64_t)pieces(kind) << 12, std::memory_order_release); }
    bool take(int &kind, int &i) { uint64_t v = word.load(std::memory_order_acquire); do { i = v & 4095; kind = v >> 24 & 3; if (i >= (int)(v >> 12 & 4095)) return false; } while (!word.compare_exchange_weak(v, v + 1, std::memory_order_acquire)); return true; }
    void piece(int kind, int i, Work &w) { if (kind == 0) first(i, w); else if (kind == 1) head(i, w); else rest(i, w); done.fetch_add(1, std::memory_order_release); }
    void first(int i, Work &w) { Part P(w.part); const int a = i * ROWS, to = std::min(S, a + ROWS); float *n = w.n.get((size_t)4 * DIM); const float *pre = L->qkv.q.pre.empty() ? nullptr : L->qkv.q.pre.data();
        for (int t = a; t < to; t += 4) { const int c = std::min(4, to - t); float *g = gate.p + (size_t)t * HEADS;
            for (int j = 0; j < c; j++) { float *y = n + j * DIM; int8_t *q = (int8_t *)qx.p + (size_t)(t + j) * DIM; const float m = norm(x + (t + j) * step, L->g1.data(), y, DIM); sx.p[t + j] = pre ? quant(y, pre, DIM, q) : to8(y, DIM, q, m); }
            L->gate.mul(c, n, DIM, g, HEADS, w.tmp); for (int j = 0; j < c * HEADS; j += 4) st(g + j, vsigmoid(ld(g + j) + ld(&L->gateb[j % HEADS]))); }
        P.to(P_NORM); }
    void head(int h, Work &w) { Part P(w.part); Att8 &A = w.a8; A.open(S); const Mat8 &M = L->qkv.q; alignas(64) float T[ROWS][DH];
        for (int e = 0; e < 3; e++) for (int a = 0; a < S; a += ROWS) { const int c = std::min(ROWS, S - a), from = (e * HEADS + h) * DH; float *to = e < 2 ? T[0] : A.v.p + (size_t)a * DH;
            US->mul(M, from, from + DH, c, (const int8_t *)qx.p + (size_t)a * DIM, sx.p + a, to, DH); P.to(P_QKV);
            if (e == 2) A.largest(a, c); else for (int i = 0; i < c; i++) { const int t = a + i; float *r = T[i]; turn(r, &R->c[t * DH / 2], &R->s[t * DH / 2]);
                f4 m[4]; for (auto &v : m) v = all(1e-9f); for (int k = 0; k < DH; k += 16) for (int l = 0; l < 4; l++) m[l] = vmax(m[l], vabs(ld(r + k + l * 4)));
                if (e) A.kv[t] = to8(r, DH, A.K(t), top4(m), 64); else A.qs[t] = to8(r, DH, A.Q(t), top4(m)); } // keys: +-64, so that four products fit 16 bits
            P.to(P_NORM); }
        US->att(A, o.p + h * DH, IN, gate.p + h, HEADS); P.to(P_ATT); }
    void rest(int i, Work &w) { Part P(w.part); const int a = i * FEW, c = std::min(FEW, S - a); int8_t *q = (int8_t *)w.tmp.get((size_t)(FEW + 1) * HID / 4 + 16); float sc[FEW + 1], *y = w.y.get((size_t)FEW * DIM), *hd = w.h.get((size_t)FEW * HID), *T = w.tile.get(FEW * 64);
        auto pre = [](const Weight &m) { return m.q.pre.empty() ? nullptr : m.q.pre.data(); }; auto last = [&](int k) { if (c & 1) { memset(q + (size_t)c * k, 0, k); sc[c] = 0; } };
        for (int j = 0; j < c; j++) sc[j] = quant(o.p + (size_t)(a + j) * IN, pre(L->out), IN, q + (size_t)j * IN);
        last(IN); P.to(P_NORM); US->mul(L->out.q, 0, DIM, c, q, sc, y, DIM); P.to(P_OUT);
        for (int j = 0; j < c; j++) { float *r = x + (a + j) * step, n[DIM]; for (int k = 0; k < DIM; k += 4) st(r + k, ld(r + k) + ld(y + j * DIM + k)); const float m = norm(r, L->g2.data(), n, DIM); int8_t *b = q + (size_t)j * DIM; sc[j] = pre(L->in) ? quant(n, pre(L->in), DIM, b) : to8(n, DIM, b, m); }
        last(DIM); P.to(P_NORM); f4 top[FEW][4]; for (auto &t : top) for (auto &v : t) v = all(1e-9f);
        for (int k = 0; k < HID; k += 64) { US->mul(L->in.q, k, k + 64, c, q, sc, T, 64); P.to(P_IN); for (int j = 0; j < c; j++) gelu(T + j * 64, &L->inb[k], hd + (size_t)j * HID + k, 64, top[j]); P.to(P_GELU); }
        for (int j = 0; j < c; j++) { const float *r = hd + (size_t)j * HID; int8_t *b = q + (size_t)j * HID; sc[j] = pre(L->ff) ? quant(r, pre(L->ff), HID, b) : to8(r, HID, b, top4(top[j])); }
        last(HID); P.to(P_GELU); US->mul(L->ff.q, 0, DIM, c, q, sc, y, DIM); P.to(P_FF);
        for (int j = 0; j < c; j++) { float *r = x + (a + j) * step; for (int k = 0; k < DIM; k += 4) st(r + k, ld(r + k) + ld(y + j * DIM + k) + ld(&L->ffb[k])); if (!L->end.empty()) norm(r, L->end.data(), r, DIM); } P.to(P_NORM); }
};
// count sequences of S tokens, apart from each other and with their tokens step apart. Each thread takes one after another; who finds none left helps with the others'.
static void run8(const Layer &L, const Rope &R, std::vector<Work> &w, float *x, size_t apart, size_t step, int count, int S) {
    static std::vector<std::unique_ptr<Job>> jobs; while ((int)jobs.size() < NT) jobs.emplace_back(new Job); std::atomic<int> a{0}, left{count};
    threads([&](int id) { Job &J = *jobs[id]; int kind, i;
        for (int b; (b = a++) < count;) { J.start(L, R, x + b * apart, step, S); for (int s = 0; s < 3; s++) { J.open(s); while (J.take(kind, i)) J.piece(kind, i, w[id]); while (J.done.load(std::memory_order_acquire) < J.pieces(s)) std::this_thread::yield(); } left--; }
        while (left > 0) { bool any = false; for (int o = 1; o < NT; o++) { Job &O = *jobs[(id + o) % NT]; if (O.take(kind, i)) O.piece(kind, i, w[id]), any = true; } if (!any) std::this_thread::yield(); } });
}

struct Model {
    Gguf &file; int band[BANDS], start[BANDS]; float share[BINS]; bool whole = true, deep = false; /* share: one over the number of bands a bin is in */ std::vector<Layer> time, freq; std::vector<float> fin; struct Split { std::vector<float> g, b; Mat w; int n; } split[BANDS];
    explicit Model(Gguf &f) : file(f) {
        auto need = [&](const char *k, uint64_t v) { if (file.kv[std::string(KIND) + k] != v) die(std::string("this program can't run a model with another ") + k); };
        need("dim", DIM); need("num_bands", BANDS); need("dim_head", DH); need("heads", HEADS); need("stft_n_fft", FFT); need("mlp_expansion_factor", 4); need("skip_connection", 0);
        need("time_transformer_depth", 1); need("freq_transformer_depth", 1); need("linear_transformer_depth", 0); need("stft_normalized", 0); need("stereo", 1);
        const std::vector<int> run = file.ints("buffer_num_freqs_per_band", BANDS), bin = file.ints("buffer_freq_indices", 0); size_t at = 0; int cover[BINS] = {};
        for (int b = 0; b < BANDS; b++) { const std::string p = "band_split." + std::to_string(b); Split &s = split[b]; s.n = (int)file.t[p + ".norm.weight"].d.at(0); band[b] = s.n; if (s.n != run[b] * 4 || at + 2 * run[b] > bin.size()) die("the model's bands don't add up");
            start[b] = bin[at] * 2; for (int i = 0; i < 2 * run[b]; i++) { if (bin[at + i] != bin[at] + i || bin[at + i] >= 2 * BINS) die("the model's bands aren't in one piece"); cover[bin[at + i] / 2] += i & 1; } at += 2 * run[b];
            s.g = file.get(p + ".norm.weight", s.n); s.b = file.get(p + ".linear.bias", DIM); s.w.rows(file.get(p + ".linear.weight", (size_t)DIM * s.n).data(), s.n, DIM, s.n); }
        for (int i = 0; i < BINS; i++) { if (!cover[i]) die("the model's bands leave a gap"); share[i] = 1.f / cover[i]; whole &= cover[i] == 1; }
        deep = file.t.count("mask_est.0.freq.0.mlp.4.weight");
        if (file.bytes("blk.0.time_attn_qkv.weight")) USE8 = true;
        time = std::vector<Layer>(LAYERS); freq = std::vector<Layer>(LAYERS);
        for (int i = 0; i < LAYERS; i++) { time[i].load(file, "blk." + std::to_string(i) + ".time"); freq[i].load(file, "blk." + std::to_string(i) + ".freq"); }
        if (file.t.count("final_norm.weight")) fin = file.get("final_norm.weight", DIM);
    }
    void block(int l, float *x, int T, std::vector<Work> &w, const Rope &Rt, const Rope &Rf) {
        if (time[l].all8() && freq[l].all8()) { run8(time[l], Rt, w, x, DIM, BANDS * DIM, BANDS, T); run8(freq[l], Rf, w, x, BANDS * DIM, DIM, T, BANDS); return; }
        std::atomic<int> a{0}; threads([&](int id) { for (int b; (b = a++) < BANDS;) { float *q = w[id].x.get((size_t)T * DIM); for (int t = 0; t < T; t++) memcpy(q + t * DIM, x + (size_t)(t * BANDS + b) * DIM, DIM * 4);
                layer(time[l], Rt, w[id], T); for (int t = 0; t < T; t++) memcpy(x + (size_t)(t * BANDS + b) * DIM, q + t * DIM, DIM * 4); } });
        a = 0; threads([&](int id) { for (int t; (t = a++) < T;) { const size_t n = (size_t)BANDS * DIM; float *q = w[id].x.get(n); memcpy(q, x + t * n, n * 4); layer(freq[l], Rf, w[id], BANDS); memcpy(x + t * n, q, n * 4); } });
    }
    // in[T][FEAT] -> x[T][BANDS][DIM]
    void body(const float *in, int T, float *x, std::vector<Work> &w) {
        const Rope Rt(T), Rf(BANDS); std::atomic<int> a{0};
        threads([&](int id) { Buf q; for (int b; (b = a++) < BANDS;) { const Split &s = split[b]; float *n = q.get((size_t)T * s.n), *y = w[id].y.get((size_t)T * DIM); for (int t = 0; t < T; t++) norm(in + (size_t)t * FEAT + start[b], s.g.data(), n + (size_t)t * s.n, s.n);
            gemm(s.w, T, n, s.n, y, DIM, w[id].tmp); for (int t = 0; t < T; t++) for (int k = 0; k < DIM; k += 4) st(x + (size_t)(t * BANDS + b) * DIM + k, ld(y + t * DIM + k) + ld(&s.b[k])); } });
        for (int l = 0; l < LAYERS; l++) block(l, x, T, w, Rt, Rf);
        a = 0; if (!fin.empty()) threads([&](int) { for (int t; (t = a++) < T;) for (int b = 0; b < BANDS; b++) { float *r = x + (size_t)(t * BANDS + b) * DIM; norm(r, fin.data(), r, DIM); } });
    }
    // one stem's mask, x[T][BANDS][DIM] -> out[T][FEAT]; its weights are read, used and dropped
    void head(int stem, const float *x, int T, float *out, std::vector<Work> &w) {
        std::atomic<int> a{0}; std::mutex add[16]; if (!whole) memset(out, 0, (size_t)T * FEAT * 4);
        threads([&](int id) { Work &k = w[id]; for (int b; (b = BANDS - 1 - a++) >= 0;) { const int n = band[b]; float *q = k.x.get((size_t)T * DIM), *hd = k.o.get((size_t)T * HID), *y = k.qkv.get((size_t)T * 2 * n);
            const std::string p = "mask_est." + std::to_string(stem) + ".freq." + std::to_string(b) + ".mlp."; const std::string last = p + (deep ? "4." : "2."); Weight A, C, B; A.load(file, p + "0.weight", HID, DIM, e8('a')); if (deep) C.load(file, p + "2.weight", HID, HID, e8('a')); B.load(file, last + "weight", 2 * n, HID, e8('b')); const std::vector<float> ab = file.get(p + "0.bias", HID), cb = deep ? file.get(p + "2.bias", HID) : ab, bb = file.get(last + "bias", 2 * n);
            for (int t = 0; t < T; t++) memcpy(q + t * DIM, x + (size_t)(t * BANDS + b) * DIM, DIM * 4);
            A.mul(T, q, DIM, hd, HID, k.tmp); for (int t = 0; t < T; t++) { tanhs(hd + (size_t)t * HID, ab.data(), HID); }
            if (deep) { float *h2 = k.h.get((size_t)T * HID); C.mul(T, hd, HID, h2, HID, k.tmp); for (int t = 0; t < T; t++) tanhs(h2 + (size_t)t * HID, cb.data(), HID); hd = h2; }
            B.mul(T, hd, HID, y, 2 * n, k.tmp); for (int t = 0; t < T; t++) { const float *r = y + (size_t)t * 2 * n; float *o = out + (size_t)t * FEAT + start[b]; if (whole) { for (int i = 0; i < n; i += 4) st(o + i, (ld(r + i) + ld(&bb[i])) * vsigmoid(ld(r + n + i) + ld(&bb[n + i]))); continue; }
                const float *c = share + start[b] / 4; std::lock_guard<std::mutex> l(add[t % 16]); for (int i = 0; i < n; i += 4) st(o + i, ld(o + i) + (ld(r + i) + ld(&bb[i])) * vsigmoid(ld(r + n + i) + ld(&bb[n + i])) * c[i / 4]); } } });
    }
};

// both channels in one transform; out[T][FEAT]: bin by bin, left re im, right re im
static void stft(const float *a, int n, int T, float *out) { // a: interleaved stereo
    std::atomic<int> k{0}; threads([&](int) { std::vector<cf> d(FFT); for (int t; (t = k++) < T;) {
        for (int i = 0; i < FFT; i++) { int s = t * HOP + i - FFT / 2; if (s < 0) s = -s; if (s >= n) s = 2 * n - 2 - s; s = std::min(std::max(s, 0), n - 1); d[i] = cf(a[2 * s] * fft.win[i], a[2 * s + 1] * fft.win[i]); }
        fft.run(d.data(), false); float *o = out + (size_t)t * FEAT; for (int b = 0; b < BINS; b++) { const cf p = d[b], q = std::conj(d[(FFT - b) % FFT]), l = (p + q) * .5f, r = (p - q) * cf(0, -.5f); o[4 * b] = l.real(); o[4 * b + 1] = l.imag(); o[4 * b + 2] = r.real(); o[4 * b + 3] = r.imag(); } } });
}
static void istft(const float *spec, const float *mask, int T, int n, float *out) { // spec times mask -> interleaved stereo
    std::vector<float> fr((size_t)T * FFT * 2); std::atomic<int> k{0};
    threads([&](int) { std::vector<cf> d(FFT); for (int t; (t = k++) < T;) { const float *s = spec + (size_t)t * FEAT, *m = mask + (size_t)t * FEAT;
        for (int b = 0; b < BINS; b++) { cf l = cf(s[4 * b], s[4 * b + 1]) * cf(m[4 * b], m[4 * b + 1]), r = cf(s[4 * b + 2], s[4 * b + 3]) * cf(m[4 * b + 2], m[4 * b + 3]); if (b == 0) l = r = 0; if (b == BINS - 1) l = l.real(), r = r.real(); // no DC, as the model wants
            d[b] = l + cf(0, 1) * r; if (b && b < BINS - 1) d[FFT - b] = std::conj(l) + cf(0, 1) * std::conj(r); }
        fft.run(d.data(), true); float *o = &fr[(size_t)t * FFT * 2]; for (int i = 0; i < FFT; i++) { const float w = fft.win[i] / FFT; o[2 * i] = d[i].real() * w; o[2 * i + 1] = d[i].imag() * w; } } });
    std::vector<float> ws(n, 0.f); memset(out, 0, (size_t)n * 8);
    for (int t = 0; t < T; t++) for (int i = 0; i < FFT; i++) { const int s = t * HOP + i - FFT / 2; if (s < 0 || s >= n) continue; const float *o = &fr[(size_t)t * FFT * 2]; out[2 * s] += o[2 * i]; out[2 * s + 1] += o[2 * i + 1]; ws[s] += fft.win[i] * fft.win[i]; }
    for (int s = 0; s < n; s++) if (ws[s] > 1e-8f) { out[2 * s] /= ws[s]; out[2 * s + 1] /= ws[s]; }
}

// splits the sample, a part at a time
static void split(Gguf &file, const Options &o) {
    const bool dump = o.dump, plain = o.plain; const std::string &only = o.only, &calf = o.calf, &to = o.to;
    auto number = [&](const char *k, int from, int to) { const uint64_t v = file.kv[std::string(KIND) + k]; if (v < (uint64_t)from || v > (uint64_t)to) die(std::string("this program can't run a model with this ") + k); return (int)v; };
    HOP = number("stft_hop_length", 256, 1024); STEMS = number("num_stems", 1, 8); LAYERS = number("depth", 1, 64);
    static const char kinds[] = "qoif"; static const int sizes[] = {DIM, IN, DIM, HID};
    if (FILE *f = calf.empty() ? nullptr : fopen(calf.c_str(), "rb")) { for (int l = 0; l < 2 * LAYERS; l++) for (int k = 0; k < 4; k++) { auto &a = ACT["blk." + std::to_string(l / 2) + (l & 1 ? ".freq" : ".time") + kinds[k]]; a.resize(sizes[k]); if (fread(a.data(), 4, sizes[k], f) != (size_t)sizes[k]) die("the scale file is too short"); } fclose(f); } else if (!calf.empty() && !CAL) die("can't open " + calf);
    double t0 = now(); WavIn in(o.in.c_str()); if (in.n < 1) die("the sample is empty");
    // a sample shorter than one transform is split with silence after it, which isn't written
    const int real = in.n, n = std::max(real, FFT);
    STAT = !plain; pick(!plain); Model m(file);
    if (!plain) printf("model ready in %.1f s, %s weights, %d threads; %.1f s of audio\n", now() - t0, USE8 ? "8-bit" : "float", NT, real / 44100.), fflush(stdout);
    std::vector<int> want; for (int s = 0; s < STEMS; s++) if (only.empty() || ("," + only + ",").find("," + (plain ? std::to_string(s) : stem_name(s)) + ",") != std::string::npos) want.push_back(s);
    if (want.empty()) die("no such stem");
    std::vector<WavOut> out;
    if (!dump && !CAL) for (int s : want) out.emplace_back(plain ? to.substr(0, to.size() - (to.size() > 4 && to.compare(to.size() - 4, 4, ".wav") == 0 ? 4 : 0)) + (STEMS > 1 ? "_stem_" + std::to_string(s) : "") + ".wav" : to + "/" + stem_name(s) + ".wav", real);
    std::vector<Work> w(NT); const std::vector<int> at = places(n); std::vector<std::vector<float>> tail(want.size(), std::vector<float>(FADE * 2)); t0 = now();
    for (size_t k = 0; k < at.size(); k++) {
        const int s0 = at[k], len = std::min(CHUNK, n - s0), T = 1 + len / HOP; const bool last = k + 1 == at.size();
        // this part is written from where the last one's crossfade starts to where its own starts
        const int from = k ? at[k - 1] + CHUNK - FADE - s0 : 0, till = last ? len : CHUNK - FADE;
        Buf spec((size_t)T * FEAT), x((size_t)T * BANDS * DIM), mask((size_t)T * FEAT); std::vector<float> a((size_t)len * 2, 0.f);
        in.get(s0, std::min(len, real - s0), a.data()); stft(a.data(), len, T, spec.p); m.body(spec.p, T, x.p, w); if (CAL) continue;
        for (size_t i = 0; i < want.size(); i++) { m.head(want[i], x.p, T, mask.p, w);
            if (dump) { FILE *f = fopen((to + "/mask" + std::to_string(want[i]) + ".f32").c_str(), "wb"); if (!f) die("can't write the masks"); fwrite(mask.p, 4, (size_t)T * FEAT, f); fclose(f); continue; }
            istft(spec.p, mask.p, T, len, a.data()); std::vector<float> &e = tail[i];
            if (k) for (int j = 0; j < FADE; j++) { const float g = (j + .5f) / FADE; for (int s = 0; s < 2; s++) { float &y = a[2 * (size_t)(from + j) + s]; y = e[2 * j + s] * (1 - g) + y * g; } }
            out[i].put(&a[2 * (size_t)from], (size_t)(std::min(till, real - s0) - from));
            if (!last) memcpy(e.data(), &a[2 * (size_t)till], FADE * 8); }
        if (dump) return;
        if (plain) { if (last) for (WavOut &f : out) f.close(); printf("%3d %%\r", (int)(100 * (k + 1) / at.size())); }
        else { printf("chunk %zu of %zu, %.1f s\n", k + 1, at.size(), now() - t0); state(); }
        fflush(stdout); }
    if (plain) return;
    double all_ = 0; for (auto &q : w) for (int i = 0; i < P_N; i++) spent[i] += q.part[i], all_ += q.part[i]; for (int i = 0; i < P_N; i++) printf("  %-22s %5.1f s %4.1f %%\n", part_name[i], spent[i], 100 * spent[i] / all_);
    if (CAL) { FILE *f = fopen(calf.c_str(), "wb"); if (!f) die("can't write " + calf); for (int l = 0; l < 2 * LAYERS; l++) for (int k = 0; k < 4; k++) fwrite(ACT["blk." + std::to_string(l / 2) + (l & 1 ? ".freq" : ".time") + kinds[k]].data(), 4, sizes[k], f); fclose(f); printf("scales written\n"); return; }
    for (WavOut &f : out) f.close();
    printf("done in %.1f s\n", now() - t0);
}
