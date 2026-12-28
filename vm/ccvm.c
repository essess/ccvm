#include "ccvm.h"
#include <stddef.h>

/* CCVM runtime: loads .bb blobs and executes them to completion. No heap/OS. */

static uint32_t align4_u32(uint32_t n) { return (n + 3u) & ~3u; }

bool ccvm_program_load(const void *blob, uint32_t size, ccvm_program_t *out) {
    if (!blob || !out || size < sizeof(ccvm_header_t)) return false;
    const uint8_t *p = (const uint8_t*)blob;
    const ccvm_header_t *h = (const ccvm_header_t*)p;
    if (h->magic != CCVM_MAGIC || h->version != CCVM_VERSION) return false;

    uint32_t off = (uint32_t)sizeof(ccvm_header_t);

    uint32_t instr_bytes = (uint32_t)h->instr_count * (uint32_t)sizeof(ccvm_instr_t);
    if (size < off + instr_bytes) return false;
    out->instrs = (const ccvm_instr_t*)(p + off);
    off = align4_u32(off + instr_bytes);

    uint32_t const_bytes = (uint32_t)h->const_count * (uint32_t)sizeof(ccvm_value_t);
    if (size < off + const_bytes) return false;
    out->consts = (const ccvm_value_t*)(p + off);
    off += const_bytes;

    uint32_t in_bytes = (uint32_t)h->input_count * (uint32_t)sizeof(ccvm_io_desc_t);
    if (size < off + in_bytes) return false;
    out->inputs = (const ccvm_io_desc_t*)(p + off);
    off = align4_u32(off + in_bytes);

    uint32_t out_bytes = (uint32_t)h->output_count * (uint32_t)sizeof(ccvm_io_desc_t);
    if (size < off + out_bytes) return false;
    out->outputs = (const ccvm_io_desc_t*)(p + off);
    off = align4_u32(off + out_bytes);

    uint32_t st_bytes = (uint32_t)h->state_words * (uint32_t)sizeof(uint32_t);
    if (size < off + st_bytes) return false;
    out->state_init = (const uint32_t*)(p + off);
    off += st_bytes;

    uint32_t td_bytes = (uint32_t)h->table_count * (uint32_t)sizeof(ccvm_table_desc_t);
    if (size < off + td_bytes) return false;
    out->tables = (const ccvm_table_desc_t*)(p + off);
    off += td_bytes;

    if (size < off) return false;
    out->table_data = (const ccvm_fx_t*)(p + off);
    out->table_data_count = (size - off) / (uint32_t)sizeof(ccvm_fx_t);
    /* validate table descriptors */
    for (uint16_t i = 0; i < h->table_count; i++) {
        const ccvm_table_desc_t *t = &out->tables[i];
        uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)t->x_count;
        if (t->kind == 1) {
            uint32_t y_end = (uint32_t)t->z_offset + (uint32_t)t->x_count;
            if (x_end > out->table_data_count || y_end > out->table_data_count) return false;
        } else if (t->kind == 2) {
            uint32_t y_end = (uint32_t)t->y_offset + (uint32_t)t->y_count;
            uint32_t z_end = (uint32_t)t->z_offset + (uint32_t)t->x_count * (uint32_t)t->y_count;
            if (x_end > out->table_data_count || y_end > out->table_data_count || z_end > out->table_data_count) return false;
        } else {
            return false;
        }
    }
    out->header = h;
    return true;
}

uint32_t ccvm_program_slot_count(const ccvm_program_t *p) { return p && p->header ? p->header->slot_count : 0; }
uint32_t ccvm_program_state_words(const ccvm_program_t *p) { return p && p->header ? p->header->state_words : 0; }
uint32_t ccvm_program_input_count(const ccvm_program_t *p) { return p && p->header ? p->header->input_count : 0; }
uint32_t ccvm_program_output_count(const ccvm_program_t *p) { return p && p->header ? p->header->output_count : 0; }
int ccvm_find_input(const ccvm_program_t *p, uint32_t id) {
    if (!p || !p->header || !p->inputs) return -1;
    for (uint32_t i = 0; i < p->header->input_count; i++) {
        if (p->inputs[i].id == id) return (int)i;
    }
    return -1;
}
int ccvm_find_output(const ccvm_program_t *p, uint32_t id) {
    if (!p || !p->header || !p->outputs) return -1;
    for (uint32_t i = 0; i < p->header->output_count; i++) {
        if (p->outputs[i].id == id) return (int)i;
    }
    return -1;
}

#ifdef CCVM_ENABLE_HOOKS
void ccvm_set_hooks(ccvm_t *vm, const ccvm_hooks_t *hooks) {
    if (!vm) return;
    vm->hooks = hooks;
}
#define CCVM_HOOK_EVAL_BEGIN(vm, dt_us) do { if ((vm)->hooks && (vm)->hooks->on_eval_begin) (vm)->hooks->on_eval_begin((vm)->hooks->user, (vm), (dt_us)); } while(0)
#define CCVM_HOOK_INSTR(vm, pc, ins) do { if ((vm)->hooks && (vm)->hooks->on_instr) (vm)->hooks->on_instr((vm)->hooks->user, (vm), (pc), (ins)); } while(0)
#define CCVM_HOOK_EVAL_END(vm) do { if ((vm)->hooks && (vm)->hooks->on_eval_end) (vm)->hooks->on_eval_end((vm)->hooks->user, (vm)); } while(0)
#else
#define CCVM_HOOK_EVAL_BEGIN(vm, dt_us) ((void)0)
#define CCVM_HOOK_INSTR(vm, pc, ins) ((void)0)
#define CCVM_HOOK_EVAL_END(vm) ((void)0)
#endif

void ccvm_init(ccvm_t *vm, const ccvm_program_t *program, ccvm_value_t *slots, uint32_t *state) {
    if (!vm) return;
    vm->program = program;
    vm->slots = slots;
    vm->state = state;
#ifdef CCVM_ENABLE_HOOKS
    vm->hooks = NULL;
    vm->eval_active = false;
    vm->step_pc = 0;
    vm->step_dt_us = 0;
#endif
    if (program && program->header && slots) {
        for (uint32_t i = 0; i < program->header->slot_count; i++) slots[i].u = 0;
    }
    if (program && program->header && state) {
        for (uint32_t i = 0; i < program->header->state_words; i++) {
            state[i] = program->state_init ? program->state_init[i] : 0;
        }
    }
}

void ccvm_set_input(ccvm_t *vm, uint32_t input_index, ccvm_value_t v) {
    if (!vm || !vm->program || !vm->program->header || !vm->slots) return;
    if (input_index >= vm->program->header->input_count) return;
    uint16_t slot = vm->program->inputs[input_index].slot;
    if (slot >= vm->program->header->slot_count) return;
    vm->slots[slot] = v;
}

ccvm_value_t ccvm_get_output(const ccvm_t *vm, uint32_t output_index) {
    ccvm_value_t z; z.u = 0;
    if (!vm || !vm->program || !vm->program->header || !vm->slots) return z;
    if (output_index >= vm->program->header->output_count) return z;
    uint16_t slot = vm->program->outputs[output_index].slot;
    if (slot >= vm->program->header->slot_count) return z;
    return vm->slots[slot];
}

#ifdef CCVM_UNCHECKED
/* Trusted-blob fast path: caller guarantees valid blob/indices/buffers. */
static inline ccvm_fx_t slot_fx(const ccvm_t *vm, uint16_t s) { return vm->slots[s].i; }
static inline void set_fx(ccvm_t *vm, uint16_t s, ccvm_fx_t v) { vm->slots[s].i = v; }
static inline int32_t slot_i(const ccvm_t *vm, uint16_t s) { return vm->slots[s].i; }
static inline void set_i(ccvm_t *vm, uint16_t s, int32_t v) { vm->slots[s].i = v; }
static inline bool slot_bool(const ccvm_t *vm, uint16_t s) { return vm->slots[s].u != 0; }
static inline ccvm_fx_t const_fx(const ccvm_t *vm, uint16_t idx) { return vm->program->consts[idx].i; }
static inline uint32_t const_u(const ccvm_t *vm, uint16_t idx) { return vm->program->consts[idx].u; }
static inline uint32_t *state_u(ccvm_t *vm, uint16_t idx) { return &vm->state[idx]; }
#else
static ccvm_fx_t slot_fx(const ccvm_t *vm, uint16_t s) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return 0;
    if (s >= vm->program->header->slot_count) return 0;
    return vm->slots[s].i;
}
static void set_fx(ccvm_t *vm, uint16_t s, ccvm_fx_t v) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return;
    if (s >= vm->program->header->slot_count) return;
    vm->slots[s].i = v;
}
static int32_t slot_i(const ccvm_t *vm, uint16_t s) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return 0;
    if (s >= vm->program->header->slot_count) return 0;
    return vm->slots[s].i;
}
static void set_i(ccvm_t *vm, uint16_t s, int32_t v) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return;
    if (s >= vm->program->header->slot_count) return;
    vm->slots[s].i = v;
}
static bool slot_bool(const ccvm_t *vm, uint16_t s) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return false;
    if (s >= vm->program->header->slot_count) return false;
    return vm->slots[s].u != 0;
}
static ccvm_fx_t const_fx(const ccvm_t *vm, uint16_t idx) {
    if (!vm || !vm->program || !vm->program->consts || !vm->program->header) return 0;
    if (idx >= vm->program->header->const_count) return 0;
    return vm->program->consts[idx].i;
}
static uint32_t const_u(const ccvm_t *vm, uint16_t idx) {
    if (!vm || !vm->program || !vm->program->consts || !vm->program->header) return 0;
    if (idx >= vm->program->header->const_count) return 0;
    return vm->program->consts[idx].u;
}
static uint32_t *state_u(ccvm_t *vm, uint16_t idx) {
    if (!vm || !vm->state || !vm->program || !vm->program->header) return NULL;
    if (idx >= vm->program->header->state_words) return NULL;
    return &vm->state[idx];
}
#endif

static uint32_t accum_add_us(uint32_t accum, uint32_t dt_us) {
    uint64_t v = (uint64_t)accum + (uint64_t)dt_us;
    if (v > 0xFFFFFFFFu) return 0xFFFFFFFFu;
    return (uint32_t)v;
}

static ccvm_fx_t table1d_lookup(const ccvm_fx_t *xs, const ccvm_fx_t *ys, uint16_t n, ccvm_fx_t x) {
    if (n == 0) return 0;
    if (x <= xs[0]) return ys[0];
    if (x >= xs[n-1]) return ys[n-1];
    for (uint16_t i = 0; i + 1 < n; i++) {
        ccvm_fx_t x0 = xs[i], x1 = xs[i+1];
        if (x >= x0 && x <= x1) {
            ccvm_fx_t dx = ccvm_fx_sub(x1, x0);
            if (dx == 0) return ys[i+1];
            ccvm_fx_t t = ccvm_fx_div(ccvm_fx_sub(x, x0), dx);
            return ccvm_fx_add(ys[i], ccvm_fx_mul(t, ccvm_fx_sub(ys[i+1], ys[i])));
        }
    }
    return ys[n-1];
}

#if defined(CCVM_THREADED_DISPATCH) && (defined(__GNUC__) || defined(__clang__))
#define CCVM_USE_THREADED 1
#else
#define CCVM_USE_THREADED 0
#endif

#ifdef CCVM_ENABLE_HOOKS
/* Hooks-only single-instruction interpreter for resumable stepping.
 * Mirrors the non-threaded switch in ccvm_eval() (keep in sync). */
static int ccvm_exec_instr(ccvm_t *vm, const ccvm_instr_t *ins, uint32_t dt_us) {
    const ccvm_program_t *p = vm->program;
    switch (ins->op) {
        case CCVM_OP_END: return CCVM_STEP_DONE;
        case CCVM_OP_CONST: set_fx(vm, ins->dst, const_fx(vm, ins->a)); break;
        case CCVM_OP_LOAD_INPUT: set_fx(vm, ins->dst, slot_fx(vm, ins->a)); break;
        case CCVM_OP_STORE_OUTPUT: set_fx(vm, ins->b, slot_fx(vm, ins->a)); break;
        case CCVM_OP_ADD: set_fx(vm, ins->dst, ccvm_fx_add(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_SUB: set_fx(vm, ins->dst, ccvm_fx_sub(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_MUL: set_fx(vm, ins->dst, ccvm_fx_mul(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_DIV: { ccvm_fx_t d = slot_fx(vm,ins->b); set_fx(vm, ins->dst, d != 0 ? ccvm_fx_div(slot_fx(vm,ins->a), d) : 0); } break;
        case CCVM_OP_NEG: set_fx(vm, ins->dst, ccvm_fx_neg(slot_fx(vm,ins->a))); break;
        case CCVM_OP_ABS: set_fx(vm, ins->dst, ccvm_fx_abs(slot_fx(vm,ins->a))); break;
        case CCVM_OP_MIN: set_fx(vm, ins->dst, ccvm_fx_min(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_MAX: set_fx(vm, ins->dst, ccvm_fx_max(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_CLAMP: set_fx(vm, ins->dst, ccvm_fx_clamp(slot_fx(vm,ins->a), slot_fx(vm,ins->b), slot_fx(vm,ins->c))); break;
        case CCVM_OP_SCALE: set_fx(vm, ins->dst, ccvm_fx_add(ccvm_fx_mul(slot_fx(vm,ins->a), const_fx(vm,ins->b)), const_fx(vm,ins->c))); break;
        case CCVM_OP_CMP_EQ: set_fx(vm, ins->dst, slot_fx(vm,ins->a) == slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_NE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) != slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_LT: set_fx(vm, ins->dst, slot_fx(vm,ins->a) <  slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_LE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) <= slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_GT: set_fx(vm, ins->dst, slot_fx(vm,ins->a) >  slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_GE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) >= slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_AND: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) && slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_OR: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) || slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_XOR: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) != slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_NOT: set_fx(vm, ins->dst, (!slot_bool(vm,ins->a)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_MUX: set_fx(vm, ins->dst, slot_bool(vm,ins->a) ? slot_fx(vm,ins->c) : slot_fx(vm,ins->b)); break;
        case CCVM_OP_HYST: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            ccvm_fx_t upper = const_fx(vm, ins->c);
            ccvm_fx_t lower = const_fx(vm, ins->flags & 0x7FFFu);
            bool polarity = (ins->flags & 0x8000u) != 0;
            uint32_t out = *st;
            if (polarity) { if (x >= upper) out = 1u; else if (x <= lower) out = 0u; }
            else { if (x <= lower) out = 1u; else if (x >= upper) out = 0u; }
            *st = out;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_EDGE_RISE: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool inp = slot_bool(vm, ins->b);
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            set_fx(vm, ins->dst, (inp && !prev) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_EDGE_FALL: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool inp = slot_bool(vm, ins->b);
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            set_fx(vm, ins->dst, (!inp && prev) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_DELAY_ON: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_bool(vm, ins->b);
            uint32_t delay_us = const_u(vm, ins->c);
            uint32_t accum = acc ? *acc : 0u;
            bool out = (*st != 0);
            if (inp) { accum = accum_add_us(accum, dt_us); if (accum >= delay_us) out = true; }
            else { accum = 0u; out = false; }
            *st = out ? 1u : 0u;
            if (acc) *acc = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_DELAY_OFF: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_bool(vm, ins->b);
            uint32_t delay_us = const_u(vm, ins->c);
            uint32_t accum = acc ? *acc : 0u;
            bool out = (*st != 0);
            if (inp) { out = true; accum = 0u; }
            else if (out) { accum = accum_add_us(accum, dt_us); if (accum >= delay_us) { out = false; accum = 0u; } }
            *st = out ? 1u : 0u;
            if (acc) *acc = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_SR_LATCH: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool setv = slot_bool(vm, ins->b);
            bool rst  = slot_bool(vm, ins->c);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (setv && rst) *st = 0u;
            set_fx(vm, ins->dst, (*st) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_TOGGLE: {
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *prev = state_u(vm, (uint16_t)(ins->a + 1));
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool trig = slot_bool(vm, ins->b);
            bool setv = slot_bool(vm, ins->c);
            bool rst  = slot_bool(vm, ins->flags);
            bool prev_trig = prev ? (*prev != 0) : false;
            if (trig && !prev_trig) *st = (*st ? 0u : 1u);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (prev) *prev = trig ? 1u : 0u;
            set_fx(vm, ins->dst, (*st) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_PULSE: {
            uint32_t *st_prev = state_u(vm, ins->a);
            if (!st_prev) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *st_rem  = state_u(vm, (uint16_t)(ins->a + 1));
            uint32_t *st_on   = state_u(vm, (uint16_t)(ins->a + 2));
            uint32_t *st_acc  = state_u(vm, (uint16_t)(ins->a + 3));
            bool trig = slot_bool(vm, ins->b);
            uint32_t count = const_u(vm, ins->c);
            uint32_t time_on = const_u(vm, (uint16_t)(ins->c+1));
            uint32_t time_off = const_u(vm, (uint16_t)(ins->c+2));
            uint32_t flagsv = const_u(vm, (uint16_t)(ins->c+3));
            bool retrigger = (flagsv & 1u) != 0;
            bool rising = (flagsv & 2u) != 0;
            bool prev_trig = (*st_prev != 0);
            *st_prev = trig ? 1u : 0u;
            bool edge = rising ? (trig && !prev_trig) : (!trig && prev_trig);
            uint32_t remaining = st_rem ? *st_rem : 0u;
            bool phase_on = st_on ? (*st_on != 0) : false;
            uint32_t accum = st_acc ? *st_acc : 0u;
            if (edge) {
                if (retrigger || remaining == 0u) {
                    remaining = count > 0u ? count : 1u;
                    accum = 0u;
                    phase_on = true;
                }
            }
            if (remaining > 0u) {
                accum = accum_add_us(accum, dt_us);
                if (phase_on) {
                    if (accum >= time_on) { phase_on = false; accum = 0u; remaining--; if (remaining == 0u) { remaining = 0u; accum = 0u; } }
                } else {
                    if (accum >= time_off) { phase_on = true; accum = 0u; }
                }
            } else { phase_on = false; accum = 0u; }
            if (st_rem) *st_rem = remaining;
            if (st_on) *st_on = phase_on ? 1u : 0u;
            if (st_acc) *st_acc = accum;
            set_fx(vm, ins->dst, phase_on ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_FLASH: {
            uint32_t *st_on = state_u(vm, ins->a);
            if (!st_on) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *st_acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool enable = slot_bool(vm, ins->b);
            uint32_t time_on = const_u(vm, ins->c);
            uint32_t time_off = const_u(vm, (uint16_t)(ins->c+1));
            bool on = (*st_on != 0);
            uint32_t accum = st_acc ? *st_acc : 0u;
            if (!enable) { on = false; accum = 0u; }
            else {
                if (!on && accum == 0u) { on = true; }
                accum = accum_add_us(accum, dt_us);
                if (on) { if (accum >= time_on) { on = false; accum = 0u; } }
                else { if (accum >= time_off) { on = true; accum = 0u; } }
            }
            *st_on = on ? 1u : 0u;
            if (st_acc) *st_acc = accum;
            set_fx(vm, ins->dst, on ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_CHANGED: {
            uint32_t *has = state_u(vm, ins->a);
            if (!has) { set_fx(vm, ins->dst, 0); break; }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            ccvm_fx_t threshold = const_fx(vm, ins->c);
            uint32_t time_on = const_u(vm, ins->flags);
            uint32_t *prevp = state_u(vm, (uint16_t)(ins->a+1));
            uint32_t *outp = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t *accp = state_u(vm, (uint16_t)(ins->a+3));
            ccvm_fx_t prev = prevp ? (ccvm_fx_t)(*prevp) : 0;
            uint32_t out = outp ? *outp : 0u;
            uint32_t accum = accp ? *accp : 0u;
            if (*has) {
                ccvm_fx_t delta = ccvm_fx_sub(x, prev);
                delta = ccvm_fx_abs(delta);
                if (delta >= threshold) { accum = time_on; out = 1u; }
            } else {
                *has = 1u;
            }
            if (prevp) *prevp = (uint32_t)x;
            if (out) {
                if (accum > dt_us) { accum -= dt_us; }
                else { accum = 0u; out = 0u; }
            }
            if (outp) *outp = out;
            if (accp) *accp = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_TABLE1D: {
            uint16_t tidx = ins->b;
            if (tidx >= p->header->table_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            if (t->x_count == 0) { set_fx(vm, ins->dst, 0); break; }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)t->x_count;
            uint32_t y_end = (uint32_t)t->z_offset + (uint32_t)t->x_count;
            if (x_end > p->table_data_count || y_end > p->table_data_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_fx_t *xs = p->table_data + t->x_offset;
            const ccvm_fx_t *ys = p->table_data + t->z_offset;
            set_fx(vm, ins->dst, table1d_lookup(xs, ys, t->x_count, slot_fx(vm,ins->a)));
        } break;
        case CCVM_OP_TABLE2D: {
            uint16_t tidx = ins->c;
            if (tidx >= p->header->table_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            uint16_t nx = t->x_count, ny = t->y_count;
            if (nx == 0 || ny == 0) { set_fx(vm, ins->dst, 0); break; }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)nx;
            uint32_t y_end = (uint32_t)t->y_offset + (uint32_t)ny;
            uint32_t z_end = (uint32_t)t->z_offset + (uint32_t)nx * (uint32_t)ny;
            if (x_end > p->table_data_count || y_end > p->table_data_count || z_end > p->table_data_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_fx_t *xs = p->table_data + t->x_offset;
            const ccvm_fx_t *ys = p->table_data + t->y_offset;
            const ccvm_fx_t *zs = p->table_data + t->z_offset;
            ccvm_fx_t x = slot_fx(vm,ins->a);
            ccvm_fx_t y = slot_fx(vm,ins->b);
            uint16_t xi0=0, xi1=0, yi0=0, yi1=0; ccvm_fx_t tx=0, ty=0;
            if (x <= xs[0]) { xi0=xi1=0; tx=0; } else if (x >= xs[nx-1]) { xi0=xi1=nx-1; tx=0; }
            else { for (uint16_t k=0;k+1<nx;k++){ if(x>=xs[k]&&x<=xs[k+1]){ xi0=k; xi1=k+1; tx=ccvm_fx_div(ccvm_fx_sub(x,xs[k]), ccvm_fx_sub(xs[k+1],xs[k])); break; } } }
            if (y <= ys[0]) { yi0=yi1=0; ty=0; } else if (y >= ys[ny-1]) { yi0=yi1=ny-1; ty=0; }
            else { for (uint16_t k=0;k+1<ny;k++){ if(y>=ys[k]&&y<=ys[k+1]){ yi0=k; yi1=k+1; ty=ccvm_fx_div(ccvm_fx_sub(y,ys[k]), ccvm_fx_sub(ys[k+1],ys[k])); break; } } }
            ccvm_fx_t z00 = zs[yi0*nx + xi0];
            ccvm_fx_t z10 = zs[yi0*nx + xi1];
            ccvm_fx_t z01 = zs[yi1*nx + xi0];
            ccvm_fx_t z11 = zs[yi1*nx + xi1];
            ccvm_fx_t z0 = ccvm_fx_add(z00, ccvm_fx_mul(tx, ccvm_fx_sub(z10,z00)));
            ccvm_fx_t z1 = ccvm_fx_add(z01, ccvm_fx_mul(tx, ccvm_fx_sub(z11,z01)));
            set_fx(vm, ins->dst, ccvm_fx_add(z0, ccvm_fx_mul(ty, ccvm_fx_sub(z1,z0))));
        } break;
        case CCVM_OP_FX_SHL: { set_fx(vm, ins->dst, ccvm_fx_shl_sat(slot_fx(vm,ins->a), ins->flags)); } break;
        case CCVM_OP_FX_SHR: { set_fx(vm, ins->dst, ccvm_fx_shr_round(slot_fx(vm,ins->a), ins->flags)); } break;
        case CCVM_OP_FX_MUL_SHIFT: { set_fx(vm, ins->dst, ccvm_fx_mul_shift(slot_fx(vm,ins->a), slot_fx(vm,ins->b), ins->flags)); } break;
        case CCVM_OP_FX_DIV_SHIFT: { set_fx(vm, ins->dst, ccvm_fx_div_shift(slot_fx(vm,ins->a), slot_fx(vm,ins->b), ins->flags)); } break;
        case CCVM_OP_ADD_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a+b)); } break;
        case CCVM_OP_SUB_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a-b)); } break;
        case CCVM_OP_MUL_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a*b)); } break;
        case CCVM_OP_CMP_LT_I32: { set_fx(vm,ins->dst, (slot_i(vm,ins->a) < slot_i(vm,ins->b)) ? CCVM_FX_ONE : 0); } break;
        case CCVM_OP_CMP_EQ_I32: { set_fx(vm,ins->dst, (slot_i(vm,ins->a) == slot_i(vm,ins->b)) ? CCVM_FX_ONE : 0); } break;
        case CCVM_OP_I32_TO_FX: { set_fx(vm,ins->dst, ccvm_fx_from_int(slot_i(vm,ins->a))); } break;
        case CCVM_OP_FX_TO_I32: { set_i(vm,ins->dst, ccvm_fx_to_int(slot_fx(vm,ins->a))); } break;
        case CCVM_OP_MOD: { ccvm_fx_t b=slot_fx(vm,ins->b); set_fx(vm,ins->dst, b!=0 ? (slot_fx(vm,ins->a) % b) : 0); } break;
        case CCVM_OP_DIV_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a/b : 0); } break;
        case CCVM_OP_MOD_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a%b : 0); } break;
        case CCVM_OP_SHL: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a<<sh)); } break;
        case CCVM_OP_SHR: { int32_t a=slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a>>sh)); } break;
        case CCVM_OP_BIT_AND: { set_i(vm,ins->dst, slot_i(vm,ins->a) & slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_OR: { set_i(vm,ins->dst, slot_i(vm,ins->a) | slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_XOR: { set_i(vm,ins->dst, slot_i(vm,ins->a) ^ slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_NOT: { set_i(vm,ins->dst, ~slot_i(vm,ins->a)); } break;
        case CCVM_OP_CLAMP_I32: { int32_t x=slot_i(vm,ins->a), lo=slot_i(vm,ins->b), hi=slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,x); } break;
        case CCVM_OP_IN_RANGE: { ccvm_fx_t x=slot_fx(vm,ins->a), lo=slot_fx(vm,ins->b), hi=slot_fx(vm,ins->c); set_fx(vm,ins->dst,(x>=lo && x<=hi)?CCVM_FX_ONE:0); } break;
        case CCVM_OP_SLEW: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            ccvm_fx_t cur = (ccvm_fx_t)(*st);
            ccvm_fx_t target = slot_fx(vm, ins->b);
            ccvm_fx_t up = const_fx(vm, ins->c);
            ccvm_fx_t down = const_fx(vm, ins->flags);
            ccvm_fx_t maxup = ccvm_fx_rate_ms(up, dt_us);
            ccvm_fx_t maxdown = ccvm_fx_rate_ms(down, dt_us);
            ccvm_fx_t delta = ccvm_fx_sub(target, cur);
            if (delta > maxup) { cur = ccvm_fx_add(cur, maxup); }
            else if (delta < ccvm_fx_neg(maxdown)) { cur = ccvm_fx_sub(cur, maxdown); }
            else { cur = target; }
            *st = (uint32_t)cur;
            set_fx(vm, ins->dst, cur);
        } break;
        case CCVM_OP_MIN_HOLD: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            uint32_t *has = state_u(vm, (uint16_t)(ins->a + 1));
            ccvm_fx_t x = slot_fx(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            ccvm_fx_t v = (ccvm_fx_t)(*st);
            bool inited = has ? (*has != 0) : (*st != 0);
            if (reset || !inited) { v = x; if (has) *has = 1u; else *st = 1u; }
            else if (x < v) { v = x; }
            if (has) *st = (uint32_t)v;
            set_fx(vm, ins->dst, v);
        } break;
        case CCVM_OP_MAX_HOLD: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            uint32_t *has = state_u(vm, (uint16_t)(ins->a + 1));
            ccvm_fx_t x = slot_fx(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            ccvm_fx_t v = (ccvm_fx_t)(*st);
            bool inited = has ? (*has != 0) : (*st != 0);
            if (reset || !inited) { v = x; if (has) *has = 1u; else *st = 1u; }
            else if (x > v) { v = x; }
            if (has) *st = (uint32_t)v;
            set_fx(vm, ins->dst, v);
        } break;
        case CCVM_OP_COUNTER: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            bool inc = slot_bool(vm, ins->b);
            bool dec = slot_bool(vm, ins->c);
            bool reset = slot_bool(vm, ins->flags);
            uint32_t v = *st;
            if (reset) v = 0u; else { if (inc) v++; if (dec) v--; }
            *st = v; set_i(vm,ins->dst,(int32_t)v);
        } break;
        case CCVM_OP_TIMER_US: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            bool run = slot_bool(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            uint32_t acc = *st;
            if (reset) { acc = 0u; } else if (run) { acc = accum_add_us(acc, dt_us); }
            *st = acc;
            set_i(vm, ins->dst, (int32_t)acc);
        } break;
        case CCVM_OP_LPF_1P: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            uint32_t tau_us = const_u(vm, ins->c);
            ccvm_fx_t alpha = ccvm_fx_lpf_alpha(tau_us, dt_us);
            ccvm_fx_t y = (ccvm_fx_t)(*st);
            y = ccvm_fx_add(y, ccvm_fx_mul(ccvm_fx_sub(x, y), alpha));
            *st = (uint32_t)y;
            set_fx(vm, ins->dst, y);
        } break;
        case CCVM_OP_INIT_STATE: {
            if (vm && vm->program && vm->program->header && vm->state && vm->slots) {
                const ccvm_header_t *h = vm->program->header;
                if (ins->dst < h->state_words && ins->a < h->state_words && ins->b < h->slot_count) {
                    if (vm->state[ins->dst] == 0) {
                        vm->state[ins->a] = vm->slots[ins->b].u;
                        vm->state[ins->dst] = 1;
                    }
                }
            }
        } break;
        case CCVM_OP_DIV_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(b != 0u ? a / b : 0u)); } break;
        case CCVM_OP_MOD_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(b != 0u ? a % b : 0u)); } break;
        case CCVM_OP_SHR_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a >> sh)); } break;
        case CCVM_OP_CMP_LT_U32: { set_fx(vm,ins->dst, ((uint32_t)slot_i(vm,ins->a) < (uint32_t)slot_i(vm,ins->b)) ? CCVM_FX_ONE:0); } break;
        case CCVM_OP_CLAMP_U32: { uint32_t x=(uint32_t)slot_i(vm,ins->a), lo=(uint32_t)slot_i(vm,ins->b), hi=(uint32_t)slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,(int32_t)x); } break;
        case CCVM_OP_U32_TO_FX: { set_fx(vm,ins->dst, ccvm_fx_from_u32((uint32_t)slot_i(vm,ins->a))); } break;
        case CCVM_OP_FX_TO_U32: { set_i(vm,ins->dst, (int32_t)ccvm_fx_to_u32(slot_fx(vm,ins->a))); } break;
    }
    return CCVM_STEP_RUNNING;
}

bool ccvm_eval_begin(ccvm_t *vm, uint32_t dt_us) {
    if (!vm || !vm->program || !vm->program->header) return false;
    if (vm->eval_active) return false;
    vm->eval_active = true;
    vm->step_pc = 0;
    vm->step_dt_us = dt_us;
    CCVM_HOOK_EVAL_BEGIN(vm, dt_us);
    return true;
}

int ccvm_eval_step(ccvm_t *vm) {
    if (!vm || !vm->program || !vm->program->header || !vm->eval_active) return CCVM_STEP_ERROR;
    const ccvm_program_t *p = vm->program;
    if (vm->step_pc >= p->header->instr_count) {
        vm->eval_active = false;
        CCVM_HOOK_EVAL_END(vm);
        return CCVM_STEP_DONE;
    }
    const ccvm_instr_t *ins = &p->instrs[vm->step_pc];
    CCVM_HOOK_INSTR(vm, vm->step_pc, ins);
    vm->step_pc++;
    int r = ccvm_exec_instr(vm, ins, vm->step_dt_us);
    if (r == CCVM_STEP_DONE) {
        vm->eval_active = false;
        CCVM_HOOK_EVAL_END(vm);
    }
    return r;
}

void ccvm_eval_abort(ccvm_t *vm) {
    if (!vm || !vm->eval_active) return;
    vm->eval_active = false;
    CCVM_HOOK_EVAL_END(vm);
}

uint32_t ccvm_get_slot_bits(const ccvm_t *vm, uint32_t slot) {
    if (!vm || !vm->program || !vm->program->header || !vm->slots) return 0;
    if (slot >= vm->program->header->slot_count) return 0;
    return vm->slots[slot].u;
}

uint32_t ccvm_get_state_bits(const ccvm_t *vm, uint32_t index) {
    if (!vm || !vm->program || !vm->program->header || !vm->state) return 0;
    if (index >= vm->program->header->state_words) return 0;
    return vm->state[index];
}
#endif

void ccvm_eval(ccvm_t *vm, uint32_t dt_us) {
    if (!vm || !vm->program || !vm->program->header) return;
#ifdef CCVM_ENABLE_HOOKS
    if (vm->eval_active) ccvm_eval_abort(vm);
    if (!ccvm_eval_begin(vm, dt_us)) return;
    while (ccvm_eval_step(vm) == CCVM_STEP_RUNNING) { }
#else
    const ccvm_program_t *p = vm->program;
    CCVM_HOOK_EVAL_BEGIN(vm, dt_us);
#if CCVM_USE_THREADED
    {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
        static void *const jt[CCVM_OP_COUNT] = { &&L_CCVM_OP_END, &&L_CCVM_OP_CONST, &&L_CCVM_OP_LOAD_INPUT, &&L_CCVM_OP_STORE_OUTPUT, &&L_CCVM_OP_ADD, &&L_CCVM_OP_SUB, &&L_CCVM_OP_MUL, &&L_CCVM_OP_DIV, &&L_CCVM_OP_NEG, &&L_CCVM_OP_ABS, &&L_CCVM_OP_MIN, &&L_CCVM_OP_MAX, &&L_CCVM_OP_CLAMP, &&L_CCVM_OP_SCALE, &&L_CCVM_OP_CMP_EQ, &&L_CCVM_OP_CMP_NE, &&L_CCVM_OP_CMP_LT, &&L_CCVM_OP_CMP_LE, &&L_CCVM_OP_CMP_GT, &&L_CCVM_OP_CMP_GE, &&L_CCVM_OP_AND, &&L_CCVM_OP_OR, &&L_CCVM_OP_XOR, &&L_CCVM_OP_NOT, &&L_CCVM_OP_MUX, &&L_CCVM_OP_HYST, &&L_CCVM_OP_EDGE_RISE, &&L_CCVM_OP_EDGE_FALL, &&L_CCVM_OP_DELAY_ON, &&L_CCVM_OP_DELAY_OFF, &&L_CCVM_OP_SR_LATCH, &&L_CCVM_OP_TOGGLE, &&L_CCVM_OP_PULSE, &&L_CCVM_OP_FLASH, &&L_CCVM_OP_CHANGED, &&L_CCVM_OP_TABLE1D, &&L_CCVM_OP_TABLE2D, &&L_CCVM_OP_ADD_I32, &&L_CCVM_OP_SUB_I32, &&L_CCVM_OP_MUL_I32, &&L_CCVM_OP_CMP_LT_I32, &&L_CCVM_OP_CMP_EQ_I32, &&L_CCVM_OP_I32_TO_FX, &&L_CCVM_OP_FX_TO_I32, &&L_CCVM_OP_MOD, &&L_CCVM_OP_DIV_I32, &&L_CCVM_OP_MOD_I32, &&L_CCVM_OP_SHL, &&L_CCVM_OP_SHR, &&L_CCVM_OP_BIT_AND, &&L_CCVM_OP_BIT_OR, &&L_CCVM_OP_BIT_XOR, &&L_CCVM_OP_BIT_NOT, &&L_CCVM_OP_CLAMP_I32, &&L_CCVM_OP_IN_RANGE, &&L_CCVM_OP_SLEW, &&L_CCVM_OP_MIN_HOLD, &&L_CCVM_OP_MAX_HOLD, &&L_CCVM_OP_COUNTER, &&L_CCVM_OP_TIMER_US, &&L_CCVM_OP_LPF_1P, &&L_CCVM_OP_INIT_STATE, &&L_CCVM_OP_DIV_U32, &&L_CCVM_OP_MOD_U32, &&L_CCVM_OP_SHR_U32, &&L_CCVM_OP_CMP_LT_U32, &&L_CCVM_OP_CLAMP_U32, &&L_CCVM_OP_U32_TO_FX, &&L_CCVM_OP_FX_TO_U32, &&L_CCVM_OP_FX_SHL, &&L_CCVM_OP_FX_SHR, &&L_CCVM_OP_FX_MUL_SHIFT, &&L_CCVM_OP_FX_DIV_SHIFT };
        uint16_t pc = 0;
        const ccvm_instr_t *ins = NULL;
#define NEXT() do { \
    if (pc >= p->header->instr_count) { CCVM_HOOK_EVAL_END(vm); return; } \
    ins = &p->instrs[pc]; \
    CCVM_HOOK_INSTR(vm, pc, ins); \
    pc++; \
    { uint16_t _op = ins->op; if (_op >= CCVM_OP_COUNT) _op = CCVM_OP_END; goto *jt[_op]; } \
} while(0)
        NEXT();

        L_CCVM_OP_END: CCVM_HOOK_EVAL_END(vm); return;
        L_CCVM_OP_CONST: set_fx(vm, ins->dst, const_fx(vm, ins->a)); NEXT();
        L_CCVM_OP_LOAD_INPUT: set_fx(vm, ins->dst, slot_fx(vm, ins->a)); NEXT();
        L_CCVM_OP_STORE_OUTPUT: set_fx(vm, ins->b, slot_fx(vm, ins->a)); NEXT();
        L_CCVM_OP_ADD: set_fx(vm, ins->dst, ccvm_fx_add(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); NEXT();
        L_CCVM_OP_SUB: set_fx(vm, ins->dst, ccvm_fx_sub(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); NEXT();
        L_CCVM_OP_MUL: set_fx(vm, ins->dst, ccvm_fx_mul(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); NEXT();
        L_CCVM_OP_DIV: { ccvm_fx_t d = slot_fx(vm,ins->b); set_fx(vm, ins->dst, d != 0 ? ccvm_fx_div(slot_fx(vm,ins->a), d) : 0); } NEXT();
        L_CCVM_OP_NEG: set_fx(vm, ins->dst, ccvm_fx_neg(slot_fx(vm,ins->a))); NEXT();
        L_CCVM_OP_ABS: set_fx(vm, ins->dst, ccvm_fx_abs(slot_fx(vm,ins->a))); NEXT();
        L_CCVM_OP_MIN: set_fx(vm, ins->dst, ccvm_fx_min(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); NEXT();
        L_CCVM_OP_MAX: set_fx(vm, ins->dst, ccvm_fx_max(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); NEXT();
        L_CCVM_OP_CLAMP: set_fx(vm, ins->dst, ccvm_fx_clamp(slot_fx(vm,ins->a), slot_fx(vm,ins->b), slot_fx(vm,ins->c))); NEXT();
        L_CCVM_OP_SCALE: set_fx(vm, ins->dst, ccvm_fx_add(ccvm_fx_mul(slot_fx(vm,ins->a), const_fx(vm,ins->b)), const_fx(vm,ins->c))); NEXT();
        L_CCVM_OP_CMP_EQ: set_fx(vm, ins->dst, slot_fx(vm,ins->a) == slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_CMP_NE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) != slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_CMP_LT: set_fx(vm, ins->dst, slot_fx(vm,ins->a) <  slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_CMP_LE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) <= slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_CMP_GT: set_fx(vm, ins->dst, slot_fx(vm,ins->a) >  slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_CMP_GE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) >= slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_AND: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) && slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_OR: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) || slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_XOR: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) != slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_NOT: set_fx(vm, ins->dst, (!slot_bool(vm,ins->a)) ? CCVM_FX_ONE : 0); NEXT();
        L_CCVM_OP_MUX: set_fx(vm, ins->dst, slot_bool(vm,ins->a) ? slot_fx(vm,ins->c) : slot_fx(vm,ins->b)); NEXT();
        L_CCVM_OP_HYST: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            ccvm_fx_t upper = const_fx(vm, ins->c);
            ccvm_fx_t lower = const_fx(vm, ins->flags & 0x7FFFu);
            bool polarity = (ins->flags & 0x8000u) != 0;
            uint32_t out = *st;
            if (polarity) { if (x >= upper) out = 1u; else if (x <= lower) out = 0u; }
            else { if (x <= lower) out = 1u; else if (x >= upper) out = 0u; }
            *st = out;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_EDGE_RISE: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            bool inp = slot_bool(vm, ins->b);
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            set_fx(vm, ins->dst, (inp && !prev) ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_EDGE_FALL: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            bool inp = slot_bool(vm, ins->b);
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            set_fx(vm, ins->dst, (!inp && prev) ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_DELAY_ON: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_bool(vm, ins->b);
            uint32_t delay_us = const_u(vm, ins->c);
            uint32_t accum = acc ? *acc : 0u;
            bool out = (*st != 0);
            if (inp) { accum = accum_add_us(accum, dt_us); if (accum >= delay_us) out = true; }
            else { accum = 0u; out = false; }
            *st = out ? 1u : 0u;
            if (acc) *acc = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_DELAY_OFF: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_bool(vm, ins->b);
            uint32_t delay_us = const_u(vm, ins->c);
            uint32_t accum = acc ? *acc : 0u;
            bool out = (*st != 0);
            if (inp) { out = true; accum = 0u; }
            else if (out) { accum = accum_add_us(accum, dt_us); if (accum >= delay_us) { out = false; accum = 0u; } }
            *st = out ? 1u : 0u;
            if (acc) *acc = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_SR_LATCH: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            bool setv = slot_bool(vm, ins->b);
            bool rst  = slot_bool(vm, ins->c);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (setv && rst) *st = 0u;
            set_fx(vm, ins->dst, (*st) ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_TOGGLE: {
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *prev = state_u(vm, (uint16_t)(ins->a + 1));
            if (!st) { set_fx(vm, ins->dst, 0); NEXT(); }
            bool trig = slot_bool(vm, ins->b);
            bool setv = slot_bool(vm, ins->c);
            bool rst  = slot_bool(vm, ins->flags);
            bool prev_trig = prev ? (*prev != 0) : false;
            if (trig && !prev_trig) *st = (*st ? 0u : 1u);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (prev) *prev = trig ? 1u : 0u;
            set_fx(vm, ins->dst, (*st) ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_PULSE: {
            uint32_t *st_prev = state_u(vm, ins->a);
            if (!st_prev) { set_fx(vm, ins->dst, 0); NEXT(); }
            uint32_t *st_rem  = state_u(vm, (uint16_t)(ins->a + 1));
            uint32_t *st_on   = state_u(vm, (uint16_t)(ins->a + 2));
            uint32_t *st_acc  = state_u(vm, (uint16_t)(ins->a + 3));
            bool trig = slot_bool(vm, ins->b);
            uint32_t count = const_u(vm, ins->c);
            uint32_t time_on = const_u(vm, (uint16_t)(ins->c+1));
            uint32_t time_off = const_u(vm, (uint16_t)(ins->c+2));
            uint32_t flagsv = const_u(vm, (uint16_t)(ins->c+3));
            bool retrigger = (flagsv & 1u) != 0;
            bool rising = (flagsv & 2u) != 0;
            bool prev_trig = (*st_prev != 0);
            *st_prev = trig ? 1u : 0u;
            bool edge = rising ? (trig && !prev_trig) : (!trig && prev_trig);
            uint32_t remaining = st_rem ? *st_rem : 0u;
            bool phase_on = st_on ? (*st_on != 0) : false;
            uint32_t accum = st_acc ? *st_acc : 0u;
            if (edge) {
                if (retrigger || remaining == 0u) {
                    remaining = count > 0u ? count : 1u;
                    accum = 0u;
                    phase_on = true;
                }
            }
            if (remaining > 0u) {
                accum = accum_add_us(accum, dt_us);
                if (phase_on) {
                    if (accum >= time_on) { phase_on = false; accum = 0u; remaining--; if (remaining == 0u) { remaining = 0u; accum = 0u; } }
                } else {
                    if (accum >= time_off) { phase_on = true; accum = 0u; }
                }
            } else { phase_on = false; accum = 0u; }
            if (st_rem) *st_rem = remaining;
            if (st_on) *st_on = phase_on ? 1u : 0u;
            if (st_acc) *st_acc = accum;
            set_fx(vm, ins->dst, phase_on ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_FLASH: {
            uint32_t *st_on = state_u(vm, ins->a);
            if (!st_on) { set_fx(vm, ins->dst, 0); NEXT(); }
            uint32_t *st_acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool enable = slot_bool(vm, ins->b);
            uint32_t time_on = const_u(vm, ins->c);
            uint32_t time_off = const_u(vm, (uint16_t)(ins->c+1));
            bool on = (*st_on != 0);
            uint32_t accum = st_acc ? *st_acc : 0u;
            if (!enable) { on = false; accum = 0u; }
            else {
                if (!on && accum == 0u) { on = true; }
                accum = accum_add_us(accum, dt_us);
                if (on) { if (accum >= time_on) { on = false; accum = 0u; } }
                else { if (accum >= time_off) { on = true; accum = 0u; } }
            }
            *st_on = on ? 1u : 0u;
            if (st_acc) *st_acc = accum;
            set_fx(vm, ins->dst, on ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_CHANGED: {
            uint32_t *has = state_u(vm, ins->a);
            if (!has) { set_fx(vm, ins->dst, 0); NEXT(); }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            ccvm_fx_t threshold = const_fx(vm, ins->c);
            uint32_t time_on = const_u(vm, ins->flags);
            uint32_t *prevp = state_u(vm, (uint16_t)(ins->a+1));
            uint32_t *outp = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t *accp = state_u(vm, (uint16_t)(ins->a+3));
            ccvm_fx_t prev = prevp ? (ccvm_fx_t)(*prevp) : 0;
            uint32_t out = outp ? *outp : 0u;
            uint32_t accum = accp ? *accp : 0u;
            if (*has) {
                ccvm_fx_t delta = ccvm_fx_sub(x, prev);
                delta = ccvm_fx_abs(delta);
                if (delta >= threshold) { accum = time_on; out = 1u; }
            } else {
                *has = 1u;
            }
            if (prevp) *prevp = (uint32_t)x;
            if (out) {
                if (accum > dt_us) { accum -= dt_us; }
                else { accum = 0u; out = 0u; }
            }
            if (outp) *outp = out;
            if (accp) *accp = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } NEXT();
        L_CCVM_OP_TABLE1D: {
            uint16_t tidx = ins->b;
            if (tidx >= p->header->table_count) { set_fx(vm, ins->dst, 0); NEXT(); }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            if (t->x_count == 0) { set_fx(vm, ins->dst, 0); NEXT(); }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)t->x_count;
            uint32_t y_end = (uint32_t)t->z_offset + (uint32_t)t->x_count;
            if (x_end > p->table_data_count || y_end > p->table_data_count) { set_fx(vm, ins->dst, 0); NEXT(); }
            const ccvm_fx_t *xs = p->table_data + t->x_offset;
            const ccvm_fx_t *ys = p->table_data + t->z_offset;
            set_fx(vm, ins->dst, table1d_lookup(xs, ys, t->x_count, slot_fx(vm,ins->a)));
        } NEXT();
        L_CCVM_OP_TABLE2D: {
            uint16_t tidx = ins->c;
            if (tidx >= p->header->table_count) { set_fx(vm, ins->dst, 0); NEXT(); }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            uint16_t nx = t->x_count, ny = t->y_count;
            if (nx == 0 || ny == 0) { set_fx(vm, ins->dst, 0); NEXT(); }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)nx;
            uint32_t y_end = (uint32_t)t->y_offset + (uint32_t)ny;
            uint32_t z_end = (uint32_t)t->z_offset + (uint32_t)nx * (uint32_t)ny;
            if (x_end > p->table_data_count || y_end > p->table_data_count || z_end > p->table_data_count) { set_fx(vm, ins->dst, 0); NEXT(); }
            const ccvm_fx_t *xs = p->table_data + t->x_offset;
            const ccvm_fx_t *ys = p->table_data + t->y_offset;
            const ccvm_fx_t *zs = p->table_data + t->z_offset;
            ccvm_fx_t x = slot_fx(vm,ins->a);
            ccvm_fx_t y = slot_fx(vm,ins->b);
            uint16_t xi0=0, xi1=0, yi0=0, yi1=0; ccvm_fx_t tx=0, ty=0;
            if (x <= xs[0]) { xi0=xi1=0; tx=0; } else if (x >= xs[nx-1]) { xi0=xi1=nx-1; tx=0; }
            else { for (uint16_t k=0;k+1<nx;k++){ if(x>=xs[k]&&x<=xs[k+1]){ xi0=k; xi1=k+1; tx=ccvm_fx_div(ccvm_fx_sub(x,xs[k]), ccvm_fx_sub(xs[k+1],xs[k])); break; } } }
            if (y <= ys[0]) { yi0=yi1=0; ty=0; } else if (y >= ys[ny-1]) { yi0=yi1=ny-1; ty=0; }
            else { for (uint16_t k=0;k+1<ny;k++){ if(y>=ys[k]&&y<=ys[k+1]){ yi0=k; yi1=k+1; ty=ccvm_fx_div(ccvm_fx_sub(y,ys[k]), ccvm_fx_sub(ys[k+1],ys[k])); break; } } }
            ccvm_fx_t z00 = zs[yi0*nx + xi0];
            ccvm_fx_t z10 = zs[yi0*nx + xi1];
            ccvm_fx_t z01 = zs[yi1*nx + xi0];
            ccvm_fx_t z11 = zs[yi1*nx + xi1];
            ccvm_fx_t z0 = ccvm_fx_add(z00, ccvm_fx_mul(tx, ccvm_fx_sub(z10,z00)));
            ccvm_fx_t z1 = ccvm_fx_add(z01, ccvm_fx_mul(tx, ccvm_fx_sub(z11,z01)));
            set_fx(vm, ins->dst, ccvm_fx_add(z0, ccvm_fx_mul(ty, ccvm_fx_sub(z1,z0))));
        } NEXT();
        L_CCVM_OP_FX_SHL: { set_fx(vm, ins->dst, ccvm_fx_shl_sat(slot_fx(vm,ins->a), ins->flags)); } NEXT();
        L_CCVM_OP_FX_SHR: { set_fx(vm, ins->dst, ccvm_fx_shr_round(slot_fx(vm,ins->a), ins->flags)); } NEXT();
        L_CCVM_OP_FX_MUL_SHIFT: { set_fx(vm, ins->dst, ccvm_fx_mul_shift(slot_fx(vm,ins->a), slot_fx(vm,ins->b), ins->flags)); } NEXT();
        L_CCVM_OP_FX_DIV_SHIFT: { set_fx(vm, ins->dst, ccvm_fx_div_shift(slot_fx(vm,ins->a), slot_fx(vm,ins->b), ins->flags)); } NEXT();
        L_CCVM_OP_ADD_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a+b)); } NEXT();
        L_CCVM_OP_SUB_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a-b)); } NEXT();
        L_CCVM_OP_MUL_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a*b)); } NEXT();
        L_CCVM_OP_CMP_LT_I32: { set_fx(vm,ins->dst, (slot_i(vm,ins->a) < slot_i(vm,ins->b)) ? CCVM_FX_ONE : 0); } NEXT();
        L_CCVM_OP_CMP_EQ_I32: { set_fx(vm,ins->dst, (slot_i(vm,ins->a) == slot_i(vm,ins->b)) ? CCVM_FX_ONE : 0); } NEXT();
        L_CCVM_OP_I32_TO_FX: { set_fx(vm,ins->dst, ccvm_fx_from_int(slot_i(vm,ins->a))); } NEXT();
        L_CCVM_OP_FX_TO_I32: { set_i(vm,ins->dst, ccvm_fx_to_int(slot_fx(vm,ins->a))); } NEXT();
        L_CCVM_OP_MOD: { ccvm_fx_t b=slot_fx(vm,ins->b); set_fx(vm,ins->dst, b!=0 ? (slot_fx(vm,ins->a) % b) : 0); } NEXT();
        L_CCVM_OP_DIV_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a/b : 0); } NEXT();
        L_CCVM_OP_MOD_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a%b : 0); } NEXT();
        L_CCVM_OP_SHL: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a<<sh)); } NEXT();
        L_CCVM_OP_SHR: { int32_t a=slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a>>sh)); } NEXT();
        L_CCVM_OP_BIT_AND: { set_i(vm,ins->dst, slot_i(vm,ins->a) & slot_i(vm,ins->b)); } NEXT();
        L_CCVM_OP_BIT_OR: { set_i(vm,ins->dst, slot_i(vm,ins->a) | slot_i(vm,ins->b)); } NEXT();
        L_CCVM_OP_BIT_XOR: { set_i(vm,ins->dst, slot_i(vm,ins->a) ^ slot_i(vm,ins->b)); } NEXT();
        L_CCVM_OP_BIT_NOT: { set_i(vm,ins->dst, ~slot_i(vm,ins->a)); } NEXT();
        L_CCVM_OP_CLAMP_I32: { int32_t x=slot_i(vm,ins->a), lo=slot_i(vm,ins->b), hi=slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,x); } NEXT();
        L_CCVM_OP_IN_RANGE: { ccvm_fx_t x=slot_fx(vm,ins->a), lo=slot_fx(vm,ins->b), hi=slot_fx(vm,ins->c); set_fx(vm,ins->dst,(x>=lo && x<=hi)?CCVM_FX_ONE:0); } NEXT();
        L_CCVM_OP_SLEW: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); NEXT(); }
            ccvm_fx_t cur = (ccvm_fx_t)(*st);
            ccvm_fx_t target = slot_fx(vm, ins->b);
            ccvm_fx_t up = const_fx(vm, ins->c);
            ccvm_fx_t down = const_fx(vm, ins->flags);
            ccvm_fx_t maxup = ccvm_fx_rate_ms(up, dt_us);
            ccvm_fx_t maxdown = ccvm_fx_rate_ms(down, dt_us);
            ccvm_fx_t delta = ccvm_fx_sub(target, cur);
            if (delta > maxup) { cur = ccvm_fx_add(cur, maxup); }
            else if (delta < ccvm_fx_neg(maxdown)) { cur = ccvm_fx_sub(cur, maxdown); }
            else { cur = target; }
            *st = (uint32_t)cur;
            set_fx(vm, ins->dst, cur);
        } NEXT();
        L_CCVM_OP_MIN_HOLD: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); NEXT(); }
            uint32_t *has = state_u(vm, (uint16_t)(ins->a + 1));
            ccvm_fx_t x = slot_fx(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            ccvm_fx_t v = (ccvm_fx_t)(*st);
            bool inited = has ? (*has != 0) : (*st != 0);
            if (reset || !inited) { v = x; if (has) *has = 1u; else *st = 1u; }
            else if (x < v) { v = x; }
            if (has) *st = (uint32_t)v;
            set_fx(vm, ins->dst, v);
        } NEXT();
        L_CCVM_OP_MAX_HOLD: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); NEXT(); }
            uint32_t *has = state_u(vm, (uint16_t)(ins->a + 1));
            ccvm_fx_t x = slot_fx(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            ccvm_fx_t v = (ccvm_fx_t)(*st);
            bool inited = has ? (*has != 0) : (*st != 0);
            if (reset || !inited) { v = x; if (has) *has = 1u; else *st = 1u; }
            else if (x > v) { v = x; }
            if (has) *st = (uint32_t)v;
            set_fx(vm, ins->dst, v);
        } NEXT();
        L_CCVM_OP_COUNTER: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); NEXT(); }
            bool inc = slot_bool(vm, ins->b);
            bool dec = slot_bool(vm, ins->c);
            bool reset = slot_bool(vm, ins->flags);
            uint32_t v = *st;
            if (reset) v = 0u; else { if (inc) v++; if (dec) v--; }
            *st = v; set_i(vm,ins->dst,(int32_t)v);
        } NEXT();
        L_CCVM_OP_TIMER_US: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); NEXT(); }
            bool run = slot_bool(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            uint32_t acc = *st;
            if (reset) { acc = 0u; } else if (run) { acc = accum_add_us(acc, dt_us); }
            *st = acc;
            set_i(vm, ins->dst, (int32_t)acc);
        } NEXT();
        L_CCVM_OP_LPF_1P: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); NEXT(); }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            uint32_t tau_us = const_u(vm, ins->c);
            ccvm_fx_t alpha = ccvm_fx_lpf_alpha(tau_us, dt_us);
            ccvm_fx_t y = (ccvm_fx_t)(*st);
            y = ccvm_fx_add(y, ccvm_fx_mul(ccvm_fx_sub(x, y), alpha));
            *st = (uint32_t)y;
            set_fx(vm, ins->dst, y);
        } NEXT();
        L_CCVM_OP_INIT_STATE: {
            if (vm && vm->program && vm->program->header && vm->state && vm->slots) {
                const ccvm_header_t *h = vm->program->header;
                if (ins->dst < h->state_words && ins->a < h->state_words && ins->b < h->slot_count) {
                    if (vm->state[ins->dst] == 0) {
                        vm->state[ins->a] = vm->slots[ins->b].u;
                        vm->state[ins->dst] = 1;
                    }
                }
            }
        } NEXT();
        L_CCVM_OP_DIV_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(b != 0u ? a / b : 0u)); } NEXT();
        L_CCVM_OP_MOD_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(b != 0u ? a % b : 0u)); } NEXT();
        L_CCVM_OP_SHR_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a >> sh)); } NEXT();
        L_CCVM_OP_CMP_LT_U32: { set_fx(vm,ins->dst, ((uint32_t)slot_i(vm,ins->a) < (uint32_t)slot_i(vm,ins->b)) ? CCVM_FX_ONE:0); } NEXT();
        L_CCVM_OP_CLAMP_U32: { uint32_t x=(uint32_t)slot_i(vm,ins->a), lo=(uint32_t)slot_i(vm,ins->b), hi=(uint32_t)slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,(int32_t)x); } NEXT();
        L_CCVM_OP_U32_TO_FX: { set_fx(vm,ins->dst, ccvm_fx_from_u32((uint32_t)slot_i(vm,ins->a))); } NEXT();
        L_CCVM_OP_FX_TO_U32: { set_i(vm,ins->dst, (int32_t)ccvm_fx_to_u32(slot_fx(vm,ins->a))); } NEXT();
#undef NEXT
#pragma GCC diagnostic pop
    }
#else
    for (uint16_t i = 0; i < p->header->instr_count; i++) {
        const ccvm_instr_t *ins = &p->instrs[i];
        CCVM_HOOK_INSTR(vm, i, ins);
        switch (ins->op) {
        case CCVM_OP_END: CCVM_HOOK_EVAL_END(vm); return;
        case CCVM_OP_CONST: set_fx(vm, ins->dst, const_fx(vm, ins->a)); break;
        case CCVM_OP_LOAD_INPUT: set_fx(vm, ins->dst, slot_fx(vm, ins->a)); break;
        case CCVM_OP_STORE_OUTPUT: set_fx(vm, ins->b, slot_fx(vm, ins->a)); break;
        case CCVM_OP_ADD: set_fx(vm, ins->dst, ccvm_fx_add(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_SUB: set_fx(vm, ins->dst, ccvm_fx_sub(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_MUL: set_fx(vm, ins->dst, ccvm_fx_mul(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_DIV: { ccvm_fx_t d = slot_fx(vm,ins->b); set_fx(vm, ins->dst, d != 0 ? ccvm_fx_div(slot_fx(vm,ins->a), d) : 0); } break;
        case CCVM_OP_NEG: set_fx(vm, ins->dst, ccvm_fx_neg(slot_fx(vm,ins->a))); break;
        case CCVM_OP_ABS: set_fx(vm, ins->dst, ccvm_fx_abs(slot_fx(vm,ins->a))); break;
        case CCVM_OP_MIN: set_fx(vm, ins->dst, ccvm_fx_min(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_MAX: set_fx(vm, ins->dst, ccvm_fx_max(slot_fx(vm,ins->a), slot_fx(vm,ins->b))); break;
        case CCVM_OP_CLAMP: set_fx(vm, ins->dst, ccvm_fx_clamp(slot_fx(vm,ins->a), slot_fx(vm,ins->b), slot_fx(vm,ins->c))); break;
        case CCVM_OP_SCALE: set_fx(vm, ins->dst, ccvm_fx_add(ccvm_fx_mul(slot_fx(vm,ins->a), const_fx(vm,ins->b)), const_fx(vm,ins->c))); break;
        case CCVM_OP_CMP_EQ: set_fx(vm, ins->dst, slot_fx(vm,ins->a) == slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_NE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) != slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_LT: set_fx(vm, ins->dst, slot_fx(vm,ins->a) <  slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_LE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) <= slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_GT: set_fx(vm, ins->dst, slot_fx(vm,ins->a) >  slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_CMP_GE: set_fx(vm, ins->dst, slot_fx(vm,ins->a) >= slot_fx(vm,ins->b) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_AND: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) && slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_OR: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) || slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_XOR: set_fx(vm, ins->dst, (slot_bool(vm,ins->a) != slot_bool(vm,ins->b)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_NOT: set_fx(vm, ins->dst, (!slot_bool(vm,ins->a)) ? CCVM_FX_ONE : 0); break;
        case CCVM_OP_MUX: set_fx(vm, ins->dst, slot_bool(vm,ins->a) ? slot_fx(vm,ins->c) : slot_fx(vm,ins->b)); break;
        case CCVM_OP_HYST: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            ccvm_fx_t upper = const_fx(vm, ins->c);
            ccvm_fx_t lower = const_fx(vm, ins->flags & 0x7FFFu);
            bool polarity = (ins->flags & 0x8000u) != 0;
            uint32_t out = *st;
            if (polarity) { if (x >= upper) out = 1u; else if (x <= lower) out = 0u; }
            else { if (x <= lower) out = 1u; else if (x >= upper) out = 0u; }
            *st = out;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_EDGE_RISE: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool inp = slot_bool(vm, ins->b);
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            set_fx(vm, ins->dst, (inp && !prev) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_EDGE_FALL: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool inp = slot_bool(vm, ins->b);
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            set_fx(vm, ins->dst, (!inp && prev) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_DELAY_ON: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_bool(vm, ins->b);
            uint32_t delay_us = const_u(vm, ins->c);
            uint32_t accum = acc ? *acc : 0u;
            bool out = (*st != 0);
            if (inp) { accum = accum_add_us(accum, dt_us); if (accum >= delay_us) out = true; }
            else { accum = 0u; out = false; }
            *st = out ? 1u : 0u;
            if (acc) *acc = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_DELAY_OFF: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_bool(vm, ins->b);
            uint32_t delay_us = const_u(vm, ins->c);
            uint32_t accum = acc ? *acc : 0u;
            bool out = (*st != 0);
            if (inp) { out = true; accum = 0u; }
            else if (out) { accum = accum_add_us(accum, dt_us); if (accum >= delay_us) { out = false; accum = 0u; } }
            *st = out ? 1u : 0u;
            if (acc) *acc = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_SR_LATCH: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool setv = slot_bool(vm, ins->b);
            bool rst  = slot_bool(vm, ins->c);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (setv && rst) *st = 0u;
            set_fx(vm, ins->dst, (*st) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_TOGGLE: {
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *prev = state_u(vm, (uint16_t)(ins->a + 1));
            if (!st) { set_fx(vm, ins->dst, 0); break; }
            bool trig = slot_bool(vm, ins->b);
            bool setv = slot_bool(vm, ins->c);
            bool rst  = slot_bool(vm, ins->flags);
            bool prev_trig = prev ? (*prev != 0) : false;
            if (trig && !prev_trig) *st = (*st ? 0u : 1u);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (prev) *prev = trig ? 1u : 0u;
            set_fx(vm, ins->dst, (*st) ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_PULSE: {
            uint32_t *st_prev = state_u(vm, ins->a);
            if (!st_prev) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *st_rem  = state_u(vm, (uint16_t)(ins->a + 1));
            uint32_t *st_on   = state_u(vm, (uint16_t)(ins->a + 2));
            uint32_t *st_acc  = state_u(vm, (uint16_t)(ins->a + 3));
            bool trig = slot_bool(vm, ins->b);
            uint32_t count = const_u(vm, ins->c);
            uint32_t time_on = const_u(vm, (uint16_t)(ins->c+1));
            uint32_t time_off = const_u(vm, (uint16_t)(ins->c+2));
            uint32_t flagsv = const_u(vm, (uint16_t)(ins->c+3));
            bool retrigger = (flagsv & 1u) != 0;
            bool rising = (flagsv & 2u) != 0;
            bool prev_trig = (*st_prev != 0);
            *st_prev = trig ? 1u : 0u;
            bool edge = rising ? (trig && !prev_trig) : (!trig && prev_trig);
            uint32_t remaining = st_rem ? *st_rem : 0u;
            bool phase_on = st_on ? (*st_on != 0) : false;
            uint32_t accum = st_acc ? *st_acc : 0u;
            if (edge) {
                if (retrigger || remaining == 0u) {
                    remaining = count > 0u ? count : 1u;
                    accum = 0u;
                    phase_on = true;
                }
            }
            if (remaining > 0u) {
                accum = accum_add_us(accum, dt_us);
                if (phase_on) {
                    if (accum >= time_on) { phase_on = false; accum = 0u; remaining--; if (remaining == 0u) { remaining = 0u; accum = 0u; } }
                } else {
                    if (accum >= time_off) { phase_on = true; accum = 0u; }
                }
            } else { phase_on = false; accum = 0u; }
            if (st_rem) *st_rem = remaining;
            if (st_on) *st_on = phase_on ? 1u : 0u;
            if (st_acc) *st_acc = accum;
            set_fx(vm, ins->dst, phase_on ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_FLASH: {
            uint32_t *st_on = state_u(vm, ins->a);
            if (!st_on) { set_fx(vm, ins->dst, 0); break; }
            uint32_t *st_acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool enable = slot_bool(vm, ins->b);
            uint32_t time_on = const_u(vm, ins->c);
            uint32_t time_off = const_u(vm, (uint16_t)(ins->c+1));
            bool on = (*st_on != 0);
            uint32_t accum = st_acc ? *st_acc : 0u;
            if (!enable) { on = false; accum = 0u; }
            else {
                if (!on && accum == 0u) { on = true; }
                accum = accum_add_us(accum, dt_us);
                if (on) { if (accum >= time_on) { on = false; accum = 0u; } }
                else { if (accum >= time_off) { on = true; accum = 0u; } }
            }
            *st_on = on ? 1u : 0u;
            if (st_acc) *st_acc = accum;
            set_fx(vm, ins->dst, on ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_CHANGED: {
            uint32_t *has = state_u(vm, ins->a);
            if (!has) { set_fx(vm, ins->dst, 0); break; }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            ccvm_fx_t threshold = const_fx(vm, ins->c);
            uint32_t time_on = const_u(vm, ins->flags);
            uint32_t *prevp = state_u(vm, (uint16_t)(ins->a+1));
            uint32_t *outp = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t *accp = state_u(vm, (uint16_t)(ins->a+3));
            ccvm_fx_t prev = prevp ? (ccvm_fx_t)(*prevp) : 0;
            uint32_t out = outp ? *outp : 0u;
            uint32_t accum = accp ? *accp : 0u;
            if (*has) {
                ccvm_fx_t delta = ccvm_fx_sub(x, prev);
                delta = ccvm_fx_abs(delta);
                if (delta >= threshold) { accum = time_on; out = 1u; }
            } else {
                *has = 1u;
            }
            if (prevp) *prevp = (uint32_t)x;
            if (out) {
                if (accum > dt_us) { accum -= dt_us; }
                else { accum = 0u; out = 0u; }
            }
            if (outp) *outp = out;
            if (accp) *accp = accum;
            set_fx(vm, ins->dst, out ? CCVM_FX_ONE : 0);
        } break;
        case CCVM_OP_TABLE1D: {
            uint16_t tidx = ins->b;
            if (tidx >= p->header->table_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            if (t->x_count == 0) { set_fx(vm, ins->dst, 0); break; }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)t->x_count;
            uint32_t y_end = (uint32_t)t->z_offset + (uint32_t)t->x_count;
            if (x_end > p->table_data_count || y_end > p->table_data_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_fx_t *xs = p->table_data + t->x_offset;
            const ccvm_fx_t *ys = p->table_data + t->z_offset;
            set_fx(vm, ins->dst, table1d_lookup(xs, ys, t->x_count, slot_fx(vm,ins->a)));
        } break;
        case CCVM_OP_TABLE2D: {
            uint16_t tidx = ins->c;
            if (tidx >= p->header->table_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            uint16_t nx = t->x_count, ny = t->y_count;
            if (nx == 0 || ny == 0) { set_fx(vm, ins->dst, 0); break; }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)nx;
            uint32_t y_end = (uint32_t)t->y_offset + (uint32_t)ny;
            uint32_t z_end = (uint32_t)t->z_offset + (uint32_t)nx * (uint32_t)ny;
            if (x_end > p->table_data_count || y_end > p->table_data_count || z_end > p->table_data_count) { set_fx(vm, ins->dst, 0); break; }
            const ccvm_fx_t *xs = p->table_data + t->x_offset;
            const ccvm_fx_t *ys = p->table_data + t->y_offset;
            const ccvm_fx_t *zs = p->table_data + t->z_offset;
            ccvm_fx_t x = slot_fx(vm,ins->a);
            ccvm_fx_t y = slot_fx(vm,ins->b);
            uint16_t xi0=0, xi1=0, yi0=0, yi1=0; ccvm_fx_t tx=0, ty=0;
            if (x <= xs[0]) { xi0=xi1=0; tx=0; } else if (x >= xs[nx-1]) { xi0=xi1=nx-1; tx=0; }
            else { for (uint16_t k=0;k+1<nx;k++){ if(x>=xs[k]&&x<=xs[k+1]){ xi0=k; xi1=k+1; tx=ccvm_fx_div(ccvm_fx_sub(x,xs[k]), ccvm_fx_sub(xs[k+1],xs[k])); break; } } }
            if (y <= ys[0]) { yi0=yi1=0; ty=0; } else if (y >= ys[ny-1]) { yi0=yi1=ny-1; ty=0; }
            else { for (uint16_t k=0;k+1<ny;k++){ if(y>=ys[k]&&y<=ys[k+1]){ yi0=k; yi1=k+1; ty=ccvm_fx_div(ccvm_fx_sub(y,ys[k]), ccvm_fx_sub(ys[k+1],ys[k])); break; } } }
            ccvm_fx_t z00 = zs[yi0*nx + xi0];
            ccvm_fx_t z10 = zs[yi0*nx + xi1];
            ccvm_fx_t z01 = zs[yi1*nx + xi0];
            ccvm_fx_t z11 = zs[yi1*nx + xi1];
            ccvm_fx_t z0 = ccvm_fx_add(z00, ccvm_fx_mul(tx, ccvm_fx_sub(z10,z00)));
            ccvm_fx_t z1 = ccvm_fx_add(z01, ccvm_fx_mul(tx, ccvm_fx_sub(z11,z01)));
            set_fx(vm, ins->dst, ccvm_fx_add(z0, ccvm_fx_mul(ty, ccvm_fx_sub(z1,z0))));
        } break;
        case CCVM_OP_FX_SHL: { set_fx(vm, ins->dst, ccvm_fx_shl_sat(slot_fx(vm,ins->a), ins->flags)); } break;
        case CCVM_OP_FX_SHR: { set_fx(vm, ins->dst, ccvm_fx_shr_round(slot_fx(vm,ins->a), ins->flags)); } break;
        case CCVM_OP_FX_MUL_SHIFT: { set_fx(vm, ins->dst, ccvm_fx_mul_shift(slot_fx(vm,ins->a), slot_fx(vm,ins->b), ins->flags)); } break;
        case CCVM_OP_FX_DIV_SHIFT: { set_fx(vm, ins->dst, ccvm_fx_div_shift(slot_fx(vm,ins->a), slot_fx(vm,ins->b), ins->flags)); } break;
        case CCVM_OP_ADD_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a+b)); } break;
        case CCVM_OP_SUB_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a-b)); } break;
        case CCVM_OP_MUL_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a*b)); } break;
        case CCVM_OP_CMP_LT_I32: { set_fx(vm,ins->dst, (slot_i(vm,ins->a) < slot_i(vm,ins->b)) ? CCVM_FX_ONE : 0); } break;
        case CCVM_OP_CMP_EQ_I32: { set_fx(vm,ins->dst, (slot_i(vm,ins->a) == slot_i(vm,ins->b)) ? CCVM_FX_ONE : 0); } break;
        case CCVM_OP_I32_TO_FX: { set_fx(vm,ins->dst, ccvm_fx_from_int(slot_i(vm,ins->a))); } break;
        case CCVM_OP_FX_TO_I32: { set_i(vm,ins->dst, ccvm_fx_to_int(slot_fx(vm,ins->a))); } break;
        case CCVM_OP_MOD: { ccvm_fx_t b=slot_fx(vm,ins->b); set_fx(vm,ins->dst, b!=0 ? (slot_fx(vm,ins->a) % b) : 0); } break;
        case CCVM_OP_DIV_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a/b : 0); } break;
        case CCVM_OP_MOD_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a%b : 0); } break;
        case CCVM_OP_SHL: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a<<sh)); } break;
        case CCVM_OP_SHR: { int32_t a=slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a>>sh)); } break;
        case CCVM_OP_BIT_AND: { set_i(vm,ins->dst, slot_i(vm,ins->a) & slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_OR: { set_i(vm,ins->dst, slot_i(vm,ins->a) | slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_XOR: { set_i(vm,ins->dst, slot_i(vm,ins->a) ^ slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_NOT: { set_i(vm,ins->dst, ~slot_i(vm,ins->a)); } break;
        case CCVM_OP_CLAMP_I32: { int32_t x=slot_i(vm,ins->a), lo=slot_i(vm,ins->b), hi=slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,x); } break;
        case CCVM_OP_IN_RANGE: { ccvm_fx_t x=slot_fx(vm,ins->a), lo=slot_fx(vm,ins->b), hi=slot_fx(vm,ins->c); set_fx(vm,ins->dst,(x>=lo && x<=hi)?CCVM_FX_ONE:0); } break;
        case CCVM_OP_SLEW: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            ccvm_fx_t cur = (ccvm_fx_t)(*st);
            ccvm_fx_t target = slot_fx(vm, ins->b);
            ccvm_fx_t up = const_fx(vm, ins->c);
            ccvm_fx_t down = const_fx(vm, ins->flags);
            ccvm_fx_t maxup = ccvm_fx_rate_ms(up, dt_us);
            ccvm_fx_t maxdown = ccvm_fx_rate_ms(down, dt_us);
            ccvm_fx_t delta = ccvm_fx_sub(target, cur);
            if (delta > maxup) { cur = ccvm_fx_add(cur, maxup); }
            else if (delta < ccvm_fx_neg(maxdown)) { cur = ccvm_fx_sub(cur, maxdown); }
            else { cur = target; }
            *st = (uint32_t)cur;
            set_fx(vm, ins->dst, cur);
        } break;
        case CCVM_OP_MIN_HOLD: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            uint32_t *has = state_u(vm, (uint16_t)(ins->a + 1));
            ccvm_fx_t x = slot_fx(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            ccvm_fx_t v = (ccvm_fx_t)(*st);
            bool inited = has ? (*has != 0) : (*st != 0);
            if (reset || !inited) { v = x; if (has) *has = 1u; else *st = 1u; }
            else if (x < v) { v = x; }
            if (has) *st = (uint32_t)v;
            set_fx(vm, ins->dst, v);
        } break;
        case CCVM_OP_MAX_HOLD: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            uint32_t *has = state_u(vm, (uint16_t)(ins->a + 1));
            ccvm_fx_t x = slot_fx(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            ccvm_fx_t v = (ccvm_fx_t)(*st);
            bool inited = has ? (*has != 0) : (*st != 0);
            if (reset || !inited) { v = x; if (has) *has = 1u; else *st = 1u; }
            else if (x > v) { v = x; }
            if (has) *st = (uint32_t)v;
            set_fx(vm, ins->dst, v);
        } break;
        case CCVM_OP_COUNTER: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            bool inc = slot_bool(vm, ins->b);
            bool dec = slot_bool(vm, ins->c);
            bool reset = slot_bool(vm, ins->flags);
            uint32_t v = *st;
            if (reset) v = 0u; else { if (inc) v++; if (dec) v--; }
            *st = v; set_i(vm,ins->dst,(int32_t)v);
        } break;
        case CCVM_OP_TIMER_US: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            bool run = slot_bool(vm, ins->b);
            bool reset = slot_bool(vm, ins->c);
            uint32_t acc = *st;
            if (reset) { acc = 0u; } else if (run) { acc = accum_add_us(acc, dt_us); }
            *st = acc;
            set_i(vm, ins->dst, (int32_t)acc);
        } break;
        case CCVM_OP_LPF_1P: {
            uint32_t *st = state_u(vm, ins->a);
            if(!st){ set_fx(vm,ins->dst,0); break; }
            ccvm_fx_t x = slot_fx(vm, ins->b);
            uint32_t tau_us = const_u(vm, ins->c);
            ccvm_fx_t alpha = ccvm_fx_lpf_alpha(tau_us, dt_us);
            ccvm_fx_t y = (ccvm_fx_t)(*st);
            y = ccvm_fx_add(y, ccvm_fx_mul(ccvm_fx_sub(x, y), alpha));
            *st = (uint32_t)y;
            set_fx(vm, ins->dst, y);
        } break;
        case CCVM_OP_INIT_STATE: {
            if (vm && vm->program && vm->program->header && vm->state && vm->slots) {
                const ccvm_header_t *h = vm->program->header;
                if (ins->dst < h->state_words && ins->a < h->state_words && ins->b < h->slot_count) {
                    if (vm->state[ins->dst] == 0) {
                        vm->state[ins->a] = vm->slots[ins->b].u;
                        vm->state[ins->dst] = 1;
                    }
                }
            }
        } break;
        case CCVM_OP_DIV_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(b != 0u ? a / b : 0u)); } break;
        case CCVM_OP_MOD_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(b != 0u ? a % b : 0u)); } break;
        case CCVM_OP_SHR_U32: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a >> sh)); } break;
        case CCVM_OP_CMP_LT_U32: { set_fx(vm,ins->dst, ((uint32_t)slot_i(vm,ins->a) < (uint32_t)slot_i(vm,ins->b)) ? CCVM_FX_ONE:0); } break;
        case CCVM_OP_CLAMP_U32: { uint32_t x=(uint32_t)slot_i(vm,ins->a), lo=(uint32_t)slot_i(vm,ins->b), hi=(uint32_t)slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,(int32_t)x); } break;
        case CCVM_OP_U32_TO_FX: { set_fx(vm,ins->dst, ccvm_fx_from_u32((uint32_t)slot_i(vm,ins->a))); } break;
        case CCVM_OP_FX_TO_U32: { set_i(vm,ins->dst, (int32_t)ccvm_fx_to_u32(slot_fx(vm,ins->a))); } break;
        default:
            break;
        }
    }
    CCVM_HOOK_EVAL_END(vm);
#endif
#endif
}
