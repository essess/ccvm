#ifndef CCVM_PROFILE_H
#define CCVM_PROFILE_H

/* Host-side profiling helper built on CCVM_ENABLE_HOOKS.
 * Compile VM and this translation unit with -DCCVM_ENABLE_HOOKS.
 * Not for embedded hot path.
 */
#include <stdint.h>
#include <string.h>
#include "ccvm.h"

#ifdef CCVM_ENABLE_HOOKS

typedef struct {
    uint64_t eval_count;
    uint64_t instr_count;
    uint64_t op_count[CCVM_OP_COUNT];
} ccvm_profile_t;

static inline void ccvm_profile_reset(ccvm_profile_t *p) {
    memset(p, 0, sizeof(*p));
}

static inline void ccvm_profile_on_begin(void *user, ccvm_t *vm, uint32_t dt_us) {
    (void)vm; (void)dt_us;
    ((ccvm_profile_t*)user)->eval_count++;
}
static inline void ccvm_profile_on_instr(void *user, ccvm_t *vm, uint16_t pc, const ccvm_instr_t *ins) {
    (void)vm; (void)pc;
    ccvm_profile_t *p = (ccvm_profile_t*)user;
    p->instr_count++;
    if (ins->op < CCVM_OP_COUNT) p->op_count[ins->op]++;
}
static inline void ccvm_profile_on_end(void *user, ccvm_t *vm) { (void)user; (void)vm; }

static inline void ccvm_profile_attach(ccvm_t *vm, ccvm_hooks_t *hooks, ccvm_profile_t *p) {
    memset(hooks, 0, sizeof(*hooks));
    hooks->user = p;
    hooks->on_eval_begin = ccvm_profile_on_begin;
    hooks->on_instr = ccvm_profile_on_instr;
    hooks->on_eval_end = ccvm_profile_on_end;
    ccvm_set_hooks(vm, hooks);
}

#endif /* CCVM_ENABLE_HOOKS */
#endif /* CCVM_PROFILE_H */
