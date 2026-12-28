#ifndef CCVM_FX_H
#define CCVM_FX_H

#include <stdint.h>

/* Q16.16 signed fixed-point helpers shared by the VM and builder. */
typedef int32_t ccvm_fx_t;

#define CCVM_FX_FRAC_BITS 16
#define CCVM_FX_ONE       ((ccvm_fx_t)65536)
#define CCVM_FX_MAX       ((ccvm_fx_t)0x7FFFFFFF)
#define CCVM_FX_MIN       ((ccvm_fx_t)(-0x7FFFFFFF - 1))

static inline ccvm_fx_t ccvm_fx_sat(int64_t v) {
    if (v > (int64_t)CCVM_FX_MAX) return CCVM_FX_MAX;
    if (v < (int64_t)CCVM_FX_MIN) return CCVM_FX_MIN;
    return (ccvm_fx_t)v;
}

static inline ccvm_fx_t ccvm_fx_from_int(int32_t v) {
    return ccvm_fx_sat((int64_t)v * (int64_t)CCVM_FX_ONE);
}

static inline int32_t ccvm_fx_to_int(ccvm_fx_t v) {
    return v / CCVM_FX_ONE;
}

static inline ccvm_fx_t ccvm_fx_from_u32(uint32_t v) {
    if (v > 32767u) return CCVM_FX_MAX;
    return (ccvm_fx_t)(v << CCVM_FX_FRAC_BITS);
}

static inline uint32_t ccvm_fx_to_u32(ccvm_fx_t v) {
    if (v <= 0) return 0;
    return (uint32_t)(v / CCVM_FX_ONE);
}

static inline ccvm_fx_t ccvm_fx_add(ccvm_fx_t a, ccvm_fx_t b) {
    return ccvm_fx_sat((int64_t)a + (int64_t)b);
}

static inline ccvm_fx_t ccvm_fx_sub(ccvm_fx_t a, ccvm_fx_t b) {
    return ccvm_fx_sat((int64_t)a - (int64_t)b);
}

static inline ccvm_fx_t ccvm_fx_neg(ccvm_fx_t a) {
    if (a == CCVM_FX_MIN) return CCVM_FX_MAX;
    return -a;
}

static inline ccvm_fx_t ccvm_fx_abs(ccvm_fx_t a) {
    return a < 0 ? ccvm_fx_neg(a) : a;
}

static inline ccvm_fx_t ccvm_fx_mul(ccvm_fx_t a, ccvm_fx_t b) {
    int64_t p = (int64_t)a * (int64_t)b;
    return ccvm_fx_sat(p / CCVM_FX_ONE);
}

static inline ccvm_fx_t ccvm_fx_div(ccvm_fx_t a, ccvm_fx_t b) {
    if (b == 0) return 0;
    return ccvm_fx_sat(((int64_t)a * (int64_t)CCVM_FX_ONE) / (int64_t)b);
}

static inline int64_t ccvm_round_rshift64(int64_t v, uint32_t shift) {
    if (shift == 0) return v;
    if (shift >= 63) return v < 0 ? -1 : 0;
    int64_t half = (int64_t)1 << (shift - 1);
    if (v >= 0) return (v + half) >> shift;
    return -(((-v) + half) >> shift);
}

static inline ccvm_fx_t ccvm_fx_shl_sat(ccvm_fx_t v, uint32_t bits) {
    if (bits >= 31) return v == 0 ? 0 : (v < 0 ? CCVM_FX_MIN : CCVM_FX_MAX);
    return ccvm_fx_sat((int64_t)v * ((int64_t)1 << bits));
}

static inline ccvm_fx_t ccvm_fx_shr_round(ccvm_fx_t v, uint32_t bits) {
    if (bits >= 31) return v < 0 ? -1 : 0;
    return (ccvm_fx_t)ccvm_round_rshift64((int64_t)v, bits);
}

static inline ccvm_fx_t ccvm_fx_mul_shift(ccvm_fx_t a, ccvm_fx_t b, uint32_t shift) {
    int64_t p = (int64_t)a * (int64_t)b;
    if (shift >= 63) return p == 0 ? 0 : (p < 0 ? CCVM_FX_MIN : CCVM_FX_MAX);
    return ccvm_fx_sat(ccvm_round_rshift64(p, shift));
}

static inline ccvm_fx_t ccvm_fx_div_shift(ccvm_fx_t a, ccvm_fx_t b, uint32_t shift) {
    if (b == 0) return 0;
    if (a == 0) return 0;
    if (shift >= 32) return ((a > 0) == (b > 0)) ? CCVM_FX_MAX : CCVM_FX_MIN;
    int64_t num = (int64_t)a * ((int64_t)1 << shift);
    return ccvm_fx_sat(num / (int64_t)b);
}

static inline ccvm_fx_t ccvm_fx_min(ccvm_fx_t a, ccvm_fx_t b) { return a < b ? a : b; }
static inline ccvm_fx_t ccvm_fx_max(ccvm_fx_t a, ccvm_fx_t b) { return a > b ? a : b; }

static inline ccvm_fx_t ccvm_fx_clamp(ccvm_fx_t x, ccvm_fx_t lo, ccvm_fx_t hi) {
    if (x < lo) x = lo;
    if (x > hi) x = hi;
    return x;
}

static const ccvm_fx_t ccvm_fx_exp_neg_int[12] = {
    65536, 24109, 8868, 3262, 1200, 441, 162, 60, 22, 8, 3, 1
};

/* Fixed-point exp(-x) for x >= 0 in Q16.16 (integer part table + 8-term series). */
static inline ccvm_fx_t ccvm_fx_exp_neg(ccvm_fx_t x) {
    if (x <= 0) return CCVM_FX_ONE;
    if (x >= 12 * CCVM_FX_ONE) return 0;
    int k = x / CCVM_FX_ONE;
    ccvm_fx_t f = x - (ccvm_fx_t)(k * CCVM_FX_ONE);
    ccvm_fx_t f2 = ccvm_fx_mul(f, f);
    ccvm_fx_t f3 = ccvm_fx_mul(f2, f);
    ccvm_fx_t f4 = ccvm_fx_mul(f3, f);
    ccvm_fx_t f5 = ccvm_fx_mul(f4, f);
    ccvm_fx_t f6 = ccvm_fx_mul(f5, f);
    ccvm_fx_t f7 = ccvm_fx_mul(f6, f);
    ccvm_fx_t f8 = ccvm_fx_mul(f7, f);
    ccvm_fx_t q = CCVM_FX_ONE;
    q = ccvm_fx_sub(q, f);
    q = ccvm_fx_add(q, ccvm_fx_mul(f2, CCVM_FX_ONE / 2));
    q = ccvm_fx_sub(q, ccvm_fx_mul(f3, CCVM_FX_ONE / 6));
    q = ccvm_fx_add(q, ccvm_fx_mul(f4, CCVM_FX_ONE / 24));
    q = ccvm_fx_sub(q, ccvm_fx_mul(f5, CCVM_FX_ONE / 120));
    q = ccvm_fx_add(q, ccvm_fx_mul(f6, CCVM_FX_ONE / 720));
    q = ccvm_fx_sub(q, ccvm_fx_mul(f7, CCVM_FX_ONE / 5040));
    q = ccvm_fx_add(q, ccvm_fx_mul(f8, CCVM_FX_ONE / 40320));
    return ccvm_fx_mul(q, ccvm_fx_exp_neg_int[k]);
}

/* Per-eval LPF coefficient for tau_us over dt_us: 1 - exp(-dt/tau), Q16.16. */
static inline ccvm_fx_t ccvm_fx_lpf_alpha(uint32_t tau_us, uint32_t dt_us) {
    if (tau_us == 0) return CCVM_FX_ONE;
    if (dt_us == 0) return 0;
    uint64_t x = ((uint64_t)dt_us << CCVM_FX_FRAC_BITS) / (uint64_t)tau_us;
    if (x >= (uint64_t)(12 * CCVM_FX_ONE)) return CCVM_FX_ONE;
    ccvm_fx_t ex = ccvm_fx_exp_neg((ccvm_fx_t)x);
    return ccvm_fx_sub(CCVM_FX_ONE, ex);
}

/* Fixed-point rate (per ms) applied over dt_us, returning the delta in Q16.16. */
static inline ccvm_fx_t ccvm_fx_rate_ms(ccvm_fx_t rate_per_ms, uint32_t dt_us) {
    int64_t num = (int64_t)rate_per_ms * (int64_t)dt_us;
    return ccvm_fx_sat(num / 1000);
}

#endif /* CCVM_FX_H */
