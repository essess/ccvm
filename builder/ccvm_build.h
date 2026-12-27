#ifndef CCVM_BUILD_H
#define CCVM_BUILD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "bytecode.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ccvm_builder ccvm_builder_t;

/* Node reference (index of a builder node's output). */
typedef uint32_t ccvm_ref_t;
#define CCVM_REF_NONE 0xFFFFFFFFu

/* Optimization levels (slot reuse is always applied). */
enum {
    CCVM_OPT_O0 = 0, /* no optimizations (slot reuse still applied) */
    CCVM_OPT_O1 = 1, /* O0 + dead code elimination + algebraic/identity simplifications */
    CCVM_OPT_O2 = 2, /* O1 + constant folding + common subexpression elimination */
};

ccvm_builder_t *ccvm_build_new(void);
void ccvm_build_free(ccvm_builder_t *b);
void ccvm_build_set_opt(ccvm_builder_t *b, int level);
int  ccvm_build_get_opt(const ccvm_builder_t *b);

/* Inputs/consts/ops */
ccvm_ref_t ccvm_build_input(ccvm_builder_t *b, uint32_t io_id, uint16_t type);
ccvm_ref_t ccvm_build_const_f32(ccvm_builder_t *b, float value);
ccvm_ref_t ccvm_build_const_i32(ccvm_builder_t *b, int32_t value);
ccvm_ref_t ccvm_build_op1(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a);
ccvm_ref_t ccvm_build_op2(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node);
ccvm_ref_t ccvm_build_op3(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node, ccvm_ref_t c_node);
/* out = in * factor + offset. SCALE keeps its factor and offset in the constant table,
 * so it cannot be built with ccvm_build_op2/op3 (those pass node references). */
ccvm_ref_t ccvm_build_scale(ccvm_builder_t *b, ccvm_ref_t in, float factor, float offset);
/* Stateful helpers (allocate state words automatically). */
ccvm_ref_t ccvm_build_edge_rise(ccvm_builder_t *b, ccvm_ref_t in);
ccvm_ref_t ccvm_build_edge_fall(ccvm_builder_t *b, ccvm_ref_t in);
ccvm_ref_t ccvm_build_delay_on(ccvm_builder_t *b, ccvm_ref_t in, float delay_ms);
ccvm_ref_t ccvm_build_delay_off(ccvm_builder_t *b, ccvm_ref_t in, float delay_ms);
ccvm_ref_t ccvm_build_sr_latch(ccvm_builder_t *b, ccvm_ref_t set, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_hysteresis(ccvm_builder_t *b, ccvm_ref_t in, float upper, float lower, bool polarity_high);
ccvm_ref_t ccvm_build_changed(ccvm_builder_t *b, ccvm_ref_t in, float threshold, float time_on_ms);
ccvm_ref_t ccvm_build_toggle(ccvm_builder_t *b, ccvm_ref_t trig, ccvm_ref_t set, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_flash(ccvm_builder_t *b, ccvm_ref_t enable, float time_on_ms, float time_off_ms);
ccvm_ref_t ccvm_build_pulse(ccvm_builder_t *b, ccvm_ref_t trig, float count, float time_on_ms, float time_off_ms, bool retrigger, bool rising);
ccvm_ref_t ccvm_build_table1d(ccvm_builder_t *b, ccvm_ref_t x, const float *xs, const float *ys, uint16_t count);
ccvm_ref_t ccvm_build_mod(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_in_range(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi);
ccvm_ref_t ccvm_build_slew(ccvm_builder_t *b, ccvm_ref_t in, float rate_up_per_ms, float rate_down_per_ms);
ccvm_ref_t ccvm_build_min_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_max_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_counter(ccvm_builder_t *b, ccvm_ref_t inc, ccvm_ref_t dec, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_timer_ms(ccvm_builder_t *b, ccvm_ref_t run, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_lpf_1p(ccvm_builder_t *b, ccvm_ref_t in, float alpha);
ccvm_ref_t ccvm_build_div_i32(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_mod_i32(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_shl(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_shr(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_bit_and(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_bit_or(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_bit_xor(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_bit_not(ccvm_builder_t *b, ccvm_ref_t a);
ccvm_ref_t ccvm_build_clamp_i32(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi);
/* Declare an external output mapped to a node result. */
void ccvm_build_output(ccvm_builder_t *b, uint32_t io_id, uint16_t type, ccvm_ref_t src);

/* Emits blob into malloc'd buffer (caller frees with free()). */
bool ccvm_build_emit(ccvm_builder_t *b, uint8_t **out_blob, size_t *out_size);
bool ccvm_build_emit_file(ccvm_builder_t *b, const char *path);

const char *ccvm_build_error(const ccvm_builder_t *b);

/* Compile-time static cost estimate (PC-relative units, NEG=1.0x baseline). */
typedef struct {
    uint32_t instr_count;
    float total_units;
} ccvm_build_estimate_t;
ccvm_build_estimate_t ccvm_build_estimate(const uint8_t *blob, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* CCVM_BUILD_H */
