#ifndef CCVM_VM_H
#define CCVM_VM_H

#include <stdint.h>
#include <stdbool.h>
#include "bytecode.h"
#include "ccvm_fx.h"

/* 32-bit value container used for slots/consts (Q16.16 FX, i32 or u32). */
typedef union { int32_t i; uint32_t u; } ccvm_value_t;

/* Loaded program view into a .bb blob (no allocations; pointers reference blob). */
typedef struct ccvm_program {
    const ccvm_header_t *header;
    const ccvm_instr_t  *instrs;
    const ccvm_value_t  *consts;
    const ccvm_io_desc_t *inputs;       /* input_count entries */
    const ccvm_io_desc_t *outputs;      /* output_count entries */
    const uint32_t     *state_init;    /* state_words entries */
    const ccvm_table_desc_t *tables;
    const ccvm_fx_t   *table_data;
    uint32_t table_data_count;
} ccvm_program_t;

#ifdef CCVM_ENABLE_HOOKS
typedef struct ccvm_hooks ccvm_hooks_t;
#endif

/* VM runtime instance. Caller owns slots/state memory. */
typedef struct ccvm_t {
    const ccvm_program_t *program;
    ccvm_value_t *slots;
    uint32_t    *state;
#ifdef CCVM_ENABLE_HOOKS
    const ccvm_hooks_t *hooks; /* optional; NULL disables */
    bool eval_active;         /* resumable eval state (ccvm_eval_begin/step) */
    uint16_t step_pc;         /* next instruction index for ccvm_eval_step */
    uint32_t step_dt_us;     /* dt (microseconds) for the active resumable eval */
#endif
} ccvm_t;

/* Load a blob. `blob` must point to at least `size` bytes and be 4-byte aligned.
 * Returns false on bad magic/version/truncation. No allocation. */
bool ccvm_program_load(const void *blob, uint32_t size, ccvm_program_t *out);
uint32_t ccvm_program_slot_count(const ccvm_program_t *p);
uint32_t ccvm_program_state_words(const ccvm_program_t *p);
uint32_t ccvm_program_input_count(const ccvm_program_t *p);
uint32_t ccvm_program_output_count(const ccvm_program_t *p);
int ccvm_find_input(const ccvm_program_t *p, uint32_t id);
int ccvm_find_output(const ccvm_program_t *p, uint32_t id);

#ifdef CCVM_ENABLE_HOOKS
/* Optional simulator/debug hooks (compile-time gated; zero cost when disabled). */
struct ccvm_hooks {
    void *user;
    void (*on_eval_begin)(void *user, ccvm_t *vm, uint32_t dt_us);
    void (*on_instr)(void *user, ccvm_t *vm, uint16_t pc, const ccvm_instr_t *ins);
    void (*on_eval_end)(void *user, ccvm_t *vm);
};
void ccvm_set_hooks(ccvm_t *vm, const ccvm_hooks_t *hooks);

/* Resumable single-instruction stepping for PC-side tools (hooks build only). */
#define CCVM_STEP_RUNNING 0
#define CCVM_STEP_DONE    1
#define CCVM_STEP_ERROR  -1
bool ccvm_eval_begin(ccvm_t *vm, uint32_t dt_us);
int  ccvm_eval_step(ccvm_t *vm);
void ccvm_eval_abort(ccvm_t *vm);
/* Raw 32-bit word inspection (bounds-checked; 0 if out of range). */
uint32_t ccvm_get_slot_bits(const ccvm_t *vm, uint32_t slot);
uint32_t ccvm_get_state_bits(const ccvm_t *vm, uint32_t index);
#endif

/* Reset runtime state: slots zeroed, state seeded from blob state_init. No default inputs applied. */
void ccvm_init(ccvm_t *vm, const ccvm_program_t *program, ccvm_value_t *slots, uint32_t *state);
/* Set external input by index (resolved from I/O descriptors). */
void ccvm_set_input(ccvm_t *vm, uint32_t input_index, ccvm_value_t v);
/* Read external output by index (resolved from I/O descriptors). */
ccvm_value_t ccvm_get_output(const ccvm_t *vm, uint32_t output_index);
/* Run one full evaluation to completion (no blocking). dt_us is elapsed time in microseconds. */
void ccvm_eval(ccvm_t *vm, uint32_t dt_us);


#endif /* CCVM_VM_H */
