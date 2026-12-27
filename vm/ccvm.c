#include "ccvm.h"
#include <stddef.h>
#include <math.h>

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
    out->table_data = (const float*)(p + off);
    out->table_data_count = (size - off) / (uint32_t)sizeof(float);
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
#define CCVM_HOOK_EVAL_BEGIN(vm, dt_ms) do { if ((vm)->hooks && (vm)->hooks->on_eval_begin) (vm)->hooks->on_eval_begin((vm)->hooks->user, (vm), (dt_ms)); } while(0)
#define CCVM_HOOK_INSTR(vm, pc, ins) do { if ((vm)->hooks && (vm)->hooks->on_instr) (vm)->hooks->on_instr((vm)->hooks->user, (vm), (pc), (ins)); } while(0)
#define CCVM_HOOK_EVAL_END(vm) do { if ((vm)->hooks && (vm)->hooks->on_eval_end) (vm)->hooks->on_eval_end((vm)->hooks->user, (vm)); } while(0)
#else
#define CCVM_HOOK_EVAL_BEGIN(vm, dt_ms) ((void)0)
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
static inline float slot_f(const ccvm_t *vm, uint16_t s) { return vm->slots[s].f; }
static inline void set_f(ccvm_t *vm, uint16_t s, float v) { vm->slots[s].f = v; }
static inline int32_t slot_i(const ccvm_t *vm, uint16_t s) { return vm->slots[s].i; }
static inline void set_i(ccvm_t *vm, uint16_t s, int32_t v) { vm->slots[s].i = v; }
static inline float const_f(const ccvm_t *vm, uint16_t idx) { return vm->program->consts[idx].f; }
static inline uint32_t *state_u(ccvm_t *vm, uint16_t idx) { return &vm->state[idx]; }
#else
static float slot_f(const ccvm_t *vm, uint16_t s) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return 0.0f;
    if (s >= vm->program->header->slot_count) return 0.0f;
    return vm->slots[s].f;
}
static void set_f(ccvm_t *vm, uint16_t s, float v) {
    if (!vm || !vm->slots || !vm->program || !vm->program->header) return;
    if (s >= vm->program->header->slot_count) return;
    vm->slots[s].f = v;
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
static float const_f(const ccvm_t *vm, uint16_t idx) {
    if (!vm || !vm->program || !vm->program->consts || !vm->program->header) return 0.0f;
    if (idx >= vm->program->header->const_count) return 0.0f;
    return vm->program->consts[idx].f;
}
static uint32_t *state_u(ccvm_t *vm, uint16_t idx) {
    if (!vm || !vm->state || !vm->program || !vm->program->header) return NULL;
    if (idx >= vm->program->header->state_words) return NULL;
    return &vm->state[idx];
}
#endif
static float state_f(ccvm_t *vm, uint16_t idx) {
    uint32_t *p = state_u(vm, idx);
    if (!p) return 0.0f;
    union { uint32_t u; float f; } v; v.u = *p; return v.f;
}
static void set_state_f(ccvm_t *vm, uint16_t idx, float val) {
    uint32_t *p = state_u(vm, idx);
    if (!p) return;
    union { uint32_t u; float f; } v; v.f = val; *p = v.u;
}

static float table1d_lookup(const float *xs, const float *ys, uint16_t n, float x) {
    if (n == 0) return 0.0f;
    if (x <= xs[0]) return ys[0];
    if (x >= xs[n-1]) return ys[n-1];
    for (uint16_t i = 0; i + 1 < n; i++) {
        float x0 = xs[i], x1 = xs[i+1];
        if (x >= x0 && x <= x1) {
            float t = (x - x0) / ((x1 - x0) + 0.0000001f);
            return ys[i] + t * (ys[i+1] - ys[i]);
        }
    }
    return ys[n-1];
}


#if defined(CCVM_THREADED_DISPATCH) && (defined(__GNUC__) || defined(__clang__))
#define CCVM_USE_THREADED 1
#else
#define CCVM_USE_THREADED 0
#endif

void ccvm_eval(ccvm_t *vm, float dt_ms) {
    if (!vm || !vm->program || !vm->program->header) return;
    const ccvm_program_t *p = vm->program;
    CCVM_HOOK_EVAL_BEGIN(vm, dt_ms);
#if CCVM_USE_THREADED
    {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
        static void *const jt[CCVM_OP_COUNT] = { &&L_CCVM_OP_END, &&L_CCVM_OP_CONST, &&L_CCVM_OP_LOAD_INPUT, &&L_CCVM_OP_STORE_OUTPUT, &&L_CCVM_OP_ADD, &&L_CCVM_OP_SUB, &&L_CCVM_OP_MUL, &&L_CCVM_OP_DIV, &&L_CCVM_OP_NEG, &&L_CCVM_OP_ABS, &&L_CCVM_OP_MIN, &&L_CCVM_OP_MAX, &&L_CCVM_OP_CLAMP, &&L_CCVM_OP_SCALE, &&L_CCVM_OP_CMP_EQ, &&L_CCVM_OP_CMP_NE, &&L_CCVM_OP_CMP_LT, &&L_CCVM_OP_CMP_LE, &&L_CCVM_OP_CMP_GT, &&L_CCVM_OP_CMP_GE, &&L_CCVM_OP_AND, &&L_CCVM_OP_OR, &&L_CCVM_OP_XOR, &&L_CCVM_OP_NOT, &&L_CCVM_OP_MUX, &&L_CCVM_OP_HYST, &&L_CCVM_OP_EDGE_RISE, &&L_CCVM_OP_EDGE_FALL, &&L_CCVM_OP_DELAY_ON, &&L_CCVM_OP_DELAY_OFF, &&L_CCVM_OP_SR_LATCH, &&L_CCVM_OP_TOGGLE, &&L_CCVM_OP_PULSE, &&L_CCVM_OP_FLASH, &&L_CCVM_OP_CHANGED, &&L_CCVM_OP_TABLE1D, &&L_CCVM_OP_TABLE2D, &&L_CCVM_OP_ADD_I32, &&L_CCVM_OP_SUB_I32, &&L_CCVM_OP_MUL_I32, &&L_CCVM_OP_CMP_LT_I32, &&L_CCVM_OP_CMP_EQ_I32, &&L_CCVM_OP_I32_TO_F32, &&L_CCVM_OP_F32_TO_I32, &&L_CCVM_OP_MOD, &&L_CCVM_OP_DIV_I32, &&L_CCVM_OP_MOD_I32, &&L_CCVM_OP_SHL, &&L_CCVM_OP_SHR, &&L_CCVM_OP_BIT_AND, &&L_CCVM_OP_BIT_OR, &&L_CCVM_OP_BIT_XOR, &&L_CCVM_OP_BIT_NOT, &&L_CCVM_OP_CLAMP_I32, &&L_CCVM_OP_IN_RANGE, &&L_CCVM_OP_SLEW, &&L_CCVM_OP_MIN_HOLD, &&L_CCVM_OP_MAX_HOLD, &&L_CCVM_OP_COUNTER, &&L_CCVM_OP_TIMER_MS, &&L_CCVM_OP_LPF_1P };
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
        L_CCVM_OP_CONST: set_f(vm, ins->dst, const_f(vm, ins->a)); NEXT();
        L_CCVM_OP_LOAD_INPUT: set_f(vm, ins->dst, slot_f(vm, ins->a)); NEXT();
        L_CCVM_OP_STORE_OUTPUT: set_f(vm, ins->b, slot_f(vm, ins->a)); NEXT();
        L_CCVM_OP_ADD: set_f(vm, ins->dst, slot_f(vm, ins->a) + slot_f(vm, ins->b)); NEXT();
        L_CCVM_OP_SUB: set_f(vm, ins->dst, slot_f(vm, ins->a) - slot_f(vm, ins->b)); NEXT();
        L_CCVM_OP_MUL: set_f(vm, ins->dst, slot_f(vm, ins->a) * slot_f(vm, ins->b)); NEXT();
        L_CCVM_OP_DIV: { float d = slot_f(vm, ins->b); set_f(vm, ins->dst, d != 0.0f ? slot_f(vm, ins->a) / d : 0.0f); } NEXT();
        L_CCVM_OP_NEG: set_f(vm, ins->dst, -slot_f(vm, ins->a)); NEXT();
        L_CCVM_OP_ABS: { float v = slot_f(vm, ins->a); set_f(vm, ins->dst, v < 0.0f ? -v : v); } NEXT();
        L_CCVM_OP_MIN: { float a=slot_f(vm,ins->a), b=slot_f(vm,ins->b); set_f(vm,ins->dst,a<b?a:b);} NEXT();
        L_CCVM_OP_MAX: { float a=slot_f(vm,ins->a), b=slot_f(vm,ins->b); set_f(vm,ins->dst,a>b?a:b);} NEXT();
        L_CCVM_OP_CLAMP: { float x=slot_f(vm,ins->a), lo=slot_f(vm,ins->b), hi=slot_f(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_f(vm,ins->dst,x);} NEXT();
        L_CCVM_OP_SCALE: set_f(vm, ins->dst, slot_f(vm,ins->a) * const_f(vm,ins->b) + const_f(vm,ins->c)); NEXT();
        L_CCVM_OP_CMP_EQ: set_f(vm,ins->dst, slot_f(vm,ins->a) == slot_f(vm,ins->b) ? 1.0f:0.0f); NEXT();
        L_CCVM_OP_CMP_NE: set_f(vm,ins->dst, slot_f(vm,ins->a) != slot_f(vm,ins->b) ? 1.0f:0.0f); NEXT();
        L_CCVM_OP_CMP_LT: set_f(vm,ins->dst, slot_f(vm,ins->a) <  slot_f(vm,ins->b) ? 1.0f:0.0f); NEXT();
        L_CCVM_OP_CMP_LE: set_f(vm,ins->dst, slot_f(vm,ins->a) <= slot_f(vm,ins->b) ? 1.0f:0.0f); NEXT();
        L_CCVM_OP_CMP_GT: set_f(vm,ins->dst, slot_f(vm,ins->a) >  slot_f(vm,ins->b) ? 1.0f:0.0f); NEXT();
        L_CCVM_OP_CMP_GE: set_f(vm,ins->dst, slot_f(vm,ins->a) >= slot_f(vm,ins->b) ? 1.0f:0.0f); NEXT();
        L_CCVM_OP_AND: set_f(vm,ins->dst,(slot_f(vm,ins->a)!=0.0f && slot_f(vm,ins->b)!=0.0f)?1.0f:0.0f); NEXT();
        L_CCVM_OP_OR:  set_f(vm,ins->dst,(slot_f(vm,ins->a)!=0.0f || slot_f(vm,ins->b)!=0.0f)?1.0f:0.0f); NEXT();
        L_CCVM_OP_XOR: set_f(vm,ins->dst,((slot_f(vm,ins->a)!=0.0f) != (slot_f(vm,ins->b)!=0.0f))?1.0f:0.0f); NEXT();
        L_CCVM_OP_NOT: set_f(vm,ins->dst,(slot_f(vm,ins->a)==0.0f)?1.0f:0.0f); NEXT();
        L_CCVM_OP_MUX: set_f(vm,ins->dst, (slot_f(vm,ins->a)!=0.0f) ? slot_f(vm,ins->c) : slot_f(vm,ins->b)); NEXT();

        L_CCVM_OP_HYST: {
            /* state: [out_bool_as_u32] */
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); NEXT(); }
            float x = slot_f(vm,ins->b);
            float upper = const_f(vm,ins->c);
            float lower = const_f(vm,ins->flags & 0x7FFF);
            bool polarity = (ins->flags & 0x8000) != 0;
            uint32_t out = *st;
            if (polarity) { if (x >= upper) out = 1; else if (x <= lower) out = 0; }
            else { if (x <= lower) out = 1; else if (x >= upper) out = 0; }
            *st = out;
            set_f(vm,ins->dst, out ? 1.0f : 0.0f);
        } NEXT();

        L_CCVM_OP_EDGE_RISE:
        L_CCVM_OP_EDGE_FALL: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); NEXT(); }
            bool inp = slot_f(vm,ins->b) != 0.0f;
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            bool out = (ins->op == CCVM_OP_EDGE_RISE) ? (inp && !prev) : (!inp && prev);
            set_f(vm,ins->dst,out ? 1.0f:0.0f);
        } NEXT();

        L_CCVM_OP_DELAY_ON:
        L_CCVM_OP_DELAY_OFF: {
            /* state layout: [out_bool, accum_bits] */
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); NEXT(); }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_f(vm,ins->b) != 0.0f;
            float tms = const_f(vm,ins->c);
            float accum = acc ? state_f(vm, (uint16_t)(ins->a+1)) : 0.0f;
            bool out = (*st != 0);
            if (ins->op == CCVM_OP_DELAY_ON) {
                if (inp) { accum += dt_ms; if (accum >= tms) out = true; }
                else { accum = 0.0f; out = false; }
            } else {
                if (inp) { out = true; accum = 0.0f; }
                else if (out) { accum += dt_ms; if (accum >= tms) { out = false; accum = 0.0f; } }
            }
            *st = out ? 1u : 0u;
            if (acc) set_state_f(vm, (uint16_t)(ins->a+1), accum);
            set_f(vm,ins->dst,out?1.0f:0.0f);
        } NEXT();

        L_CCVM_OP_SR_LATCH: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); NEXT(); }
            bool setv = slot_f(vm,ins->b) != 0.0f;
            bool rst  = slot_f(vm,ins->c) != 0.0f;
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (setv && rst) *st = 0u;
            set_f(vm,ins->dst, (*st)?1.0f:0.0f);
        } NEXT();

        L_CCVM_OP_TOGGLE: {
            /* state: [out_bool, prev_trig_bool] */
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *prev = state_u(vm, (uint16_t)(ins->a+1));
            if (!st) { set_f(vm,ins->dst,0); NEXT(); }
            bool trig = slot_f(vm,ins->b) != 0.0f;
            bool setv = slot_f(vm,ins->c) != 0.0f;
            bool rst  = slot_f(vm,ins->flags) != 0.0f;
            bool prev_trig = prev ? (*prev != 0) : false;
            if (trig && !prev_trig) *st = (*st ? 0u : 1u);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (prev) *prev = trig ? 1u : 0u;
            set_f(vm,ins->dst, (*st)?1.0f:0.0f);
        } NEXT();

        L_CCVM_OP_CHANGED: {
            /* state: [has_prev(u32), prev(f32 bits), out(u32), accum(f32 bits)] */
            uint32_t *has = state_u(vm, ins->a);
            if (!has) { set_f(vm,ins->dst,0); NEXT(); }
            float x = slot_f(vm,ins->b);
            float threshold = const_f(vm,ins->c);
            float time_on = const_f(vm,ins->flags);
            float prev = state_f(vm, (uint16_t)(ins->a+1));
            uint32_t *outp = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t out = outp ? *outp : 0u;
            float accum = state_f(vm, (uint16_t)(ins->a+3));
            if (*has) {
                float delta = x - prev; if (delta < 0) delta = -delta;
                if (delta >= threshold) { accum = time_on; out = 1; }
            } else {
                *has = 1u;
            }
            set_state_f(vm, (uint16_t)(ins->a+1), x);
            if (out) { accum -= dt_ms; if (accum <= 0.0f) { accum = 0.0f; out = 0; } }
            { uint32_t *op = state_u(vm, (uint16_t)(ins->a+2)); if (op) *op = out; }
            set_state_f(vm, (uint16_t)(ins->a+3), accum);
            set_f(vm,ins->dst,out?1.0f:0.0f);
        } NEXT();

        L_CCVM_OP_TABLE1D: {
            uint16_t tidx = ins->b;
            if (tidx >= p->header->table_count) { set_f(vm,ins->dst,0); NEXT(); }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            if (t->x_count == 0) { set_f(vm,ins->dst,0); NEXT(); }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)t->x_count;
            uint32_t y_end = (uint32_t)t->z_offset + (uint32_t)t->x_count;
            if (x_end > p->table_data_count || y_end > p->table_data_count) { set_f(vm,ins->dst,0); NEXT(); }
            const float *xs = p->table_data + t->x_offset;
            const float *ys = p->table_data + t->z_offset; /* y values stored in z_offset for 1D */
            float x = slot_f(vm,ins->a);
            set_f(vm,ins->dst, table1d_lookup(xs, ys, t->x_count, x));
        } NEXT();

        L_CCVM_OP_TABLE2D: {
            uint16_t tidx = ins->c;
            if (tidx >= p->header->table_count) { set_f(vm,ins->dst,0); NEXT(); }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            uint16_t nx = t->x_count, ny = t->y_count;
            if (nx == 0 || ny == 0) { set_f(vm,ins->dst,0); NEXT(); }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)nx;
            uint32_t y_end = (uint32_t)t->y_offset + (uint32_t)ny;
            uint32_t z_end = (uint32_t)t->z_offset + (uint32_t)nx * (uint32_t)ny;
            if (x_end > p->table_data_count || y_end > p->table_data_count || z_end > p->table_data_count) { set_f(vm,ins->dst,0); NEXT(); }
            const float *xs = p->table_data + t->x_offset;
            const float *ys = p->table_data + t->y_offset;
            const float *zs = p->table_data + t->z_offset;
            float x = slot_f(vm,ins->a);
            float y = slot_f(vm,ins->b);
            /* bilinear */
            uint16_t xi0=0, xi1=0, yi0=0, yi1=0; float tx=0, ty=0;
            if (x <= xs[0]) { xi0=xi1=0; tx=0; } else if (x >= xs[nx-1]) { xi0=xi1=nx-1; tx=0; }
            else { for (uint16_t k=0;k+1<nx;k++){ if(x>=xs[k]&&x<=xs[k+1]){xi0=k;xi1=k+1;tx=(x-xs[k])/((xs[k+1]-xs[k])+0.0000001f);break;} } }
            if (y <= ys[0]) { yi0=yi1=0; ty=0; } else if (y >= ys[ny-1]) { yi0=yi1=ny-1; ty=0; }
            else { for (uint16_t k=0;k+1<ny;k++){ if(y>=ys[k]&&y<=ys[k+1]){yi0=k;yi1=k+1;ty=(y-ys[k])/((ys[k+1]-ys[k])+0.0000001f);break;} } }
            float z00 = zs[yi0*nx + xi0];
            float z10 = zs[yi0*nx + xi1];
            float z01 = zs[yi1*nx + xi0];
            float z11 = zs[yi1*nx + xi1];
            float z0 = z00 + tx*(z10-z00);
            float z1 = z01 + tx*(z11-z01);
            set_f(vm,ins->dst, z0 + ty*(z1-z0));
        } NEXT();

        L_CCVM_OP_PULSE: {
            /* state: [prev_trig, remaining, phase_on, accum] */
            uint32_t *st_prev = state_u(vm, ins->a);
            if (!st_prev) { set_f(vm,ins->dst,0); NEXT(); }
            uint32_t *st_rem  = state_u(vm, (uint16_t)(ins->a+1));
            uint32_t *st_on   = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t *st_acc  = state_u(vm, (uint16_t)(ins->a+3));
            bool trig = slot_f(vm,ins->b) != 0.0f;
            float count_f = const_f(vm, ins->c);
            float time_on = const_f(vm, (uint16_t)(ins->c+1));
            float time_off = const_f(vm, (uint16_t)(ins->c+2));
            float flagsf = const_f(vm, (uint16_t)(ins->c+3));
            if (!(flagsf >= 0.0f)) flagsf = 0.0f; /* catches NaN and negative */
            if (flagsf > 4294967040.0f) flagsf = 4294967040.0f; /* max representable uint32 as float */
            uint32_t flagsv = (uint32_t)flagsf;
            bool retrigger = (flagsv & 1u) != 0;
            bool rising = (flagsv & 2u) != 0;
            bool prev_trig = (*st_prev != 0);
            *st_prev = trig ? 1u : 0u;
            bool edge = rising ? (trig && !prev_trig) : (!trig && prev_trig);
            float remaining = st_rem ? state_f(vm,(uint16_t)(ins->a+1)) : 0.0f;
            bool phase_on = st_on ? (*st_on != 0) : false;
            float accum = st_acc ? state_f(vm,(uint16_t)(ins->a+3)) : 0.0f;
            if (edge) {
                if (retrigger || remaining <= 0.0f) {
                    remaining = count_f; accum = 0.0f; phase_on = true;
                }
            }
            if (remaining > 0.0f) {
                accum += dt_ms;
                if (phase_on) {
                    if (accum >= time_on) { phase_on = false; accum = 0.0f; remaining -= 1.0f; if (remaining <= 0.0f) { remaining = 0.0f; accum = 0.0f; } }
                } else {
                    if (accum >= time_off) { phase_on = true; accum = 0.0f; }
                }
            } else { phase_on = false; accum = 0.0f; }
            if (st_rem) set_state_f(vm,(uint16_t)(ins->a+1), remaining);
            if (st_on) *st_on = phase_on ? 1u : 0u;
            if (st_acc) set_state_f(vm,(uint16_t)(ins->a+3), accum);
            set_f(vm,ins->dst, phase_on ? 1.0f : 0.0f);
        } NEXT();

        L_CCVM_OP_FLASH: {
            /* state: [phase (0=idle, 1=on, 2=off), accum] */
            uint32_t *st_on = state_u(vm, ins->a);
            if (!st_on) { set_f(vm,ins->dst,0); NEXT(); }
            uint32_t *st_acc = state_u(vm, (uint16_t)(ins->a+1));
            bool enable = slot_f(vm,ins->b) != 0.0f;
            float time_on = const_f(vm, ins->c);
            float time_off = const_f(vm, (uint16_t)(ins->c+1));
            uint32_t phase = *st_on;
            float accum = st_acc ? state_f(vm,(uint16_t)(ins->a+1)) : 0.0f;
            if (!enable) { phase = 0u; accum = 0.0f; }
            else {
                if (phase == 0u) { phase = 1u; accum = 0.0f; }
                accum += dt_ms;
                if (phase == 1u) { if (accum >= time_on) { phase = 2u; accum = 0.0f; } }
                else { if (accum >= time_off) { phase = 1u; accum = 0.0f; } }
            }
            *st_on = phase;
            if (st_acc) set_state_f(vm,(uint16_t)(ins->a+1), accum);
            set_f(vm,ins->dst, phase == 1u ? 1.0f : 0.0f);
        } NEXT();

        L_CCVM_OP_MOD: { float b=slot_f(vm,ins->b); set_f(vm,ins->dst, b!=0.0f ? fmodf(slot_f(vm,ins->a), b) : 0.0f); } NEXT();
        L_CCVM_OP_DIV_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a/b : 0); } NEXT();
        L_CCVM_OP_MOD_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a%b : 0); } NEXT();
        L_CCVM_OP_SHL: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a<<sh)); } NEXT();
        L_CCVM_OP_SHR: { int32_t a=slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a>>sh)); } NEXT();
        L_CCVM_OP_BIT_AND: { set_i(vm,ins->dst, slot_i(vm,ins->a) & slot_i(vm,ins->b)); } NEXT();
        L_CCVM_OP_BIT_OR: { set_i(vm,ins->dst, slot_i(vm,ins->a) | slot_i(vm,ins->b)); } NEXT();
        L_CCVM_OP_BIT_XOR: { set_i(vm,ins->dst, slot_i(vm,ins->a) ^ slot_i(vm,ins->b)); } NEXT();
        L_CCVM_OP_BIT_NOT: { set_i(vm,ins->dst, ~slot_i(vm,ins->a)); } NEXT();
        L_CCVM_OP_CLAMP_I32: { int32_t x=slot_i(vm,ins->a), lo=slot_i(vm,ins->b), hi=slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,x);} NEXT();
        L_CCVM_OP_IN_RANGE: { float x=slot_f(vm,ins->a), lo=slot_f(vm,ins->b), hi=slot_f(vm,ins->c); set_f(vm,ins->dst,(x>=lo && x<=hi)?1.0f:0.0f);} NEXT();
        L_CCVM_OP_SLEW: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); NEXT(); }
            float cur = state_f(vm, ins->a);
            float target = slot_f(vm,ins->b);
            float up = const_f(vm,ins->c); float down = const_f(vm,ins->flags);
            float delta = target - cur;
            float maxup = up * dt_ms; float maxdown = down * dt_ms;
            if (delta > maxup) cur += maxup;
            else if (delta < -maxdown) cur -= maxdown;
            else cur = target;
            set_state_f(vm, ins->a, cur); set_f(vm,ins->dst, cur);
        } NEXT();
        L_CCVM_OP_MIN_HOLD: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); NEXT(); }
            float x = slot_f(vm,ins->b); bool reset = slot_f(vm,ins->c)!=0.0f;
            float v = state_f(vm,ins->a);
            if (reset || *st==0) { v = x; *st = 1; }
            else if (x < v) v = x;
            set_state_f(vm,ins->a,v); set_f(vm,ins->dst,v);
        } NEXT();
        L_CCVM_OP_MAX_HOLD: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); NEXT(); }
            float x = slot_f(vm,ins->b); bool reset = slot_f(vm,ins->c)!=0.0f;
            float v = state_f(vm,ins->a);
            if (reset || *st==0) { v = x; *st = 1; }
            else if (x > v) v = x;
            set_state_f(vm,ins->a,v); set_f(vm,ins->dst,v);
        } NEXT();
        L_CCVM_OP_COUNTER: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); NEXT(); }
            bool inc = slot_f(vm,ins->b)!=0.0f; bool dec = slot_f(vm,ins->c)!=0.0f; bool reset = slot_f(vm,ins->flags)!=0.0f;
            int32_t v = (int32_t)(*st);
            if (reset) v = 0; else { if (inc) v++; if (dec) v--; }
            *st = (uint32_t)v; set_i(vm,ins->dst,v);
        } NEXT();
        L_CCVM_OP_TIMER_MS: {
            /* state: [whole ms (u32, saturating), fraction of a ms (f32, below 1)].
             * One float cannot hold the count: it stops advancing at 2^24 ms. */
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *st_fr = state_u(vm, (uint16_t)(ins->a+1));
            if (!st || !st_fr) { set_f(vm,ins->dst,0); NEXT(); }
            bool run = slot_f(vm,ins->b)!=0.0f; bool reset = slot_f(vm,ins->c)!=0.0f;
            uint32_t whole = *st;
            float frac = state_f(vm,(uint16_t)(ins->a+1));
            if (reset) { whole = 0u; frac = 0.0f; }
            else if (run && dt_ms > 0.0f) {
                frac += dt_ms;
                if (frac >= 1.0f) {
                    uint32_t w = (frac >= 4294967040.0f) ? 4294967040u : (uint32_t)frac;
                    frac -= (float)w;
                    whole = (w > UINT32_MAX - whole) ? UINT32_MAX : whole + w;
                }
            }
            *st = whole; set_state_f(vm,(uint16_t)(ins->a+1),frac);
            set_f(vm,ins->dst,(float)whole + frac);
        } NEXT();
        L_CCVM_OP_LPF_1P: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); NEXT(); }
            float x = slot_f(vm,ins->b); float alpha = const_f(vm,ins->c);
            float y = state_f(vm,ins->a);
            /* if first run (state zero and we can treat as init) - just follow input */
            y = y + alpha * (x - y);
            set_state_f(vm,ins->a,y); set_f(vm,ins->dst,y);
        } NEXT();
        L_CCVM_OP_ADD_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a+b)); } NEXT();
        L_CCVM_OP_SUB_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a-b)); } NEXT();
        L_CCVM_OP_MUL_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a*b)); } NEXT();
        L_CCVM_OP_CMP_LT_I32: { set_f(vm,ins->dst, (slot_i(vm,ins->a) < slot_i(vm,ins->b)) ? 1.0f:0.0f); } NEXT();
        L_CCVM_OP_CMP_EQ_I32: { set_f(vm,ins->dst, (slot_i(vm,ins->a) == slot_i(vm,ins->b)) ? 1.0f:0.0f); } NEXT();
        L_CCVM_OP_I32_TO_F32: { set_f(vm,ins->dst, (float)slot_i(vm,ins->a)); } NEXT();
        L_CCVM_OP_F32_TO_I32: { float v=slot_f(vm,ins->a); if(v!=v) { set_i(vm,ins->dst,0); } else if(v>=2147483648.0f) { set_i(vm,ins->dst,INT32_MAX); } else if(v<=-2147483649.0f) { set_i(vm,ins->dst,INT32_MIN); } else { set_i(vm,ins->dst,(int32_t)v); } } NEXT();


#undef NEXT
#pragma GCC diagnostic pop
    }
#else
    for (uint16_t i = 0; i < p->header->instr_count; i++) {
        const ccvm_instr_t *ins = &p->instrs[i];
        CCVM_HOOK_INSTR(vm, i, ins);
        switch (ins->op) {

        case CCVM_OP_END: CCVM_HOOK_EVAL_END(vm); return;
        case CCVM_OP_CONST: set_f(vm, ins->dst, const_f(vm, ins->a)); break;
        case CCVM_OP_LOAD_INPUT: set_f(vm, ins->dst, slot_f(vm, ins->a)); break;
        case CCVM_OP_STORE_OUTPUT: set_f(vm, ins->b, slot_f(vm, ins->a)); break;
        case CCVM_OP_ADD: set_f(vm, ins->dst, slot_f(vm, ins->a) + slot_f(vm, ins->b)); break;
        case CCVM_OP_SUB: set_f(vm, ins->dst, slot_f(vm, ins->a) - slot_f(vm, ins->b)); break;
        case CCVM_OP_MUL: set_f(vm, ins->dst, slot_f(vm, ins->a) * slot_f(vm, ins->b)); break;
        case CCVM_OP_DIV: { float d = slot_f(vm, ins->b); set_f(vm, ins->dst, d != 0.0f ? slot_f(vm, ins->a) / d : 0.0f); } break;
        case CCVM_OP_NEG: set_f(vm, ins->dst, -slot_f(vm, ins->a)); break;
        case CCVM_OP_ABS: { float v = slot_f(vm, ins->a); set_f(vm, ins->dst, v < 0.0f ? -v : v); } break;
        case CCVM_OP_MIN: { float a=slot_f(vm,ins->a), b=slot_f(vm,ins->b); set_f(vm,ins->dst,a<b?a:b);} break;
        case CCVM_OP_MAX: { float a=slot_f(vm,ins->a), b=slot_f(vm,ins->b); set_f(vm,ins->dst,a>b?a:b);} break;
        case CCVM_OP_CLAMP: { float x=slot_f(vm,ins->a), lo=slot_f(vm,ins->b), hi=slot_f(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_f(vm,ins->dst,x);} break;
        case CCVM_OP_SCALE: set_f(vm, ins->dst, slot_f(vm,ins->a) * const_f(vm,ins->b) + const_f(vm,ins->c)); break;
        case CCVM_OP_CMP_EQ: set_f(vm,ins->dst, slot_f(vm,ins->a) == slot_f(vm,ins->b) ? 1.0f:0.0f); break;
        case CCVM_OP_CMP_NE: set_f(vm,ins->dst, slot_f(vm,ins->a) != slot_f(vm,ins->b) ? 1.0f:0.0f); break;
        case CCVM_OP_CMP_LT: set_f(vm,ins->dst, slot_f(vm,ins->a) <  slot_f(vm,ins->b) ? 1.0f:0.0f); break;
        case CCVM_OP_CMP_LE: set_f(vm,ins->dst, slot_f(vm,ins->a) <= slot_f(vm,ins->b) ? 1.0f:0.0f); break;
        case CCVM_OP_CMP_GT: set_f(vm,ins->dst, slot_f(vm,ins->a) >  slot_f(vm,ins->b) ? 1.0f:0.0f); break;
        case CCVM_OP_CMP_GE: set_f(vm,ins->dst, slot_f(vm,ins->a) >= slot_f(vm,ins->b) ? 1.0f:0.0f); break;
        case CCVM_OP_AND: set_f(vm,ins->dst,(slot_f(vm,ins->a)!=0.0f && slot_f(vm,ins->b)!=0.0f)?1.0f:0.0f); break;
        case CCVM_OP_OR:  set_f(vm,ins->dst,(slot_f(vm,ins->a)!=0.0f || slot_f(vm,ins->b)!=0.0f)?1.0f:0.0f); break;
        case CCVM_OP_XOR: set_f(vm,ins->dst,((slot_f(vm,ins->a)!=0.0f) != (slot_f(vm,ins->b)!=0.0f))?1.0f:0.0f); break;
        case CCVM_OP_NOT: set_f(vm,ins->dst,(slot_f(vm,ins->a)==0.0f)?1.0f:0.0f); break;
        case CCVM_OP_MUX: set_f(vm,ins->dst, (slot_f(vm,ins->a)!=0.0f) ? slot_f(vm,ins->c) : slot_f(vm,ins->b)); break;

        case CCVM_OP_HYST: {
            /* state: [out_bool_as_u32] */
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); break; }
            float x = slot_f(vm,ins->b);
            float upper = const_f(vm,ins->c);
            float lower = const_f(vm,ins->flags & 0x7FFF);
            bool polarity = (ins->flags & 0x8000) != 0;
            uint32_t out = *st;
            if (polarity) { if (x >= upper) out = 1; else if (x <= lower) out = 0; }
            else { if (x <= lower) out = 1; else if (x >= upper) out = 0; }
            *st = out;
            set_f(vm,ins->dst, out ? 1.0f : 0.0f);
        } break;

        case CCVM_OP_EDGE_RISE:
        case CCVM_OP_EDGE_FALL: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); break; }
            bool inp = slot_f(vm,ins->b) != 0.0f;
            bool prev = (*st != 0);
            *st = inp ? 1u : 0u;
            bool out = (ins->op == CCVM_OP_EDGE_RISE) ? (inp && !prev) : (!inp && prev);
            set_f(vm,ins->dst,out ? 1.0f:0.0f);
        } break;

        case CCVM_OP_DELAY_ON:
        case CCVM_OP_DELAY_OFF: {
            /* state layout: [out_bool, accum_bits] */
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); break; }
            uint32_t *acc = state_u(vm, (uint16_t)(ins->a + 1));
            bool inp = slot_f(vm,ins->b) != 0.0f;
            float tms = const_f(vm,ins->c);
            float accum = acc ? state_f(vm, (uint16_t)(ins->a+1)) : 0.0f;
            bool out = (*st != 0);
            if (ins->op == CCVM_OP_DELAY_ON) {
                if (inp) { accum += dt_ms; if (accum >= tms) out = true; }
                else { accum = 0.0f; out = false; }
            } else {
                if (inp) { out = true; accum = 0.0f; }
                else if (out) { accum += dt_ms; if (accum >= tms) { out = false; accum = 0.0f; } }
            }
            *st = out ? 1u : 0u;
            if (acc) set_state_f(vm, (uint16_t)(ins->a+1), accum);
            set_f(vm,ins->dst,out?1.0f:0.0f);
        } break;

        case CCVM_OP_SR_LATCH: {
            uint32_t *st = state_u(vm, ins->a);
            if (!st) { set_f(vm,ins->dst,0); break; }
            bool setv = slot_f(vm,ins->b) != 0.0f;
            bool rst  = slot_f(vm,ins->c) != 0.0f;
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (setv && rst) *st = 0u;
            set_f(vm,ins->dst, (*st)?1.0f:0.0f);
        } break;

        case CCVM_OP_TOGGLE: {
            /* state: [out_bool, prev_trig_bool] */
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *prev = state_u(vm, (uint16_t)(ins->a+1));
            if (!st) { set_f(vm,ins->dst,0); break; }
            bool trig = slot_f(vm,ins->b) != 0.0f;
            bool setv = slot_f(vm,ins->c) != 0.0f;
            bool rst  = slot_f(vm,ins->flags) != 0.0f;
            bool prev_trig = prev ? (*prev != 0) : false;
            if (trig && !prev_trig) *st = (*st ? 0u : 1u);
            if (setv) *st = 1u;
            if (rst)  *st = 0u;
            if (prev) *prev = trig ? 1u : 0u;
            set_f(vm,ins->dst, (*st)?1.0f:0.0f);
        } break;

        case CCVM_OP_CHANGED: {
            /* state: [has_prev(u32), prev(f32 bits), out(u32), accum(f32 bits)] */
            uint32_t *has = state_u(vm, ins->a);
            if (!has) { set_f(vm,ins->dst,0); break; }
            float x = slot_f(vm,ins->b);
            float threshold = const_f(vm,ins->c);
            float time_on = const_f(vm,ins->flags);
            float prev = state_f(vm, (uint16_t)(ins->a+1));
            uint32_t *outp = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t out = outp ? *outp : 0u;
            float accum = state_f(vm, (uint16_t)(ins->a+3));
            if (*has) {
                float delta = x - prev; if (delta < 0) delta = -delta;
                if (delta >= threshold) { accum = time_on; out = 1; }
            } else {
                *has = 1u;
            }
            set_state_f(vm, (uint16_t)(ins->a+1), x);
            if (out) { accum -= dt_ms; if (accum <= 0.0f) { accum = 0.0f; out = 0; } }
            { uint32_t *op = state_u(vm, (uint16_t)(ins->a+2)); if (op) *op = out; }
            set_state_f(vm, (uint16_t)(ins->a+3), accum);
            set_f(vm,ins->dst,out?1.0f:0.0f);
        } break;

        case CCVM_OP_TABLE1D: {
            uint16_t tidx = ins->b;
            if (tidx >= p->header->table_count) { set_f(vm,ins->dst,0); break; }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            if (t->x_count == 0) { set_f(vm,ins->dst,0); break; }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)t->x_count;
            uint32_t y_end = (uint32_t)t->z_offset + (uint32_t)t->x_count;
            if (x_end > p->table_data_count || y_end > p->table_data_count) { set_f(vm,ins->dst,0); break; }
            const float *xs = p->table_data + t->x_offset;
            const float *ys = p->table_data + t->z_offset; /* y values stored in z_offset for 1D */
            float x = slot_f(vm,ins->a);
            set_f(vm,ins->dst, table1d_lookup(xs, ys, t->x_count, x));
        } break;

        case CCVM_OP_TABLE2D: {
            uint16_t tidx = ins->c;
            if (tidx >= p->header->table_count) { set_f(vm,ins->dst,0); break; }
            const ccvm_table_desc_t *t = &p->tables[tidx];
            uint16_t nx = t->x_count, ny = t->y_count;
            if (nx == 0 || ny == 0) { set_f(vm,ins->dst,0); break; }
            uint32_t x_end = (uint32_t)t->x_offset + (uint32_t)nx;
            uint32_t y_end = (uint32_t)t->y_offset + (uint32_t)ny;
            uint32_t z_end = (uint32_t)t->z_offset + (uint32_t)nx * (uint32_t)ny;
            if (x_end > p->table_data_count || y_end > p->table_data_count || z_end > p->table_data_count) { set_f(vm,ins->dst,0); break; }
            const float *xs = p->table_data + t->x_offset;
            const float *ys = p->table_data + t->y_offset;
            const float *zs = p->table_data + t->z_offset;
            float x = slot_f(vm,ins->a);
            float y = slot_f(vm,ins->b);
            /* bilinear */
            uint16_t xi0=0, xi1=0, yi0=0, yi1=0; float tx=0, ty=0;
            if (x <= xs[0]) { xi0=xi1=0; tx=0; } else if (x >= xs[nx-1]) { xi0=xi1=nx-1; tx=0; }
            else { for (uint16_t k=0;k+1<nx;k++){ if(x>=xs[k]&&x<=xs[k+1]){xi0=k;xi1=k+1;tx=(x-xs[k])/((xs[k+1]-xs[k])+0.0000001f);break;} } }
            if (y <= ys[0]) { yi0=yi1=0; ty=0; } else if (y >= ys[ny-1]) { yi0=yi1=ny-1; ty=0; }
            else { for (uint16_t k=0;k+1<ny;k++){ if(y>=ys[k]&&y<=ys[k+1]){yi0=k;yi1=k+1;ty=(y-ys[k])/((ys[k+1]-ys[k])+0.0000001f);break;} } }
            float z00 = zs[yi0*nx + xi0];
            float z10 = zs[yi0*nx + xi1];
            float z01 = zs[yi1*nx + xi0];
            float z11 = zs[yi1*nx + xi1];
            float z0 = z00 + tx*(z10-z00);
            float z1 = z01 + tx*(z11-z01);
            set_f(vm,ins->dst, z0 + ty*(z1-z0));
        } break;

        case CCVM_OP_PULSE: {
            /* state: [prev_trig, remaining, phase_on, accum] */
            uint32_t *st_prev = state_u(vm, ins->a);
            if (!st_prev) { set_f(vm,ins->dst,0); break; }
            uint32_t *st_rem  = state_u(vm, (uint16_t)(ins->a+1));
            uint32_t *st_on   = state_u(vm, (uint16_t)(ins->a+2));
            uint32_t *st_acc  = state_u(vm, (uint16_t)(ins->a+3));
            bool trig = slot_f(vm,ins->b) != 0.0f;
            float count_f = const_f(vm, ins->c);
            float time_on = const_f(vm, (uint16_t)(ins->c+1));
            float time_off = const_f(vm, (uint16_t)(ins->c+2));
            float flagsf = const_f(vm, (uint16_t)(ins->c+3));
            if (!(flagsf >= 0.0f)) flagsf = 0.0f; /* catches NaN and negative */
            if (flagsf > 4294967040.0f) flagsf = 4294967040.0f; /* max representable uint32 as float */
            uint32_t flagsv = (uint32_t)flagsf;
            bool retrigger = (flagsv & 1u) != 0;
            bool rising = (flagsv & 2u) != 0;
            bool prev_trig = (*st_prev != 0);
            *st_prev = trig ? 1u : 0u;
            bool edge = rising ? (trig && !prev_trig) : (!trig && prev_trig);
            float remaining = st_rem ? state_f(vm,(uint16_t)(ins->a+1)) : 0.0f;
            bool phase_on = st_on ? (*st_on != 0) : false;
            float accum = st_acc ? state_f(vm,(uint16_t)(ins->a+3)) : 0.0f;
            if (edge) {
                if (retrigger || remaining <= 0.0f) {
                    remaining = count_f; accum = 0.0f; phase_on = true;
                }
            }
            if (remaining > 0.0f) {
                accum += dt_ms;
                if (phase_on) {
                    if (accum >= time_on) { phase_on = false; accum = 0.0f; remaining -= 1.0f; if (remaining <= 0.0f) { remaining = 0.0f; accum = 0.0f; } }
                } else {
                    if (accum >= time_off) { phase_on = true; accum = 0.0f; }
                }
            } else { phase_on = false; accum = 0.0f; }
            if (st_rem) set_state_f(vm,(uint16_t)(ins->a+1), remaining);
            if (st_on) *st_on = phase_on ? 1u : 0u;
            if (st_acc) set_state_f(vm,(uint16_t)(ins->a+3), accum);
            set_f(vm,ins->dst, phase_on ? 1.0f : 0.0f);
        } break;

        case CCVM_OP_FLASH: {
            /* state: [phase (0=idle, 1=on, 2=off), accum] */
            uint32_t *st_on = state_u(vm, ins->a);
            if (!st_on) { set_f(vm,ins->dst,0); break; }
            uint32_t *st_acc = state_u(vm, (uint16_t)(ins->a+1));
            bool enable = slot_f(vm,ins->b) != 0.0f;
            float time_on = const_f(vm, ins->c);
            float time_off = const_f(vm, (uint16_t)(ins->c+1));
            uint32_t phase = *st_on;
            float accum = st_acc ? state_f(vm,(uint16_t)(ins->a+1)) : 0.0f;
            if (!enable) { phase = 0u; accum = 0.0f; }
            else {
                if (phase == 0u) { phase = 1u; accum = 0.0f; }
                accum += dt_ms;
                if (phase == 1u) { if (accum >= time_on) { phase = 2u; accum = 0.0f; } }
                else { if (accum >= time_off) { phase = 1u; accum = 0.0f; } }
            }
            *st_on = phase;
            if (st_acc) set_state_f(vm,(uint16_t)(ins->a+1), accum);
            set_f(vm,ins->dst, phase == 1u ? 1.0f : 0.0f);
        } break;


        case CCVM_OP_MOD: { float b=slot_f(vm,ins->b); set_f(vm,ins->dst, b!=0.0f ? fmodf(slot_f(vm,ins->a), b) : 0.0f); } break;
        case CCVM_OP_DIV_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a/b : 0); } break;
        case CCVM_OP_MOD_I32: { int32_t a=slot_i(vm,ins->a), b=slot_i(vm,ins->b); set_i(vm,ins->dst, (b!=0 && !(a==INT32_MIN && b==-1)) ? a%b : 0); } break;
        case CCVM_OP_SHL: { uint32_t a=(uint32_t)slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a<<sh)); } break;
        case CCVM_OP_SHR: { int32_t a=slot_i(vm,ins->a); uint32_t sh=(uint32_t)slot_i(vm,ins->b) & 31u; set_i(vm,ins->dst,(int32_t)(a>>sh)); } break;
        case CCVM_OP_BIT_AND: { set_i(vm,ins->dst, slot_i(vm,ins->a) & slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_OR: { set_i(vm,ins->dst, slot_i(vm,ins->a) | slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_XOR: { set_i(vm,ins->dst, slot_i(vm,ins->a) ^ slot_i(vm,ins->b)); } break;
        case CCVM_OP_BIT_NOT: { set_i(vm,ins->dst, ~slot_i(vm,ins->a)); } break;
        case CCVM_OP_CLAMP_I32: { int32_t x=slot_i(vm,ins->a), lo=slot_i(vm,ins->b), hi=slot_i(vm,ins->c); if(x<lo)x=lo; if(x>hi)x=hi; set_i(vm,ins->dst,x);} break;
        case CCVM_OP_IN_RANGE: { float x=slot_f(vm,ins->a), lo=slot_f(vm,ins->b), hi=slot_f(vm,ins->c); set_f(vm,ins->dst,(x>=lo && x<=hi)?1.0f:0.0f);} break;
        case CCVM_OP_SLEW: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); break; }
            float cur = state_f(vm, ins->a);
            float target = slot_f(vm,ins->b);
            float up = const_f(vm,ins->c); float down = const_f(vm,ins->flags);
            float delta = target - cur;
            float maxup = up * dt_ms; float maxdown = down * dt_ms;
            if (delta > maxup) cur += maxup;
            else if (delta < -maxdown) cur -= maxdown;
            else cur = target;
            set_state_f(vm, ins->a, cur); set_f(vm,ins->dst, cur);
        } break;
        case CCVM_OP_MIN_HOLD: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); break; }
            float x = slot_f(vm,ins->b); bool reset = slot_f(vm,ins->c)!=0.0f;
            float v = state_f(vm,ins->a);
            if (reset || *st==0) { v = x; *st = 1; }
            else if (x < v) v = x;
            set_state_f(vm,ins->a,v); set_f(vm,ins->dst,v);
        } break;
        case CCVM_OP_MAX_HOLD: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); break; }
            float x = slot_f(vm,ins->b); bool reset = slot_f(vm,ins->c)!=0.0f;
            float v = state_f(vm,ins->a);
            if (reset || *st==0) { v = x; *st = 1; }
            else if (x > v) v = x;
            set_state_f(vm,ins->a,v); set_f(vm,ins->dst,v);
        } break;
        case CCVM_OP_COUNTER: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); break; }
            bool inc = slot_f(vm,ins->b)!=0.0f; bool dec = slot_f(vm,ins->c)!=0.0f; bool reset = slot_f(vm,ins->flags)!=0.0f;
            int32_t v = (int32_t)(*st);
            if (reset) v = 0; else { if (inc) v++; if (dec) v--; }
            *st = (uint32_t)v; set_i(vm,ins->dst,v);
        } break;
        case CCVM_OP_TIMER_MS: {
            /* state: [whole ms (u32, saturating), fraction of a ms (f32, below 1)].
             * One float cannot hold the count: it stops advancing at 2^24 ms. */
            uint32_t *st = state_u(vm, ins->a);
            uint32_t *st_fr = state_u(vm, (uint16_t)(ins->a+1));
            if (!st || !st_fr) { set_f(vm,ins->dst,0); break; }
            bool run = slot_f(vm,ins->b)!=0.0f; bool reset = slot_f(vm,ins->c)!=0.0f;
            uint32_t whole = *st;
            float frac = state_f(vm,(uint16_t)(ins->a+1));
            if (reset) { whole = 0u; frac = 0.0f; }
            else if (run && dt_ms > 0.0f) {
                frac += dt_ms;
                if (frac >= 1.0f) {
                    uint32_t w = (frac >= 4294967040.0f) ? 4294967040u : (uint32_t)frac;
                    frac -= (float)w;
                    whole = (w > UINT32_MAX - whole) ? UINT32_MAX : whole + w;
                }
            }
            *st = whole; set_state_f(vm,(uint16_t)(ins->a+1),frac);
            set_f(vm,ins->dst,(float)whole + frac);
        } break;
        case CCVM_OP_LPF_1P: {
            uint32_t *st = state_u(vm, ins->a); if(!st){ set_f(vm,ins->dst,0); break; }
            float x = slot_f(vm,ins->b); float alpha = const_f(vm,ins->c);
            float y = state_f(vm,ins->a);
            y = y + alpha * (x - y);
            set_state_f(vm,ins->a,y); set_f(vm,ins->dst,y);
        } break;
        case CCVM_OP_ADD_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a+b)); } break;
        case CCVM_OP_SUB_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a-b)); } break;
        case CCVM_OP_MUL_I32: { uint32_t a=(uint32_t)slot_i(vm,ins->a), b=(uint32_t)slot_i(vm,ins->b); set_i(vm,ins->dst,(int32_t)(a*b)); } break;
        case CCVM_OP_CMP_LT_I32: { set_f(vm,ins->dst, (slot_i(vm,ins->a) < slot_i(vm,ins->b)) ? 1.0f:0.0f); } break;
        case CCVM_OP_CMP_EQ_I32: { set_f(vm,ins->dst, (slot_i(vm,ins->a) == slot_i(vm,ins->b)) ? 1.0f:0.0f); } break;
        case CCVM_OP_I32_TO_F32: { set_f(vm,ins->dst, (float)slot_i(vm,ins->a)); } break;
        case CCVM_OP_F32_TO_I32: { float v=slot_f(vm,ins->a); if(v!=v) { set_i(vm,ins->dst,0); } else if(v>=2147483648.0f) { set_i(vm,ins->dst,INT32_MAX); } else if(v<=-2147483649.0f) { set_i(vm,ins->dst,INT32_MIN); } else { set_i(vm,ins->dst,(int32_t)v); } } break;
        default:
            break;
        }
    }
    CCVM_HOOK_EVAL_END(vm);
#endif
}
