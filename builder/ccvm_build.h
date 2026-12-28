#ifndef CCVM_BUILD_H
#define CCVM_BUILD_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "bytecode.h"
#include "ccvm_fx.h"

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
ccvm_ref_t ccvm_build_const_fx(ccvm_builder_t *b, ccvm_fx_t value);
ccvm_ref_t ccvm_build_const_i32(ccvm_builder_t *b, int32_t value);
ccvm_ref_t ccvm_build_const_u32(ccvm_builder_t *b, uint32_t value);
ccvm_ref_t ccvm_build_op1(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a);
ccvm_ref_t ccvm_build_op2(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node);
ccvm_ref_t ccvm_build_op3(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node, ccvm_ref_t c_node);
/* Stateful helpers (allocate state words automatically). */
ccvm_ref_t ccvm_build_edge_rise(ccvm_builder_t *b, ccvm_ref_t in);
ccvm_ref_t ccvm_build_edge_fall(ccvm_builder_t *b, ccvm_ref_t in);
ccvm_ref_t ccvm_build_delay_on(ccvm_builder_t *b, ccvm_ref_t in, uint32_t delay_us);
ccvm_ref_t ccvm_build_delay_off(ccvm_builder_t *b, ccvm_ref_t in, uint32_t delay_us);
ccvm_ref_t ccvm_build_sr_latch(ccvm_builder_t *b, ccvm_ref_t set, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_hysteresis(ccvm_builder_t *b, ccvm_ref_t in, ccvm_fx_t upper, ccvm_fx_t lower, bool polarity_high);
ccvm_ref_t ccvm_build_changed(ccvm_builder_t *b, ccvm_ref_t in, ccvm_fx_t threshold, uint32_t time_on_us);
ccvm_ref_t ccvm_build_toggle(ccvm_builder_t *b, ccvm_ref_t trig, ccvm_ref_t set, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_flash(ccvm_builder_t *b, ccvm_ref_t enable, uint32_t time_on_us, uint32_t time_off_us);
ccvm_ref_t ccvm_build_pulse(ccvm_builder_t *b, ccvm_ref_t trig, uint32_t count, uint32_t time_on_us, uint32_t time_off_us, bool retrigger, bool rising);
ccvm_ref_t ccvm_build_table1d(ccvm_builder_t *b, ccvm_ref_t x, const ccvm_fx_t *xs, const ccvm_fx_t *ys, uint16_t count);
ccvm_ref_t ccvm_build_mod(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_);
ccvm_ref_t ccvm_build_in_range(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi);
ccvm_ref_t ccvm_build_slew(ccvm_builder_t *b, ccvm_ref_t in, ccvm_fx_t rate_up_per_ms, ccvm_fx_t rate_down_per_ms);
ccvm_ref_t ccvm_build_min_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_max_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_counter(ccvm_builder_t *b, ccvm_ref_t inc, ccvm_ref_t dec, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_timer_us(ccvm_builder_t *b, ccvm_ref_t run, ccvm_ref_t reset);
ccvm_ref_t ccvm_build_lpf_1p(ccvm_builder_t *b, ccvm_ref_t in, uint32_t tau_us);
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

/* Optional debug metadata for PC-side tooling (editor/simulator).
 * Blobs are unchanged; this is emitted alongside them on request. */
#define CCVM_BUILD_NAME_MAX 48
typedef struct {
    uint32_t tag;         /* host-assigned tag (graph node id), 0 if untagged */
    uint16_t slot;        /* output slot */
    uint16_t state_base;  /* first state word */
    uint16_t state_words; /* number of state words */
    uint16_t out_type;    /* CCVM_TYPE_* */
    uint16_t pc;          /* instruction index executing this node, or 0xFFFF */
    uint16_t reserved;
    char name[CCVM_BUILD_NAME_MAX]; /* host label, NUL-terminated */
} ccvm_build_node_info_t;

typedef struct {
    uint32_t tag;         /* host-assigned tag (graph node id) */
    uint32_t id;          /* io id */
    uint16_t slot;        /* slot index */
    uint16_t type;        /* CCVM_TYPE_* */
    char name[CCVM_BUILD_NAME_MAX]; /* host label, NUL-terminated */
} ccvm_build_io_info_t;

typedef struct {
    const ccvm_build_node_info_t *nodes;   /* emitted nodes in pc order */
    uint32_t node_count;
    const ccvm_build_io_info_t *inputs;    /* all input nodes in blob order */
    uint32_t input_count;
    const ccvm_build_io_info_t *outputs;   /* all output descriptors in blob order */
    uint32_t output_count;
} ccvm_build_debug_t;

/* Tag nodes/outputs created after this call (0 clears the tag).
 * Attach an input ref as the initial value for a stateful node's primary
 * state word. It is loaded on the first eval after ccvm_init() and then
 * latched (subsequent evals ignore the init input). */
void ccvm_build_set_tag(ccvm_builder_t *b, uint32_t tag);
/* Set the host label recorded in debug metadata (max CCVM_BUILD_NAME_MAX-1 chars). */
void ccvm_build_set_name(ccvm_builder_t *b, const char *name);
void ccvm_build_attach_init(ccvm_builder_t *b, ccvm_ref_t node, ccvm_ref_t init_ref);
/* Override the recorded output type (CCVM_TYPE_*) of an existing builder node. */
void ccvm_build_set_out_type(ccvm_builder_t *b, ccvm_ref_t node, uint16_t type);
void ccvm_build_set_flags(ccvm_builder_t *b, ccvm_ref_t node, uint16_t flags);
/* Copy debug metadata from the last successful emit. Caller frees with ccvm_build_debug_free(). */
bool ccvm_build_get_debug(const ccvm_builder_t *b, ccvm_build_debug_t *out);
void ccvm_build_debug_free(ccvm_build_debug_t *debug);

/* Emits blob into malloc'd buffer (caller frees with free()). */
bool ccvm_build_emit(ccvm_builder_t *b, uint8_t **out_blob, size_t *out_size);
bool ccvm_build_emit_file(ccvm_builder_t *b, const char *path);

const char *ccvm_build_error(const ccvm_builder_t *b);

/* Compile-time static cost estimate (PC-relative units, NEG=1.0x baseline). */
typedef struct {
    uint32_t instr_count;
    uint32_t total_units; /* hundredths of a unit */
} ccvm_build_estimate_t;
ccvm_build_estimate_t ccvm_build_estimate(const uint8_t *blob, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* CCVM_BUILD_H */
