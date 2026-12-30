// 8-bit matrix kernels for the Cortex-A17: 4 weight rows x 2 inputs.
// The weights are packed so that four products always fit one 16-bit lane (see Mat8::reduce), so the costly widening add runs once per four
// multiplies.  d0[row] = sum * ws[row] * sc[0] for input x0, d1[row] = sum * ws[row] * sc[1] for x1.
// Layout of a panel of 4 rows: 8 values of row 0, 8 of row 1, 32 values long, then rows 2 and 3. A stage is 8 values of 2 rows.
#pragma once
#include <cstdint>
#include <cstring>
#define INL static inline __attribute__((always_inline))
#if defined(__ARM_NEON) && defined(__arm__)
#define KZERO "vmov.i32 q8, #0\n vmov.i32 q9, #0\n vmov.i32 q10, #0\n vmov.i32 q11, #0\n vmov.i32 q12, #0\n vmov.i32 q13, #0\n vmov.i32 q14, #0\n vmov.i32 q15, #0\n"
#define LA(r, n, at) "vldr " r ", [%[a], #16*(" #n ")+" #at "]\n"
#define LX(r, x, n) "vldr " r ", [%[" x "], #(((" #n ")>>3)*32)+(((" #n ")&3)*8)]\n"
#define NOL(r, ...) ""
// Loads run two stages ahead: a value takes some 6 cycles to arrive, and each register is filled again right after its last use.
#define ST(M, X, Y, A, B, n, la, lx) M " q4, " A ", " X "\n" M " q5, " A ", " Y "\n" la(A, n+2, 0) M " q6, " B ", " X "\n" lx(X, "x0", n+2) M " q7, " B ", " Y "\n" lx(Y, "x1", n+2) la(B, n+2, 8)
#define SE(M, n, la, lx) ST(M, "d0", "d1", "d2", "d3", n, la, lx)
#define SO(M, n, la, lx) ST(M, "d4", "d5", "d6", "d7", n, la, lx)
#define FIRST LA("d2", 0, 0) LX("d0", "x0", 0) LX("d1", "x1", 0) LA("d3", 0, 8) LA("d6", 1, 0) LX("d4", "x0", 1) LX("d5", "x1", 1) LA("d7", 1, 8)
#define PADAL(P, a, b, c, d) P " " a ", q4\n" P " " b ", q5\n" P " " c ", q6\n" P " " d ", q7\n"
#define LOW "q8", "q9", "q10", "q11"
#define HIGH "q12", "q13", "q14", "q15"
#define PAD(P, ...) PADAL(P, __VA_ARGS__)
// one group of four stages; la, lx: how to load for the group after it
#define GR(P, Q, n, la, lx) SE("vmull.s8", n, LA, LX) SO("vmlal.s8", n+1, LA, LX) SE("vmlal.s8", n+2, la, lx) SO("vmlal.s8", n+3, la, lx) PAD(P, Q)
#define K32(P, n) GR(P, LOW, n, LA, LX) GR(P, HIGH, n+4, LA, LX)
#define K32E(P, n) GR(P, LOW, n, LA, LX) GR(P, HIGH, n+4, NOL, NOL)
// the same with each wide add of a group in front of the multiply that needs its register next
#define WS(P, X, Y, A, B, n, a, b, c, d) P " " a ", q4\n vmull.s8 q4, " A ", " X "\n" P " " b ", q5\n vmull.s8 q5, " A ", " Y "\n" LA(A, n+2, 0) P " " c ", q6\n vmull.s8 q6, " B ", " X "\n" LX(X, "x0", n+2) P " " d ", q7\n vmull.s8 q7, " B ", " Y "\n" LX(Y, "x1", n+2) LA(B, n+2, 8)
#define WSX(...) WS(__VA_ARGS__)
#define WR(P, Q, n, la, lx) WSX(P, "d0", "d1", "d2", "d3", n, Q) SO("vmlal.s8", n+1, LA, LX) SE("vmlal.s8", n+2, la, lx) SO("vmlal.s8", n+3, la, lx)
#define W32(P, P2, n) WR(P, HIGH, n, LA, LX) WR(P2, LOW, n+4, LA, LX)
#define W32E(P, P2, n) WR(P, HIGH, n, LA, LX) WR(P2, LOW, n+4, NOL, NOL)
#define W32F(n) SE("vmull.s8", n, LA, LX) SO("vmlal.s8", n+1, LA, LX) SE("vmlal.s8", n+2, LA, LX) SO("vmlal.s8", n+3, LA, LX) WR("vpaddl.s16", LOW, n+4, LA, LX)
// q8..q15 = row 0 input 0, row 0 input 1, row 1 input 0 ... -> input 0's four rows, then input 1's, as floats
#define KEND "vpadd.i32 d0, d16, d17\n vpadd.i32 d1, d20, d21\n vpadd.i32 d2, d24, d25\n vpadd.i32 d3, d28, d29\n vpadd.i32 d4, d18, d19\n vpadd.i32 d5, d22, d23\n vpadd.i32 d6, d26, d27\n vpadd.i32 d7, d30, d31\n" \
             "vldr d8, [%[ws]]\n vldr d9, [%[ws], #8]\n vldr d10, [%[sc]]\n vpadd.i32 d0, d0, d1\n vpadd.i32 d1, d2, d3\n vpadd.i32 d2, d4, d5\n vpadd.i32 d3, d6, d7\n" \
             "vmul.f32 q6, q4, d10[0]\n vmul.f32 q7, q4, d10[1]\n vcvt.f32.s32 q0, q0\n vcvt.f32.s32 q1, q1\n vmul.f32 q0, q0, q6\n vmul.f32 q1, q1, q7\n vst1.32 {d0-d1}, [%[o0]]\n vst1.32 {d2-d3}, [%[o1]]\n"
#define KIN [ws] "r"(ws), [sc] "r"(sc), [o0] "r"(d0), [o1] "r"(d1)
#define KCL "cc", "memory", "q0", "q1", "q2", "q3", "q4", "q5", "q6", "q7", "q8", "q9", "q10", "q11", "q12", "q13", "q14", "q15"
#define KARG int n, const int8_t *a, const int8_t *x0, const int8_t *x1, const float *ws, const float *sc, float *d0, float *d1
#define NEXT(k) "add %[a], %[a], #" #k "*128\n add %[x0], %[x0], #" #k "*32\n add %[x1], %[x1], #" #k "*32\n"
template <int V> INL void kern256(KARG) { // 256 values, in one straight run
    (void)n;
    if (V) asm volatile(FIRST W32F(0) W32("vpaddl.s16", "vpadal.s16", 8) W32("vpadal.s16", "vpadal.s16", 16) W32("vpadal.s16", "vpadal.s16", 24) W32("vpadal.s16", "vpadal.s16", 32) W32("vpadal.s16", "vpadal.s16", 40) W32("vpadal.s16", "vpadal.s16", 48) W32E("vpadal.s16", "vpadal.s16", 56) PAD("vpadal.s16", HIGH) KEND
        :: [a] "r"(a), [x0] "r"(x0), [x1] "r"(x1), KIN : KCL);
    else asm volatile(FIRST K32("vpaddl.s16", 0) K32("vpadal.s16", 8) K32("vpadal.s16", 16) K32("vpadal.s16", 24) K32("vpadal.s16", 32) K32("vpadal.s16", 40) K32("vpadal.s16", 48) K32E("vpadal.s16", 56) KEND
        :: [a] "r"(a), [x0] "r"(x0), [x1] "r"(x1), KIN : KCL);
}
template <int V> INL void kern128(KARG) { // n times 128 values, n at least 2
    n--;
    if (V) asm volatile(KZERO "vmov.i32 q4, #0\n vmov.i32 q5, #0\n vmov.i32 q6, #0\n vmov.i32 q7, #0\n" FIRST "1:\n" W32("vpadal.s16", "vpadal.s16", 0) W32("vpadal.s16", "vpadal.s16", 8) W32("vpadal.s16", "vpadal.s16", 16) "subs %[n], %[n], #1\n" W32("vpadal.s16", "vpadal.s16", 24) NEXT(4) "bne 1b\n"
        W32("vpadal.s16", "vpadal.s16", 0) W32("vpadal.s16", "vpadal.s16", 8) W32("vpadal.s16", "vpadal.s16", 16) W32E("vpadal.s16", "vpadal.s16", 24) PAD("vpadal.s16", HIGH) KEND
        : [n] "+r"(n), [a] "+r"(a), [x0] "+r"(x0), [x1] "+r"(x1) : KIN : KCL);
    else asm volatile(KZERO FIRST "1:\n" K32("vpadal.s16", 0) K32("vpadal.s16", 8) K32("vpadal.s16", 16) "subs %[n], %[n], #1\n" K32("vpadal.s16", 24) NEXT(4) "bne 1b\n"
        K32("vpadal.s16", 0) K32("vpadal.s16", 8) K32("vpadal.s16", 16) K32E("vpadal.s16", 24) KEND
        : [n] "+r"(n), [a] "+r"(a), [x0] "+r"(x0), [x1] "+r"(x1) : KIN : KCL);
}
template <int V> INL void kern32(KARG) { // n times 32 values
    n--;
    if (V) asm volatile(KZERO "vmov.i32 q4, #0\n vmov.i32 q5, #0\n vmov.i32 q6, #0\n vmov.i32 q7, #0\n cmp %[n], #0\n" FIRST "beq 2f\n 1:\n" W32("vpadal.s16", "vpadal.s16", 0) "subs %[n], %[n], #1\n" NEXT(1) "bne 1b\n 2:\n" W32E("vpadal.s16", "vpadal.s16", 0) PAD("vpadal.s16", HIGH) KEND
        : [n] "+r"(n), [a] "+r"(a), [x0] "+r"(x0), [x1] "+r"(x1) : KIN : KCL);
    else asm volatile(KZERO "cmp %[n], #0\n" FIRST "beq 2f\n 1:\n" K32("vpadal.s16", 0) "subs %[n], %[n], #1\n" NEXT(1) "bne 1b\n 2:\n" K32E("vpadal.s16", 0) KEND
        : [n] "+r"(n), [a] "+r"(a), [x0] "+r"(x0), [x1] "+r"(x1) : KIN : KCL);
}
template <int V> INL void kern(int k, const int8_t *a, const int8_t *x0, const int8_t *x1, const float *ws, const float *sc, float *d0, float *d1) { // k: how many values, a multiple of 32
    if (k == 256) kern256<V>(1, a, x0, x1, ws, sc, d0, d1); else if (k >= 256 && k % 128 == 0) kern128<V>(k / 128, a, x0, x1, ws, sc, d0, d1); else kern32<V>(k / 32, a, x0, x1, ws, sc, d0, d1);
}
// Scores: 8 keys x 2 queries of 64 values. The keys lie across the registers, two values of each key side by side, and a query's pairs are
// repeated four times, so that nothing has to be added up across a register at the end. x, y: 8 scores each.
INL void score8(const int8_t *a, const int8_t *x0, const int8_t *x1, int32_t *x, int32_t *y) {
#define SL(r, x, n) "vldr " r ", [%[" x "], #8*(" #n ")]\n"
#define SM(M, K0, K1, A, B, n, N0, N1, NA, NB, la, lx) M " q12, " K0 ", " A "\n" la(N0, n+2, 0) M " q13, " K1 ", " A "\n" lx(NA, "x0", n+2) M " q14, " K0 ", " B "\n" lx(NB, "x1", n+2) M " q15, " K1 ", " B "\n" la(N1, n+2, 8)
#define S0(M, n, la, lx) SM(M, "d0", "d1", "d2", "d3", n, "d8", "d9", "d10", "d11", la, lx)
#define S1(M, n, la, lx) SM(M, "d4", "d5", "d6", "d7", n, "d12", "d13", "d14", "d15", la, lx)
#define S2(M, n, la, lx) SM(M, "d8", "d9", "d10", "d11", n, "d0", "d1", "d2", "d3", la, lx)
#define S3(M, n, la, lx) SM(M, "d12", "d13", "d14", "d15", n, "d4", "d5", "d6", "d7", la, lx)
#define SG(P, n, la, lx) S0("vmull.s8", n, LA, SL) S1("vmlal.s8", n+1, LA, SL) S2("vmlal.s8", n+2, la, lx) S3("vmlal.s8", n+3, la, lx) P " q8, q12\n" P " q9, q13\n" P " q10, q14\n" P " q11, q15\n"
    asm volatile(LA("d0", 0, 0) SL("d2", "x0", 0) SL("d3", "x1", 0) LA("d1", 0, 8) LA("d4", 1, 0) SL("d6", "x0", 1) SL("d7", "x1", 1) LA("d5", 1, 8)
        SG("vpaddl.s16", 0, LA, SL) SG("vpadal.s16", 4, LA, SL) SG("vpadal.s16", 8, LA, SL) SG("vpadal.s16", 12, LA, SL) SG("vpadal.s16", 16, LA, SL) SG("vpadal.s16", 20, LA, SL) SG("vpadal.s16", 24, LA, SL) SG("vpadal.s16", 28, NOL, NOL)
        "vst1.32 {d16-d19}, [%[o]]\n vst1.32 {d20-d23}, [%[p]]\n" :: [a] "r"(a), [x0] "r"(x0), [x1] "r"(x1), [o] "r"(x), [p] "r"(y) : KCL);
}
#else
#include <immintrin.h>
INL __m256i wide(const int8_t *p) { return _mm256_cvtepi8_epi16(_mm_loadu_si128((const __m128i *)p)); }
template <int V> INL void kern(int n, const int8_t *a, const int8_t *x0, const int8_t *x1, const float *ws, const float *sc, float *d0, float *d1) {
    __m256i c[4][2]; for (auto &j : c) for (auto &v : j) v = _mm256_setzero_si256();
    for (int k = 0; k < n / 8; k++) { const int8_t *b = a + (k / 4) * 128 + (k % 4) * 16; auto two = [](const int8_t *p) { return _mm256_broadcastsi128_si256(_mm_cvtepi8_epi16(_mm_loadl_epi64((const __m128i *)p))); }; const __m256i u = two(x0 + k * 8), v = two(x1 + k * 8);
        for (int h = 0; h < 2; h++) { const __m256i q = wide(b + h * 64); c[h][0] = _mm256_add_epi32(c[h][0], _mm256_madd_epi16(q, u)); c[h][1] = _mm256_add_epi32(c[h][1], _mm256_madd_epi16(q, v)); } }
    for (int h = 0; h < 2; h++) for (int i = 0; i < 2; i++) { alignas(32) int32_t t[8]; _mm256_store_si256((__m256i *)t, c[h][i]); for (int r = 0; r < 2; r++) (i ? d1 : d0)[h * 2 + r] = (float)(t[r * 4] + t[r * 4 + 1] + t[r * 4 + 2] + t[r * 4 + 3]) * (ws[h * 2 + r] * sc[i]); }
}
INL void score8(const int8_t *a, const int8_t *x0, const int8_t *x1, int32_t *x, int32_t *y) {
    __m256i s = _mm256_setzero_si256(), t = s; for (int p = 0; p < 32; p++) { const __m256i k = wide(a + p * 16); s = _mm256_add_epi32(s, _mm256_madd_epi16(k, _mm256_set1_epi32((uint16_t)(int16_t)x0[p * 8] | (int32_t)x0[p * 8 + 1] * 65536))); t = _mm256_add_epi32(t, _mm256_madd_epi16(k, _mm256_set1_epi32((uint16_t)(int16_t)x1[p * 8] | (int32_t)x1[p * 8 + 1] * 65536))); }
    _mm256_storeu_si256((__m256i *)x, s); _mm256_storeu_si256((__m256i *)y, t);
}
#endif
// where value k of row r (0..3) goes in a packed panel of 4 rows
static inline size_t slot(int r, int k) { return (size_t)(k / 32) * 128 + (r / 2) * 64 + (k % 32 / 8) * 16 + (r & 1) * 8 + k % 8; }
// 8 keys of 64 bytes each -> their pairs side by side, 32 rows of 16 bytes
static void turn_keys(const int8_t *k, int8_t *o) {
#if defined(__ARM_NEON)
    for (int j = 0; j < 64; j += 16) { int16x8_t r[8]; for (int i = 0; i < 8; i++) r[i] = vreinterpretq_s16_s8(vld1q_s8(k + i * 64 + j)); const int16x8x2_t a = vzipq_s16(r[0], r[4]), b = vzipq_s16(r[1], r[5]), c = vzipq_s16(r[2], r[6]), d = vzipq_s16(r[3], r[7]);
        for (int h = 0; h < 2; h++) { const int16x8x4_t z = {{a.val[h], b.val[h], c.val[h], d.val[h]}}; vst4q_s16((int16_t *)(o + j * 8 + h * 64), z); } }
#else
    for (int p = 0; p < 32; p++) for (int i = 0; i < 8; i++) memcpy(o + p * 16 + i * 2, k + i * 64 + p * 2, 2);
#endif
}
static void repeat_pairs(const int8_t *q, int8_t *o) { // 64 bytes -> 256
#if defined(__ARM_NEON)
    for (int p = 0; p < 32; p += 4) { const int16x4_t v = vreinterpret_s16_s8(vld1_s8(q + p * 2)); int16_t *d = (int16_t *)(o + p * 8); vst1q_s16(d, vcombine_s16(vdup_lane_s16(v, 0), vdup_lane_s16(v, 1))); vst1q_s16(d + 8, vcombine_s16(vdup_lane_s16(v, 2), vdup_lane_s16(v, 3))); }
#else
    for (int p = 0; p < 32; p++) for (int i = 0; i < 4; i++) memcpy(o + p * 8 + i * 2, q + p * 2, 2);
#endif
}
