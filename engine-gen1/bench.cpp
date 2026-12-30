// check: the 8-bit kernels, whole-number attention and curves against plain code.  time: what instructions and parts cost, in cycles, on one core.
#define main stems_main
#include "stems.cpp"
#undef main
static uint32_t rs = 1; static uint32_t rnd() { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; } static float rf() { return (int32_t)rnd() * (1.f / 2147483648.f); }
static bool ok = true; static void say(const char *n, double e, double lim) { const bool g = e <= lim; ok &= g; printf("%-34s %.2e  %s\n", n, e, g ? "ok" : "WRONG"); }
static uint32_t hash(const void *p, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 16777619u; return h; }
static void put(Att8 &w, int i, const float *q, const float *k, const float *v) { w.qs[i] = quant(q, nullptr, 64, w.Q(i)); f4 m[4] = {}; for (int l = 0; l < 64; l++) m[l / 4 % 4][l % 4] = std::max(m[l / 4 % 4][l % 4], fabsf(k[l])); w.kv[i] = to8(k, 64, w.K(i), top4(m), 64); memcpy(w.v.p + i * 64, v, 256); w.largest(i, 1); }
static void check() {
    auto kernel = [&](const char *name, auto f) { double bad = 0;
        for (int t = 0; t < 400; t++) { const int k = 32 * (1 + rnd() % 64), wide = t & 1; std::vector<int8_t> w(4 * k), x(2 * k); Buf p(k), y(k / 2); float o[2][4]; const float ws[4] = {1, .5f, 2, 4}, sc[2] = {.25f, 8}; int8_t *a = (int8_t *)p.p;
            for (int i = 0; i < 4 * k; i++) w[i] = wide ? (rnd() & 1 ? 64 : -64) : (int)(rnd() % 129) - 64; for (int i = 0; i < 2 * k; i++) x[i] = wide ? (rnd() & 1 ? 127 : -127) : (int)(rnd() % 255) - 127;
            if (t % 4 == 3) for (int i = 0; i < 4 * k; i++) w[i] = 64 * (x[i % k] > 0 ? 1 : -1);  // the largest sums there are
            for (int r = 0; r < 4; r++) for (int i = 0; i < k; i++) a[slot(r, i)] = w[r * k + i];
            memcpy(y.p, x.data(), 2 * k); f(k, a, (int8_t *)y.p, (int8_t *)y.p + k, ws, sc, o[0], o[1]); for (int r = 0; r < 4; r++) for (int j = 0; j < 2; j++) { int32_t s = 0; for (int i = 0; i < k; i++) s += w[r * k + i] * x[j * k + i]; bad = std::max(bad, fabs((double)s * ws[r] * sc[j] - o[j][r])); } }
        say(name, bad, 0); }; kernel("kernel rows", kern<0>); kernel("kernel woven", kern<1>);
    { double bad = 0; for (int t = 0; t < 300; t++) { alignas(16) int8_t k[8][64], q[2][64], a[640] = {}, d[2][272] = {}; int32_t o[2][8]; const int wide = t & 1; for (auto &v : q) for (auto &e : v) e = wide ? (rnd() & 1 ? 127 : -127) : (int)(rnd() % 255) - 127; for (auto &v : k) for (int e = 0; e < 64; e++) v[e] = wide ? (t & 2 ? (q[0][e] > 0 ? 64 : -64) : (rnd() & 1 ? 64 : -64)) : (int)(rnd() % 129) - 64;
        turn_keys(k[0], a); repeat_pairs(q[0], d[0]); repeat_pairs(q[1], d[1]); score8(a, d[0], d[1], o[0], o[1]); for (int i = 0; i < 2; i++) for (int j = 0; j < 8; j++) { int32_t z = 0; for (int e = 0; e < 64; e++) z += k[j][e] * q[i][e]; bad = std::max(bad, fabs((double)z - o[i][j])); } } say("scores", bad, 0); }
    for (auto &kn : kerns) { US = &kn; double bad = 0; for (int t = 0; t < 40; t++) { const int M = 4 * (1 + rnd() % 14), K = 32 * (1 + rnd() % 64), N = 1 + rnd() % 70, ds = M + rnd() % 9; std::vector<float> w(M * K), x(N * K), y(N * ds, 7.f); for (float &v : w) v = rf(); for (float &v : x) v = rf(); Mat8 A; std::vector<int8_t> n; A.reduce(w.data(), M, K, nullptr, n); A.pack(n.data(), M, K); Buf tmp; kn.gemm(A, N, x.data(), K, y.data(), ds, tmp);
        std::vector<int8_t> q(K + 16); for (int i = 0; i < N; i++) { const float sc = quant(&x[i * K], nullptr, K, q.data()); for (int j = 0; j < ds; j++) { double r = 7; if (j < M) { int32_t z = 0; for (int k = 0; k < K; k++) z += n[j * K + k] * q[k]; r = (double)z * sc * A.scale[j]; } bad = std::max(bad, fabs(r - y[i * ds + j])); } } } char n[64]; snprintf(n, sizeof n, "matrix %s", kn.name); say(n, bad, 1e-3); }
    for (auto &kn : kerns) { US = &kn; for (int S : {60, 62, 131, 345, 401, 801}) { rs = 7; std::vector<float> q(S * 192), o(S * 64); for (float &v : q) v = rf() * 3; for (int i = 0; i < S; i++) for (int j = 0; j < 64; j++) q[i * 192 + 64 + j] = .6f * q[i * 192 + 64 + j] + .5f * q[i * 192 + j];
        Att8 w; w.open(S); const std::vector<float> one(S, 1.f); for (int i = 0; i < S; i++) put(w, i, &q[i * 192], &q[i * 192 + 64], &q[i * 192 + 128]); kn.att(w, o.data(), 64, one.data(), 1); double e = 0, z = 0; for (int i = 0; i < S; i++) { std::vector<double> a(S); double m = -1e9, s = 0; for (int t = 0; t < S; t++) { for (int j = 0; j < 64; j++) a[t] += q[i * 192 + j] * q[t * 192 + 64 + j]; a[t] /= 8; m = std::max(m, a[t]); } for (double &v : a) s += v = exp(v - m);
            for (int j = 0; j < 64; j++) { double r = 0; for (int t = 0; t < S; t++) r += a[t] * q[t * 192 + 128 + j]; r /= s; e += (r - o[i * 64 + j]) * (r - o[i * 64 + j]); z += r * r; } }
        char n[64]; snprintf(n, sizeof n, "attention, %d, %s", S, kn.name); say(n, sqrt(e / z), .05); } }
    { std::vector<int32_t> o(352), k(352); Buf q(88); uint32_t h = 0; for (int t = 0; t < 200; t++) { for (int i = 0; i < 352; i++) o[i] = (int)(rnd() % 1040385) - 520192, k[i] = (int)(rnd() >> 1); h = h * 31 + softmax8(o.data(), k.data(), (int)(rnd() >> (1 + rnd() % 12)), 352, (int8_t *)q.p); h ^= hash(q.p, 352); } printf("softmax fingerprint %08x\n", h); }
    { alignas(16) float y[16], b[16] = {}; double e = 0, f = 0; for (float x = -12; x < 12; x += .01f) { for (int i = 0; i < 16; i++) y[i] = x + i * .000625f; float z[16]; memcpy(z, y, 64); { f4 m[4] = {}; gelu(y, b, y, 16, m); } for (int i = 0; i < 16; i++) e = std::max(e, (double)fabs(y[i] - z[i] * .5 * (1 + erf(z[i] / sqrt(2.))))); memcpy(y, z, 64); tanhs(y, b, 16); for (int i = 0; i < 16; i++) f = std::max(f, (double)fabs(y[i] - tanh(z[i]))); } say("gelu", e, 7e-4); say("tanh", f, 2e-4); }
    puts(ok ? "CHECK PASSED" : "CHECK FAILED"); }
#if defined(__arm__)
constexpr double HZ = 1.608e9; template <class F> static double best(F f) { double t = 1e9; for (int i = 0; i < 5; i++) { const double b = cpu(); f(); t = std::min(t, cpu() - b); } return t; }
#define CLOB "cc", "memory", "q0", "q1", "q2", "q3", "q4", "q5", "q6", "q7", "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15"
#define COST(name, per, body) { int8_t *p = (int8_t *)mem.p; const double t = best([&] { int n = 200000; asm volatile("1:\n" body body body body "subs %[n], #1\n bne 1b\n" : [n] "+r"(n) : [p] "r"(p) : CLOB); }); printf("  %-44s %.2f cycles\n", name, t * HZ / (200000. * 4 * per)); }
static void timing() {
    cpu_set_t c; CPU_ZERO(&c); CPU_SET(2, &c); sched_setaffinity(0, sizeof c, &c); Buf mem(65536);
    puts("one instruction of 8 independent, or each of a chain:");
    COST("vmull.s8", 8, "vmull.s8 q8,d0,d1\n vmull.s8 q9,d0,d1\n vmull.s8 q10,d0,d1\n vmull.s8 q11,d0,d1\n vmull.s8 q12,d0,d1\n vmull.s8 q13,d0,d1\n vmull.s8 q14,d0,d1\n vmull.s8 q15,d0,d1\n")
    COST("vmlal.s8", 8, "vmlal.s8 q8,d0,d1\n vmlal.s8 q9,d0,d1\n vmlal.s8 q10,d0,d1\n vmlal.s8 q11,d0,d1\n vmlal.s8 q12,d0,d1\n vmlal.s8 q13,d0,d1\n vmlal.s8 q14,d0,d1\n vmlal.s8 q15,d0,d1\n")
    COST("vmlal.s8 chain through the sum", 2, "vmlal.s8 q8,d0,d1\n vmlal.s8 q8,d0,d1\n")
    COST("vmull.s8 then vmlal.s8 on it, the pair", 1, "vmull.s8 q8,d16,d1\n vmlal.s8 q8,d0,d1\n")
    COST("vpadal.s16", 8, "vpadal.s16 q8,q0\n vpadal.s16 q9,q0\n vpadal.s16 q10,q0\n vpadal.s16 q11,q0\n vpadal.s16 q12,q0\n vpadal.s16 q13,q0\n vpadal.s16 q14,q0\n vpadal.s16 q15,q0\n")
    COST("vpadal.s16 chain through the sum", 2, "vpadal.s16 q8,q0\n vpadal.s16 q8,q0\n")
    COST("vldr", 8, "vldr d16,[%[p]]\n vldr d17,[%[p],#8]\n vldr d18,[%[p],#16]\n vldr d19,[%[p],#24]\n vldr d20,[%[p],#32]\n vldr d21,[%[p],#40]\n vldr d22,[%[p],#48]\n vldr d23,[%[p],#56]\n")
    COST("vld1.8 of 4 d registers", 2, "vld1.8 {d16-d19},[%[p]:128]\n vld1.8 {d20-d23},[%[p]:128]\n")
    COST("vmlal.s8 with a vldr beside it, the pair", 4, "vmlal.s8 q8,d0,d1\n vldr d4,[%[p]]\n vmlal.s8 q9,d0,d1\n vldr d5,[%[p],#8]\n vmlal.s8 q10,d0,d1\n vldr d6,[%[p],#16]\n vmlal.s8 q11,d0,d1\n vldr d7,[%[p],#24]\n")
    COST("vmlal.s8 with a vpadal beside it, the pair", 4, "vmlal.s8 q8,d0,d1\n vpadal.s16 q12,q0\n vmlal.s8 q9,d0,d1\n vpadal.s16 q13,q0\n vmlal.s8 q10,d0,d1\n vpadal.s16 q14,q0\n vmlal.s8 q11,d0,d1\n vpadal.s16 q15,q0\n")
    COST("vmlal.s16", 8, "vmlal.s16 q8,d0,d1\n vmlal.s16 q9,d0,d1\n vmlal.s16 q10,d0,d1\n vmlal.s16 q11,d0,d1\n vmlal.s16 q12,d0,d1\n vmlal.s16 q13,d0,d1\n vmlal.s16 q14,d0,d1\n vmlal.s16 q15,d0,d1\n")
    COST("vld1.8 of 2 d registers", 4, "vld1.8 {d16-d17},[%[p]:128]\n vld1.8 {d18-d19},[%[p]:128]\n vld1.8 {d20-d21},[%[p]:128]\n vld1.8 {d22-d23},[%[p]:128]\n")
    COST("vmlal.s8 with such a vld1 beside it, the pair", 4, "vmlal.s8 q8,d0,d1\n vld1.8 {d4-d5},[%[p]:128]\n vmlal.s8 q9,d0,d1\n vld1.8 {d6-d7},[%[p]:128]\n vmlal.s8 q10,d0,d1\n vld1.8 {d24-d25},[%[p]:128]\n vmlal.s8 q11,d0,d1\n vld1.8 {d26-d27},[%[p]:128]\n")
    COST("vadd.i8 q", 8, "vadd.i8 q8,q0,q1\n vadd.i8 q9,q0,q1\n vadd.i8 q10,q0,q1\n vadd.i8 q11,q0,q1\n vadd.i8 q12,q0,q1\n vadd.i8 q13,q0,q1\n vadd.i8 q14,q0,q1\n vadd.i8 q15,q0,q1\n")
    // half the multiplies, (x1 + w2)(x2 + w1), with one bit less for weights and inputs: 2 rows x 2 inputs x 32 values
#define FI(M, X, Y, A, B, o) "vld1.8 {" X "},[%[p]:128]\n vld1.8 {" A "},[%[p]:128]\n vadd.i8 q12," o "\n vadd.i8 q13,q1,q2\n vld1.8 {" Y "},[%[p]:128]\n " M " q4,d24,d25\n vadd.i8 q14,q0,q3\n vld1.8 {" B "},[%[p]:128]\n " M " q5,d26,d27\n vadd.i8 q15,q1,q3\n " M " q6,d28,d29\n " M " q7,d30,d31\n"
    COST("half the multiplies, 128 multiply-adds", 1, FI("vmull.s8", "d0-d1", "d2-d3", "d4-d5", "d6-d7", "q0,q2") FI("vmlal.s8", "d0-d1", "d2-d3", "d4-d5", "d6-d7", "q0,q2") "vpadal.s16 q8,q4\n vpadal.s16 q9,q5\n vpadal.s16 q10,q6\n vpadal.s16 q11,q7\n")
    pick(true); int8_t *a = (int8_t *)mem.p; float *f = mem.p; for (int i = 0; i < 65536; i++) f[i] = rf(); std::vector<int32_t> s(352), k(352, 1 << 30); Buf d(65536);
    { const float ws[4] = {1, 1, 1, 1}, sc[2] = {1, 1}; float d[8]; auto one = [&](const char *n, auto f) { for (int kk : {64, 256, 352, 512, 1024}) { const double t = best([&] { for (int n = 0; n < 4000; n++) f(kk, a, a + 8192, a + 8192 + kk, ws, sc, d, d + 4); }); printf("  %s, %4d long: %.1f cycles per 128 multiply-adds\n", n, kk, t * HZ / 4000 / (kk / 16)); } }; one("rows ", kern<0>); one("woven", kern<1>); }
    { const double t = best([&] { for (int n = 0; n < 4000; n++) score8(a, a + 8192, a + 8448, s.data(), s.data() + 8); }); printf("  scores, 64 long: %.1f cycles per 128 multiply-adds\n", t * HZ / 4000 / 8); }
    // the four matrices of a layer one after another, as in the model: alone, then on all four cores
    { Mat8 W[4]; const int sz[4][2] = {{1536, 256}, {256, 512}, {1024, 256}, {256, 1024}}; for (int i = 0; i < 4; i++) { std::vector<int8_t> n((size_t)sz[i][0] * sz[i][1]); for (auto &v : n) v = (int8_t)(rnd() % 129 - 64); W[i].scale.assign(sz[i][0], 1e-4f); W[i].pack(n.data(), sz[i][0], sz[i][1]); }
      for (int th : {1, 4}) { double sum[4][4] = {}; NT = th; threads([&](int id) { Buf x(64 * 1536), y(64 * 1536), t; for (size_t i = 0; i < 64 * 1536; i++) x.p[i] = (i % 97) * .01f - .5f; for (int n = 0; n < 6; n++) for (int i = 0; i < 4; i++) { const double b = cpu(); US->gemm(W[i], 64, x.p, sz[i][1], y.p, sz[i][0], t); sum[id][i] += cpu() - b; } });
          for (int i = 0; i < 4; i++) { double z = 0; for (int j = 0; j < th; j++) z += sum[j][i]; printf("  matrix %4d x %4d, %d threads: %.1f cycles per 128 multiply-adds\n", sz[i][0], sz[i][1], th, z * HZ / (th * 6. * 64 * sz[i][0] * sz[i][1] / 128)); } } }
    auto each = [](const char *n, double t, double c) { printf("  %-24s %.2f cycles a value\n", n, t * HZ / c); };
    each("softmax", best([&] { for (int n = 0; n < 2000; n++) { for (int i = 0; i < 352; i++) s[i] = i * 1000; softmax8(s.data(), k.data(), 1 << 26, 352, (int8_t *)d.p); } }), 2000. * 352);
    each("gelu", best([&] { f4 m[4] = {}; for (int n = 0; n < 2000; n++) gelu(f, f + 2048, f + 4096, 1024, m); }), 2000. * 1024); each("tanh", best([&] { for (int n = 0; n < 2000; n++) tanhs(f, f + 2048, 1024); }), 2000. * 1024);
    for (int i = 0; i < 65536; i++) f[i] = rf(); each("to 8-bit", best([&] { for (int n = 0; n < 2000; n++) quant(f, nullptr, 1024, (int8_t *)d.p); }), 2000. * 1024); each("norm", best([&] { for (int n = 0; n < 2000; n++) norm(f, f + 2048, d.p, 256); }), 2000. * 256);
    Att8 w; for (int S : {62, 345}) { char n[40]; snprintf(n, sizeof n, "attention, %d", S); each(n, best([&] { for (int h = 0; h < 4; h++) { w.open(S); for (int i = 0; i < S; i++) put(w, i, f + i * 160, f + i * 160 + 64, f + i * 160 + 128); US->att(w, d.p, 128, f, 1); } }), 4. * S * S); }
}
#endif
int main(int c, char **v) { check(); if (!ok) return 1;
#if defined(__arm__)
    if (c > 1 && !strcmp(v[1], "time")) { guard(); timing(); state(); }
#endif
}
