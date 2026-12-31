// BS-RoFormer stem splitter for 32-bit MPCs (Cortex-A17) with a PC build of the same arithmetic.
// Reads the GGUF model steMPC uses (F16 weights). The weight matrices run as 32-bit float or as 8-bit.
//
//   stems <model.gguf> <in.wav> <out.wav> --chunk-size 176400 --overlap 1       split a file the way steMPC asks for it: writes
//                                      out_stem_0.wav and on, in the model's order, and reports "NN %\r" after every chunk
//   stems -make <F16.gguf> <8bit.gguf>                                          write the model with 8-bit weights
//   stems <model.gguf> <in.wav> <out folder> [-8] [-t threads] [-s stem,stem]   split a file, for tests
//   stems <model.gguf> <in.wav> <out folder> -dump [-8]                         first chunk's masks, for checking
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <time.h>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#else
#include <immintrin.h>
#endif
#ifdef __linux__
#include <sched.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

[[noreturn]] static void die(const std::string &s) { fprintf(stderr, "%s\n", s.c_str()); exit(1); }
static double now() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

struct Buf { // floats, 64-byte aligned
    void *raw = nullptr; float *p = nullptr; size_t n = 0;
    Buf() {} explicit Buf(size_t c) { get(c); }
    Buf(const Buf &) = delete; Buf &operator=(const Buf &) = delete;
    ~Buf() { free(raw); }
    float *get(size_t c) { if (c > n) { free(raw); raw = calloc(c * 4 + 128, 1); if (!raw) die("not enough memory"); p = (float *)(((uintptr_t)raw + 63) & ~(uintptr_t)63); n = c; } return p; }
};

#include "kern8.h"

// ---------------------------------------------------------------- four floats at a time, the same source on both
typedef float f4 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
static inline f4 ld(const float *p) { f4 v; memcpy(&v, p, 16); return v; }
static inline void st(float *p, f4 v) { memcpy(p, &v, 16); }
static inline f4 all(float x) { return (f4){x, x, x, x}; }
static inline f4 pick(i4 m, f4 a, f4 b) { return (f4)((m & (i4)a) | (~m & (i4)b)); }
static inline f4 vmax(f4 a, f4 b) { return pick(a > b, a, b); }
static inline f4 vmin(f4 a, f4 b) { return pick(a < b, a, b); }
static inline f4 vabs(f4 a) { return (f4)((i4)a & 0x7fffffff); }
static inline float hsum(f4 a) { return (a[0] + a[2]) + (a[1] + a[3]); }
static inline i4 nearest(f4 z) { const i4 sg = (i4)z & (i4){INT32_MIN, INT32_MIN, INT32_MIN, INT32_MIN}; return __builtin_convertvector(z + (f4)(sg | (i4)all(.5f)), i4); } // halves away from zero
static inline f4 vrecip(f4 x) {
#if defined(__ARM_NEON)
    float32x4_t v = (float32x4_t)x, r = vrecpeq_f32(v); r = vmulq_f32(r, vrecpsq_f32(v, r)); return (f4)vmulq_f32(r, vrecpsq_f32(v, r));
#else
    return 1.f / x;
#endif
}
static inline f4 vexp(f4 x) {
    x = vmin(vmax(x, all(-87.f)), all(88.f)); const i4 n = nearest(x * 1.44269504f); const f4 f = __builtin_convertvector(n, f4);
    x = x - f * 0.693359375f; x = x + f * 2.12194440e-4f;
    f4 p = all(1.9875691500e-4f); p = p * x + 1.3981999507e-3f; p = p * x + 8.3334519073e-3f; p = p * x + 4.1665795894e-2f; p = p * x + 1.6666665459e-1f; p = p * x + 5.0000001201e-1f;
    p = x + x * x * p + 1.f; return (f4)((i4)p + (n << 23));
}
static inline f4 vsigmoid(f4 x) { return vrecip(1.f + vexp(-x)); }

// ---------------------------------------------------------------- kernels
// o[4][W] = sum over k of a[k][W] * x[k][4]
#if defined(__ARM_NEON) && defined(__arm__)
static void kern12(int kc, const float *a, const float *x, float *o) {
    asm volatile(
        "vmov.i32 q4, #0\n vmov.i32 q5, #0\n vmov.i32 q6, #0\n vmov.i32 q7, #0\n vmov.i32 q8, #0\n vmov.i32 q9, #0\n"
        "vmov.i32 q10, #0\n vmov.i32 q11, #0\n vmov.i32 q12, #0\n vmov.i32 q13, #0\n vmov.i32 q14, #0\n vmov.i32 q15, #0\n"
        "1:\n vld1.32 {d0-d1}, [%[x]:128]!\n vldmia %[a]!, {d2-d7}\n pld [%[a], #320]\n pld [%[x], #192]\n"
        "vmla.f32 q4, q1, d0[0]\n vmla.f32 q5, q2, d0[0]\n vmla.f32 q6, q3, d0[0]\n"
        "vmla.f32 q7, q1, d0[1]\n vmla.f32 q8, q2, d0[1]\n vmla.f32 q9, q3, d0[1]\n"
        "vmla.f32 q10, q1, d1[0]\n vmla.f32 q11, q2, d1[0]\n vmla.f32 q12, q3, d1[0]\n subs %[k], %[k], #1\n"
        "vmla.f32 q13, q1, d1[1]\n vmla.f32 q14, q2, d1[1]\n vmla.f32 q15, q3, d1[1]\n bne 1b\n"
        "vstmia %[o]!, {d8-d15}\n vstmia %[o]!, {d16-d31}\n"
        : [a] "+r"(a), [x] "+r"(x), [k] "+r"(kc), [o] "+r"(o)
        :: "cc", "memory", "q0", "q1", "q2", "q3", "q4", "q5", "q6", "q7", "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15");
}
static void kern8(int kc, const float *a, const float *x, float *o) {
    asm volatile(
        "vmov.i32 q4, #0\n vmov.i32 q5, #0\n vmov.i32 q6, #0\n vmov.i32 q7, #0\n vmov.i32 q8, #0\n vmov.i32 q9, #0\n vmov.i32 q10, #0\n vmov.i32 q11, #0\n"
        "1:\n vld1.32 {d0-d1}, [%[x]:128]!\n vldmia %[a]!, {d2-d5}\n pld [%[a], #256]\n pld [%[x], #192]\n"
        "vmla.f32 q4, q1, d0[0]\n vmla.f32 q5, q2, d0[0]\n vmla.f32 q6, q1, d0[1]\n vmla.f32 q7, q2, d0[1]\n subs %[k], %[k], #1\n"
        "vmla.f32 q8, q1, d1[0]\n vmla.f32 q9, q2, d1[0]\n vmla.f32 q10, q1, d1[1]\n vmla.f32 q11, q2, d1[1]\n bne 1b\n"
        "vstmia %[o]!, {d8-d15}\n vstmia %[o]!, {d16-d23}\n"
        : [a] "+r"(a), [x] "+r"(x), [k] "+r"(kc), [o] "+r"(o)
        :: "cc", "memory", "q0", "q1", "q2", "q4", "q5", "q6", "q7", "q8", "q9", "q10", "q11");
}
#else
static void kern12(int kc, const float *a, const float *x, float *o) {
    __m128 c[4][3]; for (auto &j : c) for (auto &v : j) v = _mm_setzero_ps();
    for (int k = 0; k < kc; k++, a += 12, x += 4) { const __m128 a0 = _mm_load_ps(a), a1 = _mm_load_ps(a + 4), a2 = _mm_load_ps(a + 8);
#define J(j) { const __m128 b = _mm_broadcast_ss(x + j); c[j][0] = _mm_fmadd_ps(a0, b, c[j][0]); c[j][1] = _mm_fmadd_ps(a1, b, c[j][1]); c[j][2] = _mm_fmadd_ps(a2, b, c[j][2]); }
        J(0) J(1) J(2) J(3) }
    for (int j = 0; j < 4; j++) for (int i = 0; i < 3; i++) _mm_storeu_ps(o + j * 12 + i * 4, c[j][i]);
}
static void kern8(int kc, const float *a, const float *x, float *o) {
    __m256 c[4]; for (auto &v : c) v = _mm256_setzero_ps();
    for (int k = 0; k < kc; k++, a += 8, x += 4) { const __m256 q = _mm256_load_ps(a); for (int j = 0; j < 4; j++) c[j] = _mm256_fmadd_ps(q, _mm256_broadcast_ss(x + j), c[j]); }
    for (int j = 0; j < 4; j++) _mm256_storeu_ps(o + j * 8, c[j]);
}
#endif

// ---------------------------------------------------------------- matrix multiply, float
#if defined(__arm__)
constexpr int NB = 32; // the fastest on the One+
#else
constexpr int NB = 64;
#endif
struct Mat { // M outputs x K inputs, in panels of W outputs and chunks of KC inputs
    int M = 0, K = 0, W = 12, KC = 256; Buf b;
    int panels() const { return (M + W - 1) / W; }
    float *at(int i, int k0, int kc) const { return b.p + (size_t)k0 * panels() * W + (size_t)i * W * kc; }
    void shape(int m, int k, int w, int c) { M = m; K = k; W = w; KC = c; b.get((size_t)panels() * W * K); }
    void rows(const float *s, size_t sd, int m, int k, int w = 12, int c = 256) { // s[m][k]
        shape(m, k, w, c);
        for (int k0 = 0; k0 < K; k0 += KC) { const int kc = std::min(KC, K - k0);
            for (int i = 0; i < panels(); i++) { float *o = at(i, k0, kc);
                for (int r = 0; r < W; r++) { const int row = i * W + r; const float *q = s + row * sd + k0; for (int j = 0; j < kc; j++) o[j * W + r] = row < M ? q[j] : 0; } } }
    }
    void cols8(const float *s, size_t sd, int m, int k, int c) { // s[k][m], m a multiple of 8
        shape(m, k, 8, c);
        for (int k0 = 0; k0 < K; k0 += KC) { const int kc = std::min(KC, K - k0);
            for (int i = 0; i < panels(); i++) { float *o = at(i, k0, kc); for (int j = 0; j < kc; j++) memcpy(o + j * 8, s + (k0 + j) * sd + i * 8, 32); } }
    }
};
static void pack4(const float *x, size_t xs, int cnt, int kc, float *o) {
    int k = 0;
    if (cnt == 4) { const float *a = x, *b = x + xs, *c = b + xs, *d = c + xs;
        for (; k + 4 <= kc; k += 4) { const f4 p = ld(a + k), q = ld(b + k), r = ld(c + k), s = ld(d + k);
            const f4 t0 = __builtin_shufflevector(p, q, 0, 4, 1, 5), t1 = __builtin_shufflevector(r, s, 0, 4, 1, 5), t2 = __builtin_shufflevector(p, q, 2, 6, 3, 7), t3 = __builtin_shufflevector(r, s, 2, 6, 3, 7);
            st(o + k * 4, __builtin_shufflevector(t0, t1, 0, 1, 4, 5)); st(o + k * 4 + 4, __builtin_shufflevector(t0, t1, 2, 3, 6, 7)); st(o + k * 4 + 8, __builtin_shufflevector(t2, t3, 0, 1, 4, 5)); st(o + k * 4 + 12, __builtin_shufflevector(t2, t3, 2, 3, 6, 7)); } }
    for (; k < kc; k++) for (int j = 0; j < 4; j++) o[k * 4 + j] = j < cnt ? x[j * xs + k] : 0;
}
// D[n][m] = sum over k of A[m][k] * X[n][k]
static void gemm(const Mat &A, int N, const float *X, size_t xs, float *D, size_t ds, Buf &tmp) {
    const int W = A.W, np = A.panels(); float *px = tmp.get((size_t)(NB + 4) * A.KC); alignas(32) float o[48];
    for (int k0 = 0; k0 < A.K; k0 += A.KC) { const int kc = std::min(A.KC, A.K - k0);
        for (int n0 = 0; n0 < N; n0 += NB) { const int nb = std::min(NB, N - n0);
            for (int j = 0; j < nb; j += 4) pack4(X + (n0 + j) * xs + k0, xs, std::min(4, nb - j), kc, px + (size_t)j * kc);
            for (int i = 0; i < np; i++) { const float *a = A.at(i, k0, kc); const int mr = std::min(W, A.M - i * W);
                for (int j = 0; j < nb; j += 4) {
                    if (W == 12) kern12(kc, a, px + (size_t)j * kc, o); else kern8(kc, a, px + (size_t)j * kc, o);
                    for (int c = 0; c < std::min(4, nb - j); c++) { float *d = D + (n0 + j + c) * ds + i * W; const float *q = o + c * W; int r = 0;
                        if (k0) { for (; r + 4 <= mr; r += 4) st(d + r, ld(d + r) + ld(q + r)); for (; r < mr; r++) d[r] += q[r]; }
                        else { for (; r + 4 <= mr; r += 4) st(d + r, ld(q + r)); for (; r < mr; r++) d[r] = q[r]; } } } } } }
}

// ---------------------------------------------------------------- matrix multiply, 8-bit weights and inputs
static float ALPHA = .5f;
struct Mat8 { // M a multiple of 4, K a multiple of 32; one scale per output
    int M = 0, K = 0; Buf b; std::vector<float> scale, pre; // pre: what each input is multiplied by, so that no loud channel takes up the whole range; empty: nothing
    int8_t *p() const { return (int8_t *)b.p; }
    void pack(const int8_t *n, int m, int k) { M = m; K = k; b.get((size_t)m * k / 4); for (int i = 0; i < m; i++) { int8_t *o = p() + (size_t)(i / 4) * 4 * k; for (int j = 0; j < k; j += 8) memcpy(o + slot(i % 4, j), n + (size_t)i * k + j, 8); } }
    void rows(const float *w, int m, int k, const float *act) { std::vector<int8_t> n; reduce(w, m, k, act, n); pack(n.data(), m, k); }
    void reduce(const float *w, int m, int k, const float *act, std::vector<int8_t> &out) { // act: how large each input gets
        if (m % 4 || k % 32) die("a weight matrix has a size the 8-bit math can't take");
        std::vector<float> v(w, w + (size_t)m * k); const float *s = v.data();
        if (act) { double lg = 0; std::vector<float> z(k); pre.resize(k); for (int j = 0; j < k; j++) { float t = 1e-6f; for (int i = 0; i < m; i++) t = std::max(t, fabsf(w[(size_t)i * k + j])); z[j] = powf(std::max(act[j], 1e-4f), ALPHA) * powf(t, ALPHA - 1); lg += log(z[j]); }
            const float g = (float)exp(-lg / k); for (int j = 0; j < k; j++) { z[j] *= g; pre[j] = 1 / z[j]; for (int i = 0; i < m; i++) v[(size_t)i * k + j] *= z[j]; } }
        scale.resize(m); out.resize((size_t)m * k); std::vector<int> n(k);
        for (int i = 0; i < m; i++) { const float *q = s + (size_t)i * k; float t = 1e-9f; for (int j = 0; j < k; j++) t = std::max(t, fabsf(q[j]));
            for (float top = 127;;) { const float inv = top / t; int worst = 0; for (int j = 0; j < k; j++) n[j] = (int)(q[j] * inv + (q[j] < 0 ? -.5f : .5f));
                for (int j = 0; j < k; j += 32) for (int l = 0; l < 8; l++) worst = std::max(worst, abs(n[j + l]) + abs(n[j + l + 8]) + abs(n[j + l + 16]) + abs(n[j + l + 24]));
                if (worst <= 258) { scale[i] = 1 / inv; break; } top *= 257.f / worst; } // four products with an input of up to 127 must fit 16 bits
            for (int j = 0; j < k; j++) out[(size_t)i * k + j] = (int8_t)n[j]; }
    }
};
static inline void narrow(const i4 *a, int8_t *q) { // 16 whole numbers to bytes
#if defined(__ARM_NEON)
    vst1q_s8(q, vcombine_s8(vmovn_s16(vcombine_s16(vmovn_s32((int32x4_t)a[0]), vmovn_s32((int32x4_t)a[1]))), vmovn_s16(vcombine_s16(vmovn_s32((int32x4_t)a[2]), vmovn_s32((int32x4_t)a[3])))));
#else
    _mm_storeu_si128((__m128i *)q, _mm_packs_epi16(_mm_packs_epi32((__m128i)a[0], (__m128i)a[1]), _mm_packs_epi32((__m128i)a[2], (__m128i)a[3])));
#endif
}
static inline float top4(const f4 *m) { const f4 u = vmax(vmax(m[0], m[1]), vmax(m[2], m[3])); return std::max(std::max(u[0], u[1]), std::max(u[2], u[3])); }
static float to8(const float *x, int k, int8_t *q, float t, float top = 127) { // t: the largest there is in x; k a multiple of 16
    const float s = top / t; i4 n[4]; for (int j = 0; j < k; j += 16) { for (int l = 0; l < 4; l++) n[l] = nearest(ld(x + j + l * 4) * s); narrow(n, q + j); } return t / top;
}
static float quant(const float *x, const float *pre, int k, int8_t *q) { // one scale per input vector; k a multiple of 16
    f4 m[4]; for (auto &v : m) v = all(1e-9f);
    if (!pre) { for (int j = 0; j < k; j += 16) for (int l = 0; l < 4; l++) m[l] = vmax(m[l], vabs(ld(x + j + l * 4))); return to8(x, k, q, top4(m)); }
    for (int j = 0; j < k; j += 16) for (int l = 0; l < 4; l++) m[l] = vmax(m[l], vabs(ld(x + j + l * 4) * ld(pre + j + l * 4)));
    const float t = top4(m), s = 127 / t; i4 n[4]; for (int j = 0; j < k; j += 16) { for (int l = 0; l < 4; l++) n[l] = nearest(ld(x + j + l * 4) * ld(pre + j + l * 4) * s); narrow(n, q + j); } return t / 127;
}
#if defined(__arm__)
constexpr int ROWS = 32, FEW = 16; // how many inputs go through a matrix 256 wide, and through the wider ones, at a time. Even.
#else
constexpr int ROWS = 64, FEW = 64;
#endif
constexpr int BIG = 64;
// D[n][i - from] = A[i][k] * X[n][k] for the outputs from..to and nb inputs, already in bytes; an odd one is followed by a row of zeros.
// While a panel of weights is in use the next one is fetched, so that no multiply waits for memory.
template <int V> static void mul8(const Mat8 &A, int from, int to, int nb, const int8_t *q, const float *sc, float *D, size_t ds) {
    const int K = A.K, lines = K / 16, each = (lines * 2 + nb - 1) / nb; alignas(16) float none[4];
    for (int i = from; i < to; i += 4) { const int8_t *a = A.p() + (size_t)i * K, *next = a + (size_t)4 * K; const float *ws = &A.scale[i]; float *d = D + (i - from); int line = 0;
        for (int j = 0; j < nb; j += 2, d += 2 * ds) { for (const int e = std::min(line + each, lines); line < e; line++) __builtin_prefetch(next + line * 64);
            kern<V>(K, a, q + (size_t)j * K, q + (size_t)(j + 1) * K, ws, sc + j, d, j + 1 < nb ? d + ds : none); } }
}
// the same for float inputs and any number of them. Results gather in one small block, 16 to a row, and leave a whole cache line at a time: the output rows lie so far apart that they would throw each other out of the cache.
template <int V> static void gemm8k(const Mat8 &A, int N, const float *X, size_t xs, float *D, size_t ds, Buf &tmp) {
    const int NB = A.K <= 256 ? ROWS : FEW, K = A.K; int8_t *q = (int8_t *)tmp.get((size_t)(NB + 2) * K / 4 + 16); float sc[BIG + 2]; alignas(64) float O[BIG][16]; const float *pre = A.pre.empty() ? nullptr : A.pre.data();
    for (int n0 = 0; n0 < N; n0 += NB) { const int nb = std::min(NB, N - n0);
        for (int j = 0; j < nb; j++) sc[j] = quant(X + (n0 + j) * xs, pre, K, q + (size_t)j * K);
        if (nb & 1) { memset(q + (size_t)nb * K, 0, K); sc[nb] = 0; }
        for (int i = 0; i < A.M; i += 16) { const int to = std::min(A.M, i + 16); mul8<V>(A, i, to, nb, q, sc, O[0], 16); for (int j = 0; j < nb; j++) memcpy(D + (n0 + j) * ds + i, O[j], (size_t)(to - i) * 4); } }
}

// ---------------------------------------------------------------- attention in whole numbers
#if defined(__ARM_NEON)
typedef int32x4_t w4; typedef int16x8_t w8;
static inline w4 mulh(w4 a, w4 b) { return vqdmulhq_s32(a, b); } // a * b / 2^31
static inline w4 ldi(const int32_t *p) { return vld1q_s32(p); }
static inline w4 dupi(int32_t v) { return vdupq_n_s32(v); }
static inline w4 maxi(w4 a, w4 b) { return vmaxq_s32(a, b); }
static inline w4 subi(w4 a, w4 b) { return vsubq_s32(a, b); }
static inline w4 up11(w4 a) { return vshlq_n_s32(a, 11); }
static inline void sti(int32_t *p, w4 v) { vst1q_s32(p, v); }
static inline w8 pack16(w4 a, w4 b) { return vcombine_s16(vqmovn_s32(a), vqmovn_s32(b)); }
static inline w8 mulr(w8 a, w8 b) { return vqrdmulhq_s16(a, b); } // a * b / 2^15, rounded
static inline w8 dups(int v) { return vdupq_n_s16((int16_t)v); }
static inline w8 adds(w8 a, w8 b) { return vaddq_s16(a, b); }
static inline w8 frac(w8 u) { return vshlq_n_s16(vandq_s16(u, vdupq_n_s16(2047)), 4); }
static inline w8 down(w8 p, w8 u) { return vshlq_s16(p, vnegq_s16(vshrq_n_s16(u, 11))); } // p >> (u >> 11)
static inline w8 lds(const int16_t *p) { return vld1q_s16(p); }
static inline void bytes(int8_t *q, w8 a, w8 b) { vst1q_s8(q, vcombine_s8(vshrn_n_s16(a, 8), vshrn_n_s16(b, 8))); }
#else
typedef __m128i w4; typedef __m128i w8;
static inline w4 mulh(w4 a, w4 b) { const __m128i e = _mm_srli_epi64(_mm_slli_epi64(_mm_mul_epi32(a, b), 1), 32), o = _mm_slli_epi64(_mm_mul_epi32(_mm_srli_epi64(a, 32), _mm_srli_epi64(b, 32)), 1); return _mm_blend_epi16(e, o, 0xcc); }
static inline w4 ldi(const int32_t *p) { return _mm_loadu_si128((const __m128i *)p); }
static inline w4 dupi(int32_t v) { return _mm_set1_epi32(v); }
static inline w4 maxi(w4 a, w4 b) { return _mm_max_epi32(a, b); }
static inline w4 subi(w4 a, w4 b) { return _mm_sub_epi32(a, b); }
static inline w4 up11(w4 a) { return _mm_slli_epi32(a, 11); }
static inline void sti(int32_t *p, w4 v) { _mm_storeu_si128((__m128i *)p, v); }
static inline w8 pack16(w4 a, w4 b) { return _mm_packs_epi32(a, b); }
static inline w8 mulr(w8 a, w8 b) { return _mm_mulhrs_epi16(a, b); }
static inline w8 dups(int v) { return _mm_set1_epi16((int16_t)v); }
static inline w8 adds(w8 a, w8 b) { return _mm_add_epi16(a, b); }
static inline w8 frac(w8 u) { return _mm_slli_epi16(_mm_and_si128(u, _mm_set1_epi16(2047)), 4); }
static inline w8 down(w8 p, w8 u) { const __m256i r = _mm256_srlv_epi32(_mm256_cvtepi16_epi32(p), _mm256_cvtepi16_epi32(_mm_srai_epi16(u, 11))); return _mm_packs_epi32(_mm256_castsi256_si128(r), _mm256_extracti128_si256(r, 1)); }
static inline w8 lds(const int16_t *p) { return _mm_loadu_si128((const __m128i *)p); }
static inline void bytes(int8_t *q, w8 a, w8 b) { _mm_storeu_si128((__m128i *)q, _mm_packs_epi16(_mm_srli_epi16(a, 8), _mm_srli_epi16(b, 8))); }
#endif
// scores o[0..n) times each key's own scale ks (as a share of 2^31) -> weights 0..127 in q, the largest always 127; c: how many powers of two one step is worth, times 2^31. n a multiple of 16. Returns the sum of q.
// Rounding to 7 bits would drop the many small weights together. An ordered dither rounds neighbors differently, so that they keep their sum.
static const int16_t dither[16] = {8, 136, 72, 200, 40, 168, 104, 232, 24, 152, 88, 216, 56, 184, 120, 248};
static int softmax8(int32_t *o, const int32_t *ks, int32_t c, int n, int8_t *q) {
    w4 m0 = dupi(INT32_MIN), m1 = m0, m2 = m0, m3 = m0;
    for (int i = 0; i < n; i += 16) { const w4 a = mulh(up11(ldi(o + i)), ldi(ks + i)), b = mulh(up11(ldi(o + i + 4)), ldi(ks + i + 4)), d = mulh(up11(ldi(o + i + 8)), ldi(ks + i + 8)), e = mulh(up11(ldi(o + i + 12)), ldi(ks + i + 12));
        m0 = maxi(m0, a); m1 = maxi(m1, b); m2 = maxi(m2, d); m3 = maxi(m3, e); sti(o + i, a); sti(o + i + 4, b); sti(o + i + 8, d); sti(o + i + 12, e); }
    int32_t t[4]; sti(t, maxi(maxi(m0, m1), maxi(m2, m3))); const w4 top = dupi(std::max(std::max(t[0], t[1]), std::max(t[2], t[3]))), C = dupi(c); const w8 one = dups(32512), k1 = dups(-22493), k2 = dups(7541), k3 = dups(-1306), d0 = lds(dither), d1 = lds(dither + 8); int sum = 0;
    for (int i = 0; i < n; i += 16) { const w8 u = pack16(mulh(subi(top, ldi(o + i)), C), mulh(subi(top, ldi(o + i + 4)), C)), v = pack16(mulh(subi(top, ldi(o + i + 8)), C), mulh(subi(top, ldi(o + i + 12)), C)); // how many powers of two under the largest, 2048 to one
        const w8 f = frac(u), g = frac(v); w8 p = adds(mulr(f, k3), k2), r = adds(mulr(g, k3), k2); p = adds(mulr(p, f), k1); r = adds(mulr(r, g), k1); p = adds(mulr(p, f), one); r = adds(mulr(r, g), one); bytes(q + i, adds(down(p, u), d0), adds(down(r, v), d1)); }
#if defined(__ARM_NEON)
    int32x4_t s = vdupq_n_s32(0); for (int i = 0; i < n; i += 16) s = vpadalq_s16(s, vpaddlq_s8(vld1q_s8(q + i))); sti(t, s); sum = t[0] + t[1] + t[2] + t[3];
#else
    for (int i = 0; i < n; i++) sum += q[i];
#endif
    return sum;
}
// Queries and keys as bytes and values as floats, one head: that much stays in the cache.
struct Att8 { Buf q, k, v, kt, vb, vt, a, s, ks, qd; std::vector<float> qs, kv; float vm[64]; int S = 0;
    void open(int len) { S = len; const size_t n = S + 1; q.get(n * 64 / 4 + 4); k.get(n * 64 / 4 + 4); v.get(n * 64); qs.resize(n); kv.resize(n); for (float &x : vm) x = 1e-9f; }
    int8_t *Q(int s) { return (int8_t *)q.p + (size_t)s * 64; } int8_t *K(int s) { return (int8_t *)k.p + (size_t)s * 64; }
    void largest(int s, int c) { for (int j = 0; j < 64; j += 16) { f4 m[4]; for (int l = 0; l < 4; l++) m[l] = ld(vm + j + l * 4); const float *x = v.p + (size_t)s * 64 + j; for (int i = 0; i < c; i++, x += 64) for (int l = 0; l < 4; l++) m[l] = vmax(m[l], vabs(ld(x + l * 4))); for (int l = 0; l < 4; l++) st(vm + j + l * 4, m[l]); } } // of values s to s + c
};
// -> o: S vectors of 64, os apart, each times its gate (gs apart)
template <int KV> static void attention8k(Att8 &w, float *o, size_t os, const float *gate, size_t gs) {
    const int S = w.S, P = (S + 31) / 32 * 32; constexpr int D = 64; constexpr int QB = 16; int8_t *Q = w.Q(0), *K = (int8_t *)w.kt.get((size_t)P * D / 4), *V = (int8_t *)w.vb.get((size_t)P * D / 4); const int8_t *k = w.K(0); const float *v = w.v.p, *qs = w.qs.data(), *kv = w.kv.data(); int8_t *VT = (int8_t *)w.vt.get((size_t)P * D / 4), *A = (int8_t *)w.a.get((size_t)(QB + 1) * P / 4 + 4), *QD = (int8_t *)w.qd.get((size_t)(QB + 1) * D + 4); int32_t *sc = (int32_t *)w.s.get((size_t)(QB + 1) * P), *ks = (int32_t *)w.ks.get(P);
    float kt = 1e-9f; for (int s = 0; s < S; s++) kt = std::max(kt, kv[s]);
    for (int s = 0; s < P; s += 8) { if (s + 8 <= S) turn_keys(k + (size_t)s * D, K + (size_t)s * D); else { alignas(16) int8_t t[8 * D] = {}; if (s < S) memcpy(t, k + (size_t)s * D, (size_t)(S - s) * D); turn_keys(t, K + (size_t)s * D); } }
    for (int s = 0; s < P; s++) ks[s] = s < S ? (int32_t)std::min(2147483520.f, kv[s] / kt * 2147483648.f) : 0;
    if (S & 1) memset(Q + (size_t)S * D, 0, D);
    alignas(16) float vm[D], vi[D]; memcpy(vm, w.vm, sizeof vm); // values: one scale per output, +-64
    for (int j = 0; j < D; j++) { vi[j] = 64 / vm[j]; vm[j] /= 64; }
    for (int s = 0; s < S; s++) { const float *x = v + (size_t)s * D; for (int j = 0; j < D; j += 16) { i4 n[4]; for (int l = 0; l < 4; l++) n[l] = nearest(ld(x + j + l * 4) * ld(vi + j + l * 4)); narrow(n, V + (size_t)s * D + j); } }
    memset(V + (size_t)S * D, 0, (size_t)(P - S) * D);
    for (int s = 0; s < P; s += 8) for (int j = 0; j < D; j += 8) { const int8_t *x = V + (size_t)s * D + j; int8_t *d0 = VT + (size_t)j * P, *d1 = d0 + (size_t)4 * P; // 8 x 8 bytes turned
#if defined(__ARM_NEON)
        const int8x8x2_t a = vtrn_s8(vld1_s8(x), vld1_s8(x + D)), b = vtrn_s8(vld1_s8(x + 2 * D), vld1_s8(x + 3 * D)), c = vtrn_s8(vld1_s8(x + 4 * D), vld1_s8(x + 5 * D)), d = vtrn_s8(vld1_s8(x + 6 * D), vld1_s8(x + 7 * D));
#define T4(p, q, i) vtrn_s16(vreinterpret_s16_s8(p.val[i]), vreinterpret_s16_s8(q.val[i]))
        const int16x4x2_t e = T4(a, b, 0), f = T4(a, b, 1), g = T4(c, d, 0), h = T4(c, d, 1);
#define T8(p, q, i) vtrn_s32(vreinterpret_s32_s16(p.val[i]), vreinterpret_s32_s16(q.val[i]))
        const int32x2x2_t r04 = T8(e, g, 0), r26 = T8(e, g, 1), r15 = T8(f, h, 0), r37 = T8(f, h, 1);
#define PUT(p, r, z) vst1_s8(p + slot(r, s), vreinterpret_s8_s32(z))
        PUT(d0, 0, r04.val[0]); PUT(d0, 1, r15.val[0]); PUT(d0, 2, r26.val[0]); PUT(d0, 3, r37.val[0]); PUT(d1, 0, r04.val[1]); PUT(d1, 1, r15.val[1]); PUT(d1, 2, r26.val[1]); PUT(d1, 3, r37.val[1]);
#undef T4
#undef T8
#undef PUT
#else
        for (int r = 0; r < 8; r++) for (int e = 0; e < 8; e++) (r < 4 ? d0 : d1)[slot(r % 4, s + e)] = x[e * D + r];
#endif
    }
    for (int b = 0; b < S; b += QB) { const int c = std::min(QB, S - b); float n[BIG + 1];
        for (int j = 0; j < c + (c & 1); j++) repeat_pairs(Q + (size_t)(b + j) * D, QD + (size_t)j * 4 * D);
        for (int s = 0; s < P; s += 8) for (int j = 0; j < c; j += 2) { int32_t *x = sc + (size_t)j * P + s; score8(K + (size_t)s * D, QD + (size_t)j * 4 * D, QD + (size_t)(j + 1) * 4 * D, x, x + P); }
        for (int j = 0; j < c; j++) { int32_t *x = sc + (size_t)j * P; for (int s = S; s < P; s++) x[s] = 0; const int32_t f = (int32_t)std::min(2147483520.f, kt * qs[b + j] * (1.44269504f / 8) * 2147483648.f);
            // the empty places at the end get the lowest score there is, not 0
            int32_t keep[32]; for (int s = S; s < P; s++) keep[s - S] = ks[s], ks[s] = 2147483520, x[s] = -520192; int sum = softmax8(x, ks, f, P, A + (size_t)j * P); for (int s = S; s < P; s++) { ks[s] = keep[s - S]; sum -= A[(size_t)j * P + s]; A[(size_t)j * P + s] = 0; } n[j] = 1.f / sum; }
        if (c & 1) memset(A + (size_t)c * P, 0, P);
        alignas(64) float O[QB + 1][16]; n[c] = 0;
        for (int d = 0; d < D; d += 4) { const int at = d & 15; const int8_t *a = VT + (size_t)d * P;
            for (int j = 0; j < c; j += 2) kern<KV>(P, a, A + (size_t)j * P, A + (size_t)(j + 1) * P, vm + d, n + j, O[j] + at, O[j + 1] + at);
            if (at == 12) for (int j = 0; j < c; j++) { const float g = gate[(size_t)(b + j) * gs]; for (int l = 0; l < 16; l += 4) st(o + (size_t)(b + j) * os + d - 12 + l, ld(O[j] + l) * g); } } }
}
static struct { const char *name; decltype(&mul8<0>) mul; decltype(&gemm8k<0>) gemm; decltype(&attention8k<0>) att; } kerns[] = { {"rows", mul8<0>, gemm8k<0>, attention8k<0>},
#if defined(__arm__)
    {"woven", mul8<1>, gemm8k<1>, attention8k<1>},
#endif
};
static auto *US = &kerns[0]; // the kernel in use; pick() times them and keeps the fastest

// ---------------------------------------------------------------- functions
static void softmax(float *r, int n, float scale) {
    f4 m = all(-INFINITY); int i = 0; for (; i + 4 <= n; i += 4) m = vmax(m, ld(r + i)); float mx = std::max(std::max(m[0], m[1]), std::max(m[2], m[3])); for (; i < n; i++) mx = std::max(mx, r[i]);
    f4 s = all(0); float sum = 0;
    for (i = 0; i + 4 <= n; i += 4) { const f4 e = vexp((ld(r + i) - mx) * scale); st(r + i, e); s += e; }
    if (i < n) { f4 t = all(0); for (int j = 0; i + j < n; j++) t[j] = r[i + j]; t = vexp((t - mx) * scale); for (int j = 0; i + j < n; j++) sum += r[i + j] = t[j]; }
    sum = 1 / (sum + hsum(s)); for (i = 0; i + 4 <= n; i += 4) st(r + i, ld(r + i) * sum); for (; i < n; i++) r[i] *= sum;
}
// Several vectors go through each curve side by side: every step waits 8 cycles for the one before, and the others fill that time.
static void gelu(float *y, const float *b, float *o, int n, f4 *top) { // o = x * (1/2 + a polynomial in x held to +-3.6), at most 4e-4 off, for x = y + b; n a multiple of 16; top: the largest so far
    for (int i = 0; i < n; i += 16) { f4 x[4], c[4], s[4], p[4];
        for (int j = 0; j < 4; j++) { x[j] = ld(y + i + j * 4) + ld(b + i + j * 4); c[j] = vmin(vmax(x[j], all(-3.6f)), all(3.6f)); s[j] = c[j] * c[j]; }
        for (int j = 0; j < 4; j++) p[j] = all(2.9006223e-05f) + s[j] * -5.4748575e-07f; for (int j = 0; j < 4; j++) p[j] = all(-6.46149739e-04f) + s[j] * p[j]; for (int j = 0; j < 4; j++) p[j] = all(8.02192007e-03f) + s[j] * p[j];
        for (int j = 0; j < 4; j++) p[j] = all(-6.30356024e-02f) + s[j] * p[j]; for (int j = 0; j < 4; j++) p[j] = all(.396840864f) + s[j] * p[j]; for (int j = 0; j < 4; j++) p[j] = all(.5f) + c[j] * p[j];
        for (int j = 0; j < 4; j++) { p[j] = x[j] * p[j]; st(o + i + j * 4, p[j]); top[j] = vmax(top[j], vabs(p[j])); } }
}
static void tanhs(float *y, const float *b, int n) { // tanh(y + b), at most 1e-4 off; n a multiple of 16
    for (int i = 0; i < n; i += 16) { f4 x[4], s[4], p[4], q[4];
        for (int j = 0; j < 4; j++) { x[j] = vmin(vmax(ld(y + i + j * 4) + ld(b + i + j * 4), all(-4.97f)), all(4.97f)); s[j] = x[j] * x[j]; }
        for (int j = 0; j < 4; j++) p[j] = all(378.f) + s[j]; for (int j = 0; j < 4; j++) q[j] = all(3150.f) + s[j] * 28.f; for (int j = 0; j < 4; j++) p[j] = all(17325.f) + s[j] * p[j]; for (int j = 0; j < 4; j++) q[j] = all(62370.f) + s[j] * q[j];
        for (int j = 0; j < 4; j++) p[j] = all(135135.f) + s[j] * p[j]; for (int j = 0; j < 4; j++) q[j] = vrecip(all(135135.f) + s[j] * q[j]); for (int j = 0; j < 4; j++) st(y + i + j * 4, x[j] * p[j] * q[j]); }
}
static float norm(const float *x, const float *g, float *y, int n) { // n a multiple of 4; the largest result
    f4 s[4] = {all(0), all(0), all(0), all(0)}; int i = 0; for (; i + 16 <= n; i += 16) for (int j = 0; j < 4; j++) { const f4 v = ld(x + i + j * 4); s[j] += v * v; } for (; i < n; i += 4) { const f4 v = ld(x + i); s[0] += v * v; }
    const f4 q = all(1 / sqrtf(hsum((s[0] + s[1]) + (s[2] + s[3])) / n + 1e-12f)); f4 m[4] = {all(1e-9f), all(1e-9f), all(1e-9f), all(1e-9f)};
    for (i = 0; i + 16 <= n; i += 16) for (int j = 0; j < 4; j++) { const f4 v = ld(x + i + j * 4) * q * ld(g + i + j * 4); st(y + i + j * 4, v); m[j] = vmax(m[j], vabs(v)); } for (; i < n; i += 4) { const f4 v = ld(x + i) * q * ld(g + i); st(y + i, v); m[0] = vmax(m[0], vabs(v)); }
    return top4(m);
}

// ---------------------------------------------------------------- the model file
struct Gguf {
    std::mutex mu; uint64_t kv0 = 0, kv1 = 0, nkv = 0;
    void read(uint64_t at, void *p, size_t n, const std::string &what) { std::lock_guard<std::mutex> l(mu); if (fseek(f, (long)(base + at), SEEK_SET) || fread(p, 1, n, f) != n) die("can't read " + what); }
    FILE *f; uint64_t base = 0; struct T { std::vector<uint64_t> d; uint32_t type; uint64_t off; }; std::map<std::string, T> t; std::map<std::string, uint64_t> kv;
    template <class V> V num() { V v; if (fread(&v, sizeof v, 1, f) != 1) die("the model file ends early"); return v; }
    std::string str() { const uint64_t n = num<uint64_t>(); if (n > 1 << 20) die("not a model file"); std::string s(n, 0); if (n && fread(&s[0], n, 1, f) != 1) die("the model file ends early"); return s; }
    uint64_t val(uint32_t ty) { switch (ty) { case 0: case 1: case 7: return num<uint8_t>(); case 2: case 3: return num<uint16_t>(); case 4: case 5: case 6: return num<uint32_t>(); case 10: case 11: case 12: return num<uint64_t>(); case 8: str(); return 0; case 9: { const uint32_t e = num<uint32_t>(); const uint64_t n = num<uint64_t>(); for (uint64_t i = 0; i < n; i++) val(e); return n; } } die("not a model file"); }
    explicit Gguf(const char *path) {
        f = fopen(path, "rb"); if (!f) die(std::string("can't open ") + path);
        if (num<uint32_t>() != 0x46554747) die("not a GGUF file"); num<uint32_t>(); const uint64_t nt = num<uint64_t>(), nk = num<uint64_t>(); if (nt > 100000 || nk > 10000) die("not a model file");
        kv0 = ftell(f); for (uint64_t i = 0; i < nk; i++) { const std::string k = str(); const uint32_t ty = num<uint32_t>(); kv[k] = val(ty); }
        kv1 = ftell(f); nkv = nk;
        for (uint64_t i = 0; i < nt; i++) { const std::string n = str(); T x; const uint32_t nd = num<uint32_t>(); if (nd > 4) die("not a model file"); for (uint32_t d = 0; d < nd; d++) x.d.push_back(num<uint64_t>()); x.type = num<uint32_t>(); x.off = num<uint64_t>(); t[n] = x; }
        const uint64_t a = kv.count("general.alignment") ? kv["general.alignment"] : 32; if (a != 32) die("the model file has an unusual layout"); base = ((uint64_t)ftell(f) + a - 1) / a * a;
    }
    std::vector<float> get(const std::string &n, size_t want) { // as floats, whatever the file has
        auto i = t.find(n); if (i == t.end()) die("the model has no " + n); size_t c = 1; for (auto d : i->second.d) c *= d; if (c != want) die("wrong size: " + n);
        std::vector<float> v(c); if (i->second.type == 0) { read(i->second.off, v.data(), c * 4, n); return v; }
        if (i->second.type != 1) die("can't use the number format of " + n);
        std::vector<uint16_t> h(c); read(i->second.off, h.data(), c * 2, n);
        for (size_t j = 0; j < c; j++) { const uint32_t s = (h[j] & 0x8000u) << 16, m = h[j] & 0x7fffu; float x; if (m < 0x400) x = m * (1.f / 16777216.f); else { const uint32_t u = (m << 13) + (112u << 23); memcpy(&x, &u, 4); } uint32_t u; memcpy(&u, &x, 4); u |= s; memcpy(&v[j], &u, 4); }
        return v;
    }
    bool bytes(const std::string &n) { auto i = t.find(n); return i != t.end() && i->second.type == 24; }
    std::vector<int> ints(const std::string &n, size_t want) { auto i = t.find(n); if (i == t.end() || i->second.type != 26 || i->second.d.size() != 1 || (want && i->second.d[0] != want)) die("the model has no usable " + n); std::vector<int> v(i->second.d[0]); read(i->second.off, v.data(), v.size() * 4, n); return v; }
    std::vector<int8_t> raw(const std::string &n, size_t want) { auto &i = t.at(n); size_t c = i.type == 0 ? 4 : i.type == 1 ? 2 : 1; if (i.type == 26) c = 4; for (auto d : i.d) c *= d; if (want && c != want) die("wrong size: " + n); std::vector<int8_t> v(c); read(i.off, v.data(), c, n); return v; }
};
// writes the model again with its large matrices in 8 bits: rows of bytes and, as <name>.scale, what each row is multiplied by
static void make8(Gguf &m, const char *path) {
    FILE *o = fopen(path, "wb"); if (!o) die(std::string("can't write ") + path); struct E { std::string n; std::vector<uint64_t> d; uint32_t type; std::string from; uint64_t off, size; }; std::vector<E> e; uint64_t off = 0;
    auto add = [&](const std::string &n, const std::vector<uint64_t> &d, uint32_t ty, const std::string &from, uint64_t size) { e.push_back({n, d, ty, from, off, size}); off += (size + 31) / 32 * 32; };
    for (auto &i : m.t) { const std::string &n = i.first; const auto &d = i.second.d; const bool w = i.second.type == 1 && d.size() == 2 && (n.compare(0, 9, "mask_est.") == 0 || (n.compare(0, 4, "blk.") == 0 && n.find("_gate.") == std::string::npos)); uint64_t c = 1; for (auto x : d) c *= x;
        if (w) { add(n, d, 24, n, c); add(n + ".scale", {d[1]}, 0, n, d[1] * 4); } else add(n, d, i.second.type, n, c * (i.second.type == 1 ? 2 : 4)); }
    auto u4 = [&](uint32_t v) { fwrite(&v, 4, 1, o); }; auto u8 = [&](uint64_t v) { fwrite(&v, 8, 1, o); }; u4(0x46554747); u4(3); u8(e.size()); u8(m.nkv); std::vector<char> h(m.kv1 - m.kv0); if (fseek(m.f, (long)m.kv0, SEEK_SET) || fread(h.data(), 1, h.size(), m.f) != h.size()) die("can't read the model"); fwrite(h.data(), 1, h.size(), o);
    for (auto &x : e) { u8(x.n.size()); fwrite(x.n.data(), 1, x.n.size(), o); u4((uint32_t)x.d.size()); for (auto d : x.d) u8(d); u4(x.type); u8(x.off); }
    const char zero[32] = {}; auto pad = [&] { const long p = ftell(o) % 32; if (p) fwrite(zero, 1, 32 - p, o); }; pad(); Mat8 q; std::vector<int8_t> b; int said = -1;
    for (auto &x : e) { const int part = (int)(100 * x.off / off); if (part != said) { printf("%3d %%\r", said = part); fflush(stdout); }
        if (x.type == 24) { q.reduce(m.get(x.n, x.size).data(), (int)x.d[1], (int)x.d[0], nullptr, b); fwrite(b.data(), 1, b.size(), o); } else if (x.from != x.n) fwrite(q.scale.data(), 4, q.scale.size(), o); else { b = m.raw(x.n, 0); fwrite(b.data(), 1, b.size(), o); } pad(); }
    if (ferror(o) || fclose(o)) die("could not write the whole file");
}

// ---------------------------------------------------------------- the model
constexpr int HEADS = 8, DH = 64, IN = HEADS * DH, FFT = 2048, BINS = FFT / 2 + 1, FEAT = BINS * 4;
static bool USE8 = false; static int NT = 4; static std::string PART = "qoifab"; // which weights are 8-bit with -8
static bool STAT = false; // time the parts
static bool e8(char c) { return USE8 && PART.find(c) != std::string::npos; }

struct Weight { // a weight matrix, in the form in use
    Mat f; Mat8 q; bool eight = false; std::vector<float> *rec = nullptr;
    void set(const std::vector<float> &v, int m, int k, bool e, const float *act = nullptr) { eight = e; if (e) q.rows(v.data(), m, k, act); else f.rows(v.data(), k, m, k); }
    void load(Gguf &m, const std::string &n, int M, int K, bool e, const float *act = nullptr) { if (m.bytes(n)) { eight = true; q.scale = m.get(n + ".scale", M); q.pack(m.raw(n, (size_t)M * K).data(), M, K); } else set(m.get(n, (size_t)M * K), M, K, e, act); }
    void mul(int N, const float *X, size_t xs, float *D, size_t ds, Buf &t) const {
        if (rec) { static std::mutex mu; std::lock_guard<std::mutex> l(mu); for (int i = 0; i < N; i++) for (size_t j = 0; j < rec->size(); j++) (*rec)[j] = std::max((*rec)[j], fabsf(X[i * xs + j])); }
        if (eight) US->gemm(q, N, X, xs, D, ds, t); else gemm(f, N, X, xs, D, ds, t); }
};
static bool CAL = false; static std::map<std::string, std::vector<float>> ACT; // the largest value seen at each input of each matrix
enum { P_NORM, P_QKV, P_ATT, P_OUT, P_IN, P_GELU, P_FF, P_N }; static const char *const part_name[] = {"norm, gates, turning", "weights: qkv", "attention", "weights: out", "weights: ff in", "gelu", "weights: ff out"}; static double spent[P_N];
static double cpu() { timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
struct Part { double t = STAT ? cpu() : 0, *d; explicit Part(double *p) : d(p) {} void to(int p) { if (!STAT) return; const double n = cpu(); d[p] += n - t; t = n; } };
struct Rope { std::vector<float> c, s; explicit Rope(int S) : c(S * DH / 2), s(S * DH / 2) { for (int t = 0; t < S; t++) for (int i = 0; i < DH / 2; i++) { const double a = t * pow(10000., -2. * i / DH); c[t * DH / 2 + i] = (float)cos(a); s[t * DH / 2 + i] = (float)sin(a); } } };
struct Work { Buf x, n, qkv, gate, o, y, h, s, tmp, tile; Mat K, V; Att8 a8; double part[P_N] = {}; };
static void turn(float *r, const float *co, const float *si) { // the rotary position of one vector of 64
    for (int k = 0; k < DH; k += 8) { const f4 p = ld(r + k), q = ld(r + k + 4), a = __builtin_shufflevector(p, q, 0, 2, 4, 6), b = __builtin_shufflevector(p, q, 1, 3, 5, 7), C = ld(co + k / 2), D = ld(si + k / 2), u = a * C - b * D, v = b * C + a * D;
        st(r + k, __builtin_shufflevector(u, v, 0, 4, 1, 5)); st(r + k + 4, __builtin_shufflevector(u, v, 2, 6, 3, 7)); }
}

static void threads(const std::function<void(int)> &f) { // the One+ keeps cores 2 and 3 for itself unless a thread asks for one
    auto g = [&f](int i) {
#if defined(__linux__) && defined(__arm__)
        cpu_set_t c; CPU_ZERO(&c); CPU_SET(i % 4, &c); sched_setaffinity(0, sizeof c, &c);
#endif
        f(i); };
    std::vector<std::thread> v; for (int i = 0; i < NT; i++) v.emplace_back(g, i); for (auto &t : v) t.join();
}

// ---------------------------------------------------------------- short-time Fourier transform
typedef std::complex<float> cf;
struct Fft { std::vector<cf> w; std::vector<int> r; float win[FFT];
    Fft() : w(FFT / 2), r(FFT) { for (int i = 0; i < FFT / 2; i++) w[i] = cf((float)cos(-2 * M_PI * i / FFT), (float)sin(-2 * M_PI * i / FFT)); for (int i = 0, b = 11; i < FFT; i++) { int v = 0; for (int j = 0; j < b; j++) v |= ((i >> j) & 1) << (b - 1 - j); r[i] = v; } for (int i = 0; i < FFT; i++) win[i] = (float)(.5 - .5 * cos(2 * M_PI * i / FFT)); }
    void run(cf *d, bool inv) const { for (int i = 0; i < FFT; i++) if (i < r[i]) std::swap(d[i], d[r[i]]);
        for (int len = 2; len <= FFT; len <<= 1) { const int h = len / 2, s = FFT / len; for (int i = 0; i < FFT; i += len) for (int j = 0; j < h; j++) { const cf q = w[j * s], z = d[i + j + h]; const float wi = inv ? -q.imag() : q.imag(); const cf t(z.real() * q.real() - z.imag() * wi, z.real() * wi + z.imag() * q.real()), u = d[i + j]; d[i + j] = u + t; d[i + j + h] = u - t; } } }
};
static const Fft fft;
// ---------------------------------------------------------------- WAV files
struct WavIn { // 44.1 kHz, read piece by piece as interleaved stereo
    FILE *f; int ty = 0, ch = 0, by = 0; int64_t data = 0; int n = 0;
    explicit WavIn(const char *path) : f(fopen(path, "rb")) {
        if (!f) die(std::string("can't open ") + path);
        char id[12]; if (fread(id, 1, 12, f) != 12 || memcmp(id, "RIFF", 4) || memcmp(id + 8, "WAVE", 4)) die("not a WAV file");
        fseeko(f, 0, SEEK_END); const int64_t size = ftello(f); uint8_t fm[40] = {}; int64_t len = -1;
        for (int64_t at = 12; at + 8 <= size;) {
            char c[4]; uint32_t k; if (fseeko(f, at, SEEK_SET) || fread(c, 1, 4, f) != 4 || fread(&k, 4, 1, f) != 1) break;
            if (!memcmp(c, "fmt ", 4)) { const uint32_t m = std::min<uint32_t>(k, 40); if (fread(fm, 1, m, f) != m) die("damaged WAV file"); }
            else if (!memcmp(c, "data", 4)) { data = at + 8; len = std::min<int64_t>(k, size - data); break; }
            at += 8 + (int64_t)k + (k & 1); }
        ty = fm[0] | fm[1] << 8; if (ty == 0xfffe) ty = fm[24] | fm[25] << 8;
        ch = fm[2] | fm[3] << 8; const int sr = fm[4] | fm[5] << 8 | fm[6] << 16, bits = fm[14] | fm[15] << 8; by = bits / 8;
        const bool ok = ty == 1 ? bits == 16 || bits == 24 || bits == 32 : ty == 3 && bits == 32;
        if (!ok || sr != 44100 || ch < 1 || ch > 2) die("needs a 44.1 kHz WAV, 16, 24 or 32 bits, mono or stereo");
        if (len < 0) die("no audio in the WAV file");
        const int64_t c = len / (by * ch); if (c > 1 << 28) die("the sample is too long"); n = (int)c;
    }
    void get(int from, int c, float *o) {
        std::vector<uint8_t> d((size_t)c * ch * by);
        if (fseeko(f, data + (int64_t)from * ch * by, SEEK_SET) || fread(d.data(), 1, d.size(), f) != d.size()) die("can't read the sample");
        for (int i = 0; i < c; i++) for (int e = 0; e < 2; e++) {
            const uint8_t *p = &d[((size_t)i * ch + std::min(e, ch - 1)) * by]; float v;
            if (ty == 3) memcpy(&v, p, 4); else { int32_t x = 0; for (int b = 0; b < by; b++) x |= (int32_t)((uint32_t)p[b] << (32 - by * 8 + 8 * b)); v = x * (1.f / 2147483648.f); }
            o[2 * i + e] = v; }
    }
};
struct WavOut { // 32-bit float stereo of a known length, written as it is made
    FILE *f; std::string path;
    WavOut(const std::string &p, size_t n) : f(fopen(p.c_str(), "wb")), path(p) {
        if (!f) die("can't write " + path);
        const uint32_t b = (uint32_t)(n * 8); auto u4 = [&](uint32_t v) { fwrite(&v, 4, 1, f); }; auto u2 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
        fwrite("RIFF", 1, 4, f); u4(36 + b); fwrite("WAVEfmt ", 1, 8, f); u4(16); u2(3); u2(2); u4(44100); u4(44100 * 8); u2(8); u2(32); fwrite("data", 1, 4, f); u4(b); }
    void put(const float *a, size_t n) { if (fwrite(a, 8, n, f) != n) die("can't write the stems: the drive is full or gone"); }
    void close() { if (fflush(f) || ferror(f) || fclose(f)) die("can't write the stems: the drive is full or gone"); }
};

#ifdef __linux__
static int hottest() { int m = 0; for (int i = 0; i < 6; i++) { char p[80]; snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/temp", i); if (FILE *f = fopen(p, "r")) { int t; if (fscanf(f, "%d", &t) == 1) m = std::max(m, t / 1000); fclose(f); } } return m; }
static int mem_free() { int kb = 1 << 30; if (FILE *f = fopen("/proc/meminfo", "r")) { char l[128]; while (fgets(l, sizeof l, f)) if (sscanf(l, "MemAvailable: %d", &kb) == 1) break; fclose(f); } return kb / 1024; }
static void guard() { // stops by itself before the machine gets too hot or runs out of memory
    setpriority(PRIO_PROCESS, 0, 10);
    std::thread([] { for (;; sleep(1)) { const int t = hottest(), m = mem_free();
        if (t >= 90) { fprintf(stderr, "\nthe processor is too hot (%d C)\n", t); _exit(3); }
        if (m < 200) { fprintf(stderr, "\nmemory is running out (%d MB free)\n", m); _exit(3); } } }).detach();
}
static void state() { rusage r; getrusage(RUSAGE_SELF, &r); printf("  %d C, %d MB of memory free, this program used %ld MB at most, %.0f s of processor time\n", hottest(), mem_free(), r.ru_maxrss / 1024, (double)(r.ru_utime.tv_sec + r.ru_stime.tv_sec)); }
#else
static void guard() {}
static void state() {}
#endif

static void pick(bool say) { // the fastest kernel on this machine
    Mat8 A; std::vector<int8_t> z(64 * 256); for (size_t i = 0; i < z.size(); i++) z[i] = (int8_t)(i % 100 - 50); A.scale.assign(64, 1e-4f); A.pack(z.data(), 64, 256); Buf q(2048), d(2048); memset(q.p, 1, 8192); const std::vector<float> sc(32, 1.f); int best = 0; double bt = 1e9;
    for (int k = 0; k < (int)(sizeof kerns / sizeof *kerns); k++) { double t = 1e9; for (int n = 0; n < 5; n++) { const double b = cpu(); for (int m = 0; m < 6; m++) kerns[k].mul(A, 0, 64, 32, (const int8_t *)q.p, sc.data(), d.p, 64); t = std::min(t, cpu() - b); }
        if (say) printf("kernel %-8s %.2f billion multiply-adds a second\n", kerns[k].name, 6. * 64 * 256 * 32 / std::max(t, 1e-9) * 1e-9); if (t < bt) bt = t, best = k; }
    US = &kerns[best];
}
// where the parts start; the last one ends with the sample
static int CHUNK = 176400; constexpr int FADE = 14336; // a part is 4 or 8 seconds long
static std::vector<int> places(int n) { std::vector<int> at{0}; while (at.back() + CHUNK < n) at.push_back(std::min(at.back() + CHUNK - FADE, n - CHUNK)); return at; }
struct Options { std::string in, to, only, calf; bool dump = false, plain = false; };

// One copy of the network for each family of models and width in use; the number of layers and stems and the hop come from the file.
#define FAMILY(name, kind, bands, dim) namespace name { constexpr char KIND[] = kind; constexpr int BANDS = bands, DIM = dim;
FAMILY(bs256, "bs_roformer.", 62, 256) // BS-RoFormer SW and Vocals
#include "model.h"
}
FAMILY(bs384, "bs_roformer.", 62, 384) // De-Reverb, Male-Female, ViperX 1053
#include "model.h"
}
FAMILY(bs512, "bs_roformer.", 62, 512) // BS Vocals
#include "model.h"
}
// The bands of these overlap; what they say about the same frequency is averaged.
FAMILY(mel256, "mel_band_roformer.", 60, 256) // De-Reverb-Echo
#include "model.h"
}
FAMILY(mel384, "mel_band_roformer.", 60, 384) // Mel-Band Kim, Karaoke, Denoise, Crowd
#include "model.h"
}
static void run(Gguf &file, const Options &o) {
#define TRY(name) if (file.kv.count(std::string(name::KIND) + "dim") && file.kv[std::string(name::KIND) + "dim"] == name::DIM) return name::split(file, o)
    TRY(bs256); TRY(bs384); TRY(bs512); TRY(mel256); TRY(mel384); die("this program can't run a model of this kind");
}

int main(int c, char **v) {
    if (c == 4 && !strcmp(v[1], "-make")) { Gguf m(v[2]); make8(m, v[3]); return 0; }
    if (c < 4) die("stems <model.gguf> <in.wav> <out.wav> --chunk-size 176400 --overlap 1");
    Options o; o.in = v[2]; o.to = v[3];
    for (int i = 4; i < c; i++) { const std::string a = v[i]; const bool more = i + 1 < c;
        if (a == "--chunk-size" && more) { CHUNK = atoi(v[++i]); o.plain = true; }
        else if (a == "--overlap" && more) { if (atoi(v[++i]) != 1) die("the overlap must be 1"); o.plain = true; }
        else if (a == "-8") USE8 = true; else if (a == "-dump") o.dump = true;
        else if (a == "-p" && more) PART = v[++i]; else if (a == "-a" && more) ALPHA = (float)atof(v[++i]);
        else if ((a == "-cal" || a == "-c") && more) { CAL |= a == "-cal"; o.calf = v[++i]; }
        else if (a == "-t" && more) NT = atoi(v[++i]); else if (a == "-l" && more) CHUNK = atoi(v[++i]); else if (a == "-s" && more) o.only = v[++i]; else die("unknown option " + a); }
    if (const char *e = getenv("BSR_THREADS")) if (o.plain) NT = atoi(e);
    if (const char *e = getenv("BSR_STEMS")) if (o.plain) o.only = e; // only these, by number: "0,3"; the others take time too
    if (const char *e = getenv("BSR_XFADE")) if (o.plain && atoi(e) != FADE) die("the crossfade must be 14336 samples long");
    if (CHUNK != 176400 && CHUNK != 352800) die("the parts must be 176400 or 352800 samples long");
    if (NT < 1 || NT > 64) die("needs 1 to 64 threads");
    guard();
    Gguf file(v[1]);
    run(file, o);
    return 0;
}
