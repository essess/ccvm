#include "ccvm_build.h"
#include "ccvm.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* CCVM builder: host-side graph builder/optimizer/emitter for .bb blobs. */

typedef struct {
    uint16_t op;
    uint32_t a_node; uint16_t a_out; int has_a;
    uint32_t b_node; uint16_t b_out; int has_b;
    uint32_t c_node; uint16_t c_out; int has_c;
    uint16_t flags;
    uint16_t imm;      /* immediate/const index for stateful ops */
    float const_value;
    int32_t const_i32;
    int has_const;
    int const_is_i32;
    uint16_t extra_state_words;
    uint16_t state_base;
    uint16_t slot;      /* assigned output slot */
    uint16_t out_type;  /* CCVM_TYPE_* */
    int is_input;
    uint32_t input_id;
    uint16_t input_type;
} Node;

typedef struct {
    uint32_t id;
    uint16_t type;
    uint32_t src_node;
    uint16_t src_out;
} OutDesc;

typedef struct { ccvm_table_desc_t desc; } Tbl;

struct ccvm_builder {
    Node *nodes;
    size_t node_count;
    size_t node_cap;
    OutDesc *outs;
    size_t out_count;
    size_t out_cap;
    Tbl *tables;
    size_t table_count;
    size_t table_cap;
    float *table_data;
    size_t table_data_count;
    size_t table_data_cap;
    int opt_level;
    char err[256];
};

static void set_err(ccvm_builder_t *b, const char *msg) {
    if (!b) return;
    snprintf(b->err, sizeof(b->err), "%s", msg);
}

const char *ccvm_build_error(const ccvm_builder_t *b) { return b ? b->err : "null"; }

ccvm_builder_t *ccvm_build_new(void) {
    ccvm_builder_t *b = (ccvm_builder_t*)calloc(1, sizeof(*b));
    if (b) b->opt_level = CCVM_OPT_O2;
    return b;
}

void ccvm_build_set_opt(ccvm_builder_t *b, int level) { if (b) b->opt_level = level; }
int  ccvm_build_get_opt(const ccvm_builder_t *b) { return b ? b->opt_level : 0; }

void ccvm_build_free(ccvm_builder_t *b) {
    if (!b) return;
    free(b->nodes);
    free(b->outs);
    free(b->tables);
    free(b->table_data);
    free(b);
}

static uint32_t push_node(ccvm_builder_t *b, Node n) {
    if (b->node_count == b->node_cap) {
        size_t nc = b->node_cap ? b->node_cap * 2 : 32;
        Node *nn = (Node*)realloc(b->nodes, nc * sizeof(Node));
        if (!nn) { set_err(b, "oom"); return UINT32_MAX; }
        b->nodes = nn; b->node_cap = nc;
    }
    b->nodes[b->node_count] = n;
    return (uint32_t)b->node_count++;
}

ccvm_ref_t ccvm_build_input(ccvm_builder_t *b, uint32_t io_id, uint16_t type) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = 0; /* unused; input is just a slot */
    n.is_input = 1;
    n.input_id = io_id;
    n.input_type = type;
    n.out_type = type;
    return push_node(b, n);
}

static ccvm_ref_t make_ref(uint32_t idx) { return (ccvm_ref_t)idx; }

static uint16_t infer_out_type(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t bb_) {
    switch (op) {
        case CCVM_OP_CMP_EQ: case CCVM_OP_CMP_NE: case CCVM_OP_CMP_LT: case CCVM_OP_CMP_LE:
        case CCVM_OP_CMP_GT: case CCVM_OP_CMP_GE:
        case CCVM_OP_AND: case CCVM_OP_OR: case CCVM_OP_XOR: case CCVM_OP_NOT:
        case CCVM_OP_CMP_LT_I32: case CCVM_OP_CMP_EQ_I32:
            return CCVM_TYPE_BOOL;
        case CCVM_OP_I32_TO_F32: return CCVM_TYPE_F32;
        case CCVM_OP_F32_TO_I32: return CCVM_TYPE_I32;
        default:
            if (a < b->node_count) return b->nodes[a].out_type;
            if (bb_ < b->node_count) return b->nodes[bb_].out_type;
            return CCVM_TYPE_F32;
    }
}

ccvm_ref_t ccvm_build_const_f32(ccvm_builder_t *b, float value) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = CCVM_OP_CONST;
    n.const_value = value;
    n.has_const = 1;
    n.out_type = CCVM_TYPE_F32;
    return make_ref(push_node(b, n));
}
ccvm_ref_t ccvm_build_const_i32(ccvm_builder_t *b, int32_t value) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = CCVM_OP_CONST;
    n.const_i32 = value;
    n.has_const = 1;
    n.const_is_i32 = 1;
    n.out_type = CCVM_TYPE_I32;
    return make_ref(push_node(b, n));
}

ccvm_ref_t ccvm_build_op1(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a) {
    if (op == CCVM_OP_SCALE) set_err(b, "SCALE takes constants: use ccvm_build_scale");
    Node n; memset(&n, 0, sizeof(n));
    n.op = op; n.a_node = a; n.a_out = 0; n.has_a = 1;
    n.out_type = infer_out_type(b, op, a, UINT32_MAX);
    return make_ref(push_node(b, n));
}

static ccvm_ref_t push_op2(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = op; n.a_node = a; n.a_out = 0; n.has_a = 1;
    n.b_node = b_node; n.b_out = 0; n.has_b = 1;
    n.out_type = infer_out_type(b, op, a, b_node);
    return make_ref(push_node(b, n));
}

static int both_i32(const ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_node) {
    return a < b->node_count && b_node < b->node_count &&
           b->nodes[a].out_type == CCVM_TYPE_I32 && b->nodes[b_node].out_type == CCVM_TYPE_I32;
}

ccvm_ref_t ccvm_build_op2(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node) {
    if (op == CCVM_OP_SCALE) set_err(b, "SCALE takes constants: use ccvm_build_scale");
    /* Only < and == have i32 opcodes (emit lowers CMP_LT/CMP_EQ to them). The float
     * compares would read i32 bits as floats, where -1 is a NaN, so build the other
     * four from those two. */
    if (both_i32(b, a, b_node)) {
        switch (op) {
            case CCVM_OP_CMP_GT: return push_op2(b, CCVM_OP_CMP_LT_I32, b_node, a);
            case CCVM_OP_CMP_GE: return ccvm_build_op1(b, CCVM_OP_NOT, push_op2(b, CCVM_OP_CMP_LT_I32, a, b_node));
            case CCVM_OP_CMP_LE: return ccvm_build_op1(b, CCVM_OP_NOT, push_op2(b, CCVM_OP_CMP_LT_I32, b_node, a));
            case CCVM_OP_CMP_NE: return ccvm_build_op1(b, CCVM_OP_NOT, push_op2(b, CCVM_OP_CMP_EQ_I32, a, b_node));
            default: break;
        }
    }
    return push_op2(b, op, a, b_node);
}

ccvm_ref_t ccvm_build_op3(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node, ccvm_ref_t c_node) {
    if (op == CCVM_OP_SCALE) set_err(b, "SCALE takes constants: use ccvm_build_scale");
    Node n; memset(&n, 0, sizeof(n));
    n.op = op;
    n.a_node = a; n.a_out = 0; n.has_a = 1;
    n.b_node = b_node; n.b_out = 0; n.has_b = 1;
    n.c_node = c_node; n.c_out = 0; n.has_c = 1;
    n.out_type = infer_out_type(b, op, b_node, c_node);
    return make_ref(push_node(b, n));
}

ccvm_ref_t ccvm_build_scale(ccvm_builder_t *b, ccvm_ref_t in, float factor, float offset) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_SCALE; n.a_node=in; n.has_a=1;
    /* factor in const_value, offset bits in const_i32 (same convention as HYST/SLEW) */
    n.const_value=factor; n.has_const=1; memcpy(&n.const_i32,&offset,4);
    n.out_type=CCVM_TYPE_F32;
    return make_ref(push_node(b,n));
}

ccvm_ref_t ccvm_build_edge_rise(ccvm_builder_t *b, ccvm_ref_t in) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_EDGE_RISE; n.extra_state_words=1; n.a_node=in; n.has_a=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_edge_fall(ccvm_builder_t *b, ccvm_ref_t in) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_EDGE_FALL; n.extra_state_words=1; n.a_node=in; n.has_a=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_delay_on(ccvm_builder_t *b, ccvm_ref_t in, float delay_ms) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_DELAY_ON; n.extra_state_words=2; n.a_node=in; n.has_a=1; n.const_value=delay_ms; n.has_const=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_delay_off(ccvm_builder_t *b, ccvm_ref_t in, float delay_ms) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_DELAY_OFF; n.extra_state_words=2; n.a_node=in; n.has_a=1; n.const_value=delay_ms; n.has_const=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_sr_latch(ccvm_builder_t *b, ccvm_ref_t set, ccvm_ref_t reset) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_SR_LATCH; n.extra_state_words=1; n.a_node=set; n.has_a=1; n.b_node=reset; n.has_b=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_hysteresis(ccvm_builder_t *b, ccvm_ref_t in, float upper, float lower, bool polarity_high) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_HYST; n.extra_state_words=1; n.a_node=in; n.has_a=1;
    n.const_value=upper; n.has_const=1; /* store upper in const_value, lower in const_i32 bits */
    memcpy(&n.const_i32, &lower, 4);
    n.flags = polarity_high ? 0x8000 : 0;
    n.imm = 0xFFFF; /* marker */
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_toggle(ccvm_builder_t *b, ccvm_ref_t trig, ccvm_ref_t set, ccvm_ref_t reset) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_TOGGLE; n.extra_state_words=2; n.a_node=trig; n.has_a=1; n.b_node=set; n.has_b=1; n.c_node=reset; n.has_c=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_changed(ccvm_builder_t *b, ccvm_ref_t in, float threshold, float time_on_ms) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_CHANGED; n.extra_state_words=4; n.a_node=in; n.has_a=1;
    n.const_value=threshold; n.has_const=1; memcpy(&n.const_i32,&time_on_ms,4); n.imm=0xFFFD;
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_flash(ccvm_builder_t *b, ccvm_ref_t enable, float time_on_ms, float time_off_ms) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_FLASH; n.extra_state_words=2; n.a_node=enable; n.has_a=1;
    n.const_value=time_on_ms; n.has_const=1; memcpy(&n.const_i32,&time_off_ms,4); n.imm=0xFFFE;
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_pulse(ccvm_builder_t *b, ccvm_ref_t trig, float count, float time_on_ms, float time_off_ms, bool retrigger, bool rising) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_PULSE; n.extra_state_words=4; n.a_node=trig; n.has_a=1;
    n.const_value=count; n.has_const=1; memcpy(&n.const_i32,&time_on_ms,4);
    /* pack time_off and flags into b_node/c_node unused fields via imm/flags */
    n.flags = (uint16_t)((retrigger?1:0) | (rising?2:0));
    n.imm = 0xFFFC;
    /* stash time_off in slot of b_out as hack not possible; use table_data? no. */
    /* store time_off in an extra const by using b_node as float bits carrier */
    { union { float f; uint32_t u; } u; u.f = time_off_ms; n.b_node = u.u; n.has_b = 0; }
    n.c_node = 0;
    return make_ref(push_node(b,n));
}

static int push_floats(ccvm_builder_t *b, const float *v, uint16_t n, uint16_t *off_out) {
    if (b->table_data_count + n > b->table_data_cap) {
        size_t nc = b->table_data_cap ? b->table_data_cap*2 : 64;
        while (nc < b->table_data_count + n) nc*=2;
        float *nn = (float*)realloc(b->table_data, nc*sizeof(float));
        if(!nn){ set_err(b,"oom"); return 0; }
        b->table_data = nn; b->table_data_cap = nc;
    }
    *off_out = (uint16_t)b->table_data_count;
    for(uint16_t i=0;i<n;i++) b->table_data[b->table_data_count++] = v[i];
    return 1;
}

ccvm_ref_t ccvm_build_mod(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_MOD, a, b_); }
ccvm_ref_t ccvm_build_in_range(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi) { return ccvm_build_op3(b, CCVM_OP_IN_RANGE, x, lo, hi); }

ccvm_ref_t ccvm_build_slew(ccvm_builder_t *b, ccvm_ref_t in, float rate_up_per_ms, float rate_down_per_ms) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_SLEW; n.extra_state_words=1; n.a_node=in; n.has_a=1;
    /* store rates as consts: c=up, flags=down (const index) */
    n.const_value = rate_up_per_ms; n.has_const = 1; /* reuse const_value as up; down stored in const_i32? we'll handle specially */
    /* simpler: stash down in b_node as sentinel not used; use imm for down const later */
    n.imm = 0xFFFF; n.flags = 0xFFFF; n.out_type=CCVM_TYPE_F32;
    /* encode down rate by adding a second const node-like value: use b_node/c_node not possible. */
    /* store down in const_i32 as bits */
    memcpy(&n.const_i32, &rate_down_per_ms, 4);
    n.b_node = 0; n.has_b = 0;
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_min_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_MIN_HOLD; n.extra_state_words=1; n.a_node=in; n.has_a=1; n.b_node=reset; n.has_b=1; n.out_type=CCVM_TYPE_F32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_max_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_MAX_HOLD; n.extra_state_words=1; n.a_node=in; n.has_a=1; n.b_node=reset; n.has_b=1; n.out_type=CCVM_TYPE_F32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_counter(ccvm_builder_t *b, ccvm_ref_t inc, ccvm_ref_t dec, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_COUNTER; n.extra_state_words=1; n.a_node=inc; n.has_a=1; n.b_node=dec; n.has_b=1; n.c_node=reset; n.has_c=1; n.out_type=CCVM_TYPE_I32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_timer_ms(ccvm_builder_t *b, ccvm_ref_t run, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_TIMER_MS; n.extra_state_words=2; n.a_node=run; n.has_a=1; n.b_node=reset; n.has_b=1; n.out_type=CCVM_TYPE_F32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_lpf_1p(ccvm_builder_t *b, ccvm_ref_t in, float alpha) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_LPF_1P; n.extra_state_words=1; n.a_node=in; n.has_a=1; n.const_value=alpha; n.has_const=1; n.out_type=CCVM_TYPE_F32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_div_i32(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_DIV_I32, a, b_); }
ccvm_ref_t ccvm_build_mod_i32(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_MOD_I32, a, b_); }
ccvm_ref_t ccvm_build_shl(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_SHL, a, b_); }
ccvm_ref_t ccvm_build_shr(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_SHR, a, b_); }
ccvm_ref_t ccvm_build_bit_and(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_BIT_AND, a, b_); }
ccvm_ref_t ccvm_build_bit_or(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_BIT_OR, a, b_); }
ccvm_ref_t ccvm_build_bit_xor(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_BIT_XOR, a, b_); }
ccvm_ref_t ccvm_build_bit_not(ccvm_builder_t *b, ccvm_ref_t a) { return ccvm_build_op1(b, CCVM_OP_BIT_NOT, a); }
ccvm_ref_t ccvm_build_clamp_i32(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi) { return ccvm_build_op3(b, CCVM_OP_CLAMP_I32, x, lo, hi); }

ccvm_ref_t ccvm_build_table1d(ccvm_builder_t *b, ccvm_ref_t x, const float *xs, const float *ys, uint16_t count) {
    if (b->table_count == b->table_cap) {
        size_t nc = b->table_cap ? b->table_cap*2 : 8;
        Tbl *nt = (Tbl*)realloc(b->tables, nc*sizeof(Tbl));
        if(!nt){ set_err(b,"oom"); return 0; }
        b->tables = nt; b->table_cap = nc;
    }
    Tbl t; memset(&t,0,sizeof(t)); t.desc.kind=1; t.desc.x_count=count; t.desc.y_count=1;
    if(!push_floats(b,xs,count,&t.desc.x_offset)) return 0;
    if(!push_floats(b,ys,count,&t.desc.z_offset)) return 0;
    uint16_t tidx = (uint16_t)b->table_count;
    b->tables[b->table_count++] = t;
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_TABLE1D; n.a_node=x; n.has_a=1; n.imm=tidx; return make_ref(push_node(b,n));
}

void ccvm_build_output(ccvm_builder_t *b, uint32_t io_id, uint16_t type, ccvm_ref_t src) {
    if (b->out_count == b->out_cap) {
        size_t nc = b->out_cap ? b->out_cap * 2 : 16;
        OutDesc *nn = (OutDesc*)realloc(b->outs, nc * sizeof(OutDesc));
        if (!nn) { set_err(b, "oom"); return; }
        b->outs = nn; b->out_cap = nc;
    }
    OutDesc o; o.id = io_id; o.type = type; o.src_node = src; o.src_out = 0;
    b->outs[b->out_count++] = o;
}

static uint32_t align4_u32(uint32_t n) { return (n + 3u) & ~3u; }

static int is_pure_op(uint16_t op) {
    switch (op) {
        case CCVM_OP_CONST: case CCVM_OP_ADD: case CCVM_OP_SUB: case CCVM_OP_MUL: case CCVM_OP_DIV:
        case CCVM_OP_NEG: case CCVM_OP_ABS: case CCVM_OP_MIN: case CCVM_OP_MAX: case CCVM_OP_CLAMP:
        case CCVM_OP_SCALE: case CCVM_OP_CMP_EQ: case CCVM_OP_CMP_NE: case CCVM_OP_CMP_LT:
        case CCVM_OP_CMP_LE: case CCVM_OP_CMP_GT: case CCVM_OP_CMP_GE:
        case CCVM_OP_AND: case CCVM_OP_OR: case CCVM_OP_XOR: case CCVM_OP_NOT: case CCVM_OP_MUX:
            return 1;
        default: return 0;
    }
}

static int is_commutative(uint16_t op) {
    switch (op) {
        case CCVM_OP_ADD: case CCVM_OP_MUL:
        case CCVM_OP_MIN: case CCVM_OP_MAX:
        case CCVM_OP_AND: case CCVM_OP_OR: case CCVM_OP_XOR:
        case CCVM_OP_CMP_EQ: case CCVM_OP_CMP_NE:
            return 1;
        default: return 0;
    }
}

static int node_is_const(const Node *n, float *out) {
    if (n->op == CCVM_OP_CONST && n->has_const && !n->const_is_i32) { *out = n->const_value; return 1; }
    return 0;
}
static int node_is_const_i32(const Node *n, int32_t *out) {
    if (n->op == CCVM_OP_CONST && n->has_const && n->const_is_i32) { *out = n->const_i32; return 1; }
    return 0;
}

/* Bit pattern a CONST node puts in its slot. */
static uint32_t node_const_bits(const Node *n) {
    uint32_t bits = 0;
    if (n->const_is_i32) memcpy(&bits, &n->const_i32, 4);
    else memcpy(&bits, &n->const_value, 4);
    return bits;
}

/* True when the node's value is always exactly 0.0f or 1.0f. out_type is not enough:
 * it is inherited from the first operand, so NEG(bool) is also "bool". */
static int node_is_canonical_bool(const Node *n) {
    if (n->is_input) return 0;
    switch (n->op) {
        case CCVM_OP_CMP_EQ: case CCVM_OP_CMP_NE: case CCVM_OP_CMP_LT: case CCVM_OP_CMP_LE:
        case CCVM_OP_CMP_GT: case CCVM_OP_CMP_GE:
        case CCVM_OP_AND: case CCVM_OP_OR: case CCVM_OP_XOR: case CCVM_OP_NOT:
        case CCVM_OP_CMP_LT_I32: case CCVM_OP_CMP_EQ_I32: case CCVM_OP_IN_RANGE:
        case CCVM_OP_HYST: case CCVM_OP_EDGE_RISE: case CCVM_OP_EDGE_FALL:
        case CCVM_OP_DELAY_ON: case CCVM_OP_DELAY_OFF: case CCVM_OP_SR_LATCH:
        case CCVM_OP_TOGGLE: case CCVM_OP_PULSE: case CCVM_OP_FLASH: case CCVM_OP_CHANGED:
            return 1;
        case CCVM_OP_CONST:
            return n->has_const && !n->const_is_i32 &&
                   (node_const_bits(n) == 0u || node_const_bits(n) == 0x3F800000u);
        default: return 0;
    }
}

static uint32_t remap_ref(uint32_t *remap, uint32_t nidx) { return remap ? remap[nidx] : nidx; }

static void simplify_node(ccvm_builder_t *b, Node *n, uint32_t *remap, int level) {
    if (n->is_input) return;
    /* remap args */
    if (n->has_a) n->a_node = remap_ref(remap, n->a_node);
    if (n->has_b) n->b_node = remap_ref(remap, n->b_node);
    if (n->has_c) n->c_node = remap_ref(remap, n->c_node);

    /* normalize commutative operands for CSE */
    if (is_commutative(n->op) && n->has_a && n->has_b && n->b_node < n->a_node) {
        uint32_t ta=n->a_node; n->a_node=n->b_node; n->b_node=ta;
        uint16_t to=n->a_out; n->a_out=n->b_out; n->b_out=to;
    }

    /* simple typed lowering based on inferred input types */
    if (n->has_a && n->has_b && n->a_node < b->node_count && n->b_node < b->node_count) {
        uint16_t at = b->nodes[n->a_node].out_type;
        uint16_t bt = b->nodes[n->b_node].out_type;
        if (at == CCVM_TYPE_I32 && bt == CCVM_TYPE_I32) {
            if (n->op == CCVM_OP_ADD) n->op = CCVM_OP_ADD_I32;
            else if (n->op == CCVM_OP_SUB) n->op = CCVM_OP_SUB_I32;
            else if (n->op == CCVM_OP_MUL) n->op = CCVM_OP_MUL_I32;
            else if (n->op == CCVM_OP_CMP_LT) n->op = CCVM_OP_CMP_LT_I32;
            else if (n->op == CCVM_OP_CMP_EQ) n->op = CCVM_OP_CMP_EQ_I32;
        }
    }

    if (level < CCVM_OPT_O1) return;

    /* algebraic identities */
    float av=0,bv=0,cv=0;
    int aconst = (n->has_a && n->a_node < b->node_count) ? node_is_const(&b->nodes[n->a_node], &av) : 0;
    int bconst = (n->has_b && n->b_node < b->node_count) ? node_is_const(&b->nodes[n->b_node], &bv) : 0;
    (void)cv; /* reserved for future 3-arg folding */

    /* x + 0, 0 + x */
    if (n->op == CCVM_OP_ADD) {
        if (bconst && bv == 0.0f) { n->op = CCVM_OP_ADD; /* keep as add? better become copy via alias */ }
        if (aconst && av == 0.0f && b->node_count>n->b_node) { /* 0 + x => x */ n->op = 0xFFFF; n->a_node = n->b_node; n->has_b=0; return; }
        if (bconst && bv == 0.0f) { n->op = 0xFFFF; /* x+0 */ n->has_b=0; return; }
    }
    if (n->op == CCVM_OP_SUB) {
        if (bconst && bv == 0.0f) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    /* Not folded, because the VM result is not a constant when x is NaN or infinite:
     * x*0, 0/x, x-x and the float self-compares (NaN*0 is NaN, inf-inf is NaN, NaN==NaN is 0). */
    if (n->op == CCVM_OP_MUL) {
        if (aconst && av == 1.0f) { n->op = 0xFFFF; n->a_node = n->b_node; n->has_b=0; return; }
        if (bconst && bv == 1.0f) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    if (n->op == CCVM_OP_DIV) {
        if (bconst && bv == 1.0f) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    /* double neg / not. NOT(NOT(x)) is x only when x is already 0 or 1: for any other
     * value it is the way to turn "non-zero" into 1. */
    if ((n->op == CCVM_OP_NEG || n->op == CCVM_OP_NOT) && n->has_a && n->a_node < b->node_count) {
        Node *src = &b->nodes[n->a_node];
        if (src->op == n->op && src->has_a && src->a_node < b->node_count &&
            (n->op == CCVM_OP_NEG || node_is_canonical_bool(&b->nodes[src->a_node]))) {
            n->op = 0xFFFF; n->a_node = src->a_node; return;
        }
    }
    /* No cast round-trip elimination: f32 -> i32 -> f32 truncates, and i32 -> f32 -> i32
     * rounds above 2^24, so neither pair is the identity. */
    /* x xor x => 0 (logical xor: both sides are "non-zero" or both are not, NaN included) */
    if (n->op == CCVM_OP_XOR && n->has_a && n->has_b && n->a_node == n->b_node) {
        n->op = CCVM_OP_CONST; n->has_const=1; n->const_value=0.0f; n->has_a=0; n->has_b=0; return;
    }

    if (level < CCVM_OPT_O2) return;

    /* i32 folding. These opcodes are not in is_pure_op, so this has to come before that
     * gate. Arithmetic wraps and the float cast saturates, as the VM does. */
    {
        int32_t ai=0, bi=0;
        int ai_c = (n->has_a && n->a_node < b->node_count) ? node_is_const_i32(&b->nodes[n->a_node], &ai) : 0;
        int bi_c = (n->has_b && n->b_node < b->node_count) ? node_is_const_i32(&b->nodes[n->b_node], &bi) : 0;
        uint32_t au=(uint32_t)ai, bu=(uint32_t)bi;
        int32_t ri=0; int foldi=0;
        if (n->op == CCVM_OP_ADD_I32 && ai_c && bi_c) { ri = (int32_t)(au+bu); foldi=1; }
        else if (n->op == CCVM_OP_SUB_I32 && ai_c && bi_c) { ri = (int32_t)(au-bu); foldi=1; }
        else if (n->op == CCVM_OP_MUL_I32 && ai_c && bi_c) { ri = (int32_t)(au*bu); foldi=1; }
        else if (n->op == CCVM_OP_F32_TO_I32 && aconst) {
            if (av != av) ri = 0;
            else if (av >= 2147483648.0f) ri = INT32_MAX;
            else if (av <= -2147483648.0f) ri = INT32_MIN;
            else ri = (int32_t)av;
            foldi=1;
        }
        if (foldi) { n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=1; n->const_i32=ri; n->const_value=0; n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_I32; return; }
        if ((n->op==CCVM_OP_CMP_LT_I32 || n->op==CCVM_OP_CMP_EQ_I32) && ai_c && bi_c) {
            float rf = 0.0f;
            if (n->op==CCVM_OP_CMP_LT_I32) rf = (ai < bi) ? 1.0f:0.0f;
            if (n->op==CCVM_OP_CMP_EQ_I32) rf = (ai == bi) ? 1.0f:0.0f;
            n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=0; n->const_value=rf; n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_BOOL; return;
        }
        if (n->op == CCVM_OP_I32_TO_F32 && ai_c) { n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=0; n->const_value=(float)ai; n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_F32; return; }
    }

    if (!is_pure_op(n->op)) return;

    /* constant folding */
    if (n->op == CCVM_OP_CONST) return;
    float r = 0.0f; int fold = 0;
    if (n->op == CCVM_OP_MUX && aconst) {
        /* cond const: select b or c */
        n->op = 0xFFFF;
        if (av != 0.0f) { n->a_node = n->c_node; } else { n->a_node = n->b_node; }
        n->has_b=0; n->has_c=0; return;
    }
    if (n->op == CCVM_OP_NEG && aconst) { r = -av; fold = 1; }
    else if (n->op == CCVM_OP_ABS && aconst) { r = av < 0 ? -av : av; fold = 1; }
    else if (n->op == CCVM_OP_NOT && aconst) { r = (av == 0.0f) ? 1.0f : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_ADD && aconst && bconst) { r = av + bv; fold = 1; }
    else if (n->op == CCVM_OP_SUB && aconst && bconst) { r = av - bv; fold = 1; }
    else if (n->op == CCVM_OP_MUL && aconst && bconst) { r = av * bv; fold = 1; }
    else if (n->op == CCVM_OP_DIV && aconst && bconst) { r = (bv != 0.0f) ? (av / bv) : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_MIN && aconst && bconst) { r = av < bv ? av : bv; fold = 1; }
    else if (n->op == CCVM_OP_MAX && aconst && bconst) { r = av > bv ? av : bv; fold = 1; }
    else if (n->op == CCVM_OP_CMP_GT && aconst && bconst) { r = (av > bv) ? 1.0f : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_CMP_GE && aconst && bconst) { r = (av >= bv) ? 1.0f : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_CMP_LT && aconst && bconst) { r = (av < bv) ? 1.0f : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_CMP_LE && aconst && bconst) { r = (av <= bv) ? 1.0f : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_CMP_EQ && aconst && bconst) { r = (av == bv) ? 1.0f : 0.0f; fold = 1; }
    else if (n->op == CCVM_OP_CMP_NE && aconst && bconst) { r = (av != bv) ? 1.0f : 0.0f; fold = 1; }
    if (fold) {
        n->op = CCVM_OP_CONST; n->has_const = 1; n->const_value = r; n->has_a = n->has_b = n->has_c = 0;
    }
}


typedef struct { uint32_t bits; int used; } ConstEnt;

static int find_or_add_const(ConstEnt *c, size_t *count, size_t cap, uint32_t bits, uint16_t *idx_out) {
    for (size_t i=0;i<*count;i++) { if (c[i].used && c[i].bits == bits) { *idx_out = (uint16_t)i; return 1; } }
    if (*count >= cap) return 0;
    c[*count].bits = bits; c[*count].used = 1; *idx_out = (uint16_t)(*count); (*count)++; return 1;
}
static int add_const_block(ConstEnt *c, size_t *count, size_t cap, const uint32_t *bits, size_t n, uint16_t *idx_out) {
    if (*count + n > cap) return 0;
    *idx_out = (uint16_t)(*count);
    for (size_t i=0;i<n;i++) { c[*count].bits = bits[i]; c[*count].used = 1; (*count)++; }
    return 1;
}

bool ccvm_build_emit(ccvm_builder_t *b, uint8_t **out_blob, size_t *out_size) {
    if (!b || !out_blob || !out_size) return false;
    *out_blob = NULL; *out_size = 0;
    if (b->err[0]) return false;

    /* Every operand must name an earlier node and every output an existing one. The
     * passes below index arrays with these, and a caller can hand in CCVM_REF_NONE
     * (the typed layer returns it on a type error) or a misspelled name's lookup. */
    for (size_t i=0;i<b->node_count;i++) {
        const Node *n = &b->nodes[i];
        if ((n->has_a && n->a_node >= i) || (n->has_b && n->b_node >= i) || (n->has_c && n->c_node >= i)) {
            snprintf(b->err, sizeof(b->err), "node %u has an operand that is not an earlier node", (unsigned)i);
            return false;
        }
    }
    for (size_t i=0;i<b->out_count;i++) {
        if (b->outs[i].src_node >= b->node_count) {
            snprintf(b->err, sizeof(b->err), "output id %u has no source node", (unsigned)b->outs[i].id);
            return false;
        }
    }

    int opt = b->opt_level;
    uint32_t *remap = (uint32_t*)malloc(b->node_count * sizeof(uint32_t));
    uint8_t *alive = (uint8_t*)calloc(b->node_count, 1);
    if (!remap || !alive) { free(remap); free(alive); set_err(b,"oom"); return false; }
    for (size_t i=0;i<b->node_count;i++) remap[i] = (uint32_t)i;

    /* simplify / CSE */
    for (size_t i=0;i<b->node_count;i++) {
        Node *n = &b->nodes[i];
        if (n->is_input) continue;
        simplify_node(b, n, remap, opt);
        /* identity elimination: op==0xFFFF means alias to a_node */
        if (n->op == 0xFFFF) { remap[i] = remap_ref(remap, n->a_node); continue; }
        /* CSE */
        if (opt >= CCVM_OPT_O2 && is_pure_op(n->op)) {
            int found = -1;
            for (size_t j=0;j<i;j++) {
                Node *m = &b->nodes[j];
                if (remap[j] != (uint32_t)j) continue; /* only canonical */
                if (m->op != n->op) continue;
                if (m->op == CCVM_OP_CONST) {
                    /* same kind and same bits: an i32 const keeps const_value at 0, and +0.0 is not -0.0 */
                    if (m->has_const && n->has_const && !m->const_is_i32 == !n->const_is_i32 &&
                        node_const_bits(m) == node_const_bits(n)) { found = (int)j; break; }
                    continue;
                }
                if (m->has_a==n->has_a && m->has_b==n->has_b && m->has_c==n->has_c &&
                    m->a_node==n->a_node && m->b_node==n->b_node && m->c_node==n->c_node && m->flags==n->flags &&
                    /* constants a node carries itself (SCALE factor/offset) */
                    m->has_const==n->has_const && m->imm==n->imm && m->const_i32==n->const_i32 &&
                    memcmp(&m->const_value,&n->const_value,sizeof(float))==0) { found=(int)j; break; }
            }
            if (found >= 0) { remap[i] = (uint32_t)found; continue; }
        }
    }

    /* DCE: mark live from outputs */
    if (opt >= CCVM_OPT_O1) {
        /* mark outputs */
        for (size_t i=0;i<b->out_count;i++) {
            uint32_t sn = remap_ref(remap, b->outs[i].src_node);
            if (sn < b->node_count) alive[sn] = 1;
        }
        /* propagate backwards */
        for (int i=(int)b->node_count-1;i>=0;i--) {
            Node *n = &b->nodes[i];
            if (n->is_input) { alive[i] = 1; continue; }
            if (!alive[i]) continue;
            if (remap[i] != (uint32_t)i) { alive[remap[i]] = 1; continue; }
            if (n->has_a && n->a_node < b->node_count) alive[n->a_node] = 1;
            if (n->has_b && n->b_node < b->node_count) alive[n->b_node] = 1;
            if (n->has_c && n->c_node < b->node_count) alive[n->c_node] = 1;
        }
        /* inputs always alive */
        for (size_t i=0;i<b->node_count;i++) if (b->nodes[i].is_input) alive[i]=1;
    } else {
        for (size_t i=0;i<b->node_count;i++) alive[i]=1;
    }

    /* compute emit order: inputs conceptually first, then non-input nodes in builder order.
     * We'll emit only non-input nodes as instructions. */
    size_t emit_count = 0;
    for (size_t i=0;i<b->node_count;i++) {
        if (b->nodes[i].is_input) continue;
        if (remap[i] != (uint32_t)i) continue;
        if (!alive[i]) continue;
        emit_count++;
    }

    /* map node index -> emit index (or -1) */
    int *emit_index = (int*)malloc(b->node_count * sizeof(int));
    int *last_use = (int*)malloc(b->node_count * sizeof(int));
    uint8_t *pinned = (uint8_t*)calloc(b->node_count, 1);
    if (!emit_index || !last_use || !pinned) { free(remap); free(alive); free(emit_index); free(last_use); free(pinned); set_err(b,"oom"); return false; }
    for (size_t i=0;i<b->node_count;i++) { emit_index[i] = -1; last_use[i] = -1; }

    int ei = 0;
    for (size_t i=0;i<b->node_count;i++) {
        if (b->nodes[i].is_input) continue;
        if (remap[i] != (uint32_t)i) continue;
        if (!alive[i]) continue;
        emit_index[i] = ei++;
    }

    /* last use from instruction args */
    ei = 0;
    for (size_t i=0;i<b->node_count;i++) {
        Node *n = &b->nodes[i];
        if (n->is_input) continue;
        if (remap[i] != (uint32_t)i) continue;
        if (!alive[i]) continue;
        if (n->has_a && n->a_node < b->node_count) last_use[n->a_node] = ei;
        if (n->has_b && n->b_node < b->node_count) last_use[n->b_node] = ei;
        if (n->has_c && n->c_node < b->node_count) last_use[n->c_node] = ei;
        ei++;
    }
    /* outputs pin their source slots and count as last use at end */
    for (size_t i=0;i<b->out_count;i++) {
        uint32_t sn = remap_ref(remap, b->outs[i].src_node);
        if (sn < b->node_count) { last_use[sn] = ei; pinned[sn] = 1; }
    }
    /* inputs are pinned (host-facing slots) */
    for (size_t i=0;i<b->node_count;i++) if (b->nodes[i].is_input) pinned[i] = 1;

    /* assign slots */
    uint16_t slot_count = 0;
    /* input slots fixed first */
    for (size_t i=0;i<b->node_count;i++) {
        if (b->nodes[i].is_input) b->nodes[i].slot = slot_count++;
    }

    /* free slot pool */
    uint16_t free_slots[1024];
    int free_count = 0;

    /* helper to free a node's slot if eligible */
    #define MAYBE_FREE_NODE(node_idx, cur_ei) do { \
        uint32_t _ni = (node_idx); \
        if (_ni < b->node_count && !pinned[_ni] && last_use[_ni] == (cur_ei)) { \
            if (free_count < 1024) free_slots[free_count++] = b->nodes[_ni].slot; \
            last_use[_ni] = -2; \
        } \
    } while(0)

    ei = 0;
    for (size_t i=0;i<b->node_count;i++) {
        Node *n = &b->nodes[i];
        if (n->is_input) continue;
        if (remap[i] != (uint32_t)i) continue;
        if (!alive[i]) continue;

        /* allocate dst slot (prefer reuse) */
        if (free_count > 0) {
            n->slot = free_slots[--free_count];
        } else {
            n->slot = slot_count++;
        }

        /* after reading args and writing dst, free sources whose last use is here */
        if (n->has_a) { uint32_t rn=remap_ref(remap,n->a_node); MAYBE_FREE_NODE(rn, ei); }
        if (n->has_b) { uint32_t rn=remap_ref(remap,n->b_node); MAYBE_FREE_NODE(rn, ei); }
        if (n->has_c) { uint32_t rn=remap_ref(remap,n->c_node); MAYBE_FREE_NODE(rn, ei); }
        ei++;
    }
    #undef MAYBE_FREE_NODE

    /* assign state bases */
    uint16_t state_words = 0;
    for (size_t i=0;i<b->node_count;i++) {
        Node *n=&b->nodes[i];
        if (n->is_input) continue;
        if (remap[i] != (uint32_t)i) continue;
        if (!alive[i]) continue;
        if (n->extra_state_words > 0) { n->state_base = state_words; state_words += n->extra_state_words; }
    }

    /* gather consts */
    ConstEnt consts[1024]; memset(consts,0,sizeof(consts)); size_t const_count = 0;

    /* build instructions */
    size_t instr_cap = emit_count + 1;
    ccvm_instr_t *instrs = (ccvm_instr_t*)calloc(instr_cap, sizeof(ccvm_instr_t));
    if (!instrs) { free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"oom"); return false; }
    size_t instr_count = 0;

    for (size_t i=0;i<b->node_count;i++) {
        Node *n = &b->nodes[i];
        if (n->is_input) continue;
        if (remap[i] != (uint32_t)i) continue;
        if (!alive[i]) continue;
        ccvm_instr_t ins; memset(&ins,0,sizeof(ins));
        ins.op = n->op;
        ins.dst = n->slot;
        if (n->op == CCVM_OP_CONST) {
            uint16_t ci=0;
            uint32_t bits = node_const_bits(n);
            if (!find_or_add_const(consts,&const_count,1024,bits,&ci)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a = ci;
        } else if (n->op == CCVM_OP_SCALE) {
            uint16_t cf=0, co=0; uint32_t fb=0, ob=0; memcpy(&fb,&n->const_value,4); memcpy(&ob,&n->const_i32,4);
            if (!find_or_add_const(consts,&const_count,1024,fb,&cf)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,ob,&co)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.a = b->nodes[rn].slot; }
            ins.b=cf; ins.c=co;
        } else if (n->op == CCVM_OP_EDGE_RISE || n->op == CCVM_OP_EDGE_FALL) {
            ins.a = n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_DELAY_ON || n->op == CCVM_OP_DELAY_OFF) {
            uint16_t ci=0;
            uint32_t bits=0; memcpy(&bits, &n->const_value, 4);
            if (!find_or_add_const(consts,&const_count,1024,bits,&ci)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a = n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c = ci;
        } else if (n->op == CCVM_OP_SR_LATCH) {
            ins.a = n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_TOGGLE) {
            ins.a = n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
            if (n->has_c) { uint32_t rn = remap_ref(remap, n->c_node); if (rn < b->node_count) ins.flags = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_SLEW) {
            uint16_t cu=0, cd=0; uint32_t upbits=0; memcpy(&upbits,&n->const_value,4);
            float down=0; memcpy(&down,&n->const_i32,4); uint32_t downbits=0; memcpy(&downbits,&down,4);
            if (!find_or_add_const(consts,&const_count,1024,upbits,&cu)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,downbits,&cd)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=cu; ins.flags=cd;
        } else if (n->op == CCVM_OP_MIN_HOLD || n->op == CCVM_OP_MAX_HOLD || n->op == CCVM_OP_TIMER_MS) {
            ins.a=n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_COUNTER) {
            ins.a=n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
            if (n->has_c) { uint32_t rn = remap_ref(remap, n->c_node); if (rn < b->node_count) ins.flags = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_LPF_1P) {
            uint16_t ci=0; uint32_t bits=0; memcpy(&bits,&n->const_value,4);
            if (!find_or_add_const(consts,&const_count,1024,bits,&ci)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=ci;
        } else if (n->op == CCVM_OP_HYST) {
            uint16_t cu=0, cl=0; uint32_t ub=0; memcpy(&ub,&n->const_value,4);
            uint32_t lb=0; memcpy(&lb,&n->const_i32,4);
            if (!find_or_add_const(consts,&const_count,1024,ub,&cu)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,lb,&cl)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=cu; ins.flags = (uint16_t)((n->flags & 0x8000) | (cl & 0x7FFF));
        } else if (n->op == CCVM_OP_CHANGED) {
            uint16_t c0=0,c1i=0; uint32_t b0=0,b1=0; memcpy(&b0,&n->const_value,4); memcpy(&b1,&n->const_i32,4);
            if (!find_or_add_const(consts,&const_count,1024,b0,&c0)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,b1,&c1i)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=c0; ins.flags=c1i;
        } else if (n->op == CCVM_OP_FLASH) {
            uint32_t blk[2]; memcpy(&blk[0],&n->const_value,4); memcpy(&blk[1],&n->const_i32,4);
            uint16_t c0=0; if (!add_const_block(consts,&const_count,1024,blk,2,&c0)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=c0;
        } else if (n->op == CCVM_OP_PULSE) {
            uint32_t blk[4]; float toff; memcpy(&toff,&n->b_node,4); float flagsf=(float)(uint32_t)n->flags;
            memcpy(&blk[0],&n->const_value,4); memcpy(&blk[1],&n->const_i32,4); memcpy(&blk[2],&toff,4); memcpy(&blk[3],&flagsf,4);
            uint16_t c0=0; if (!add_const_block(consts,&const_count,1024,blk,4,&c0)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=c0;
        } else if (n->op == CCVM_OP_TABLE1D) {
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.a = b->nodes[rn].slot; }
            ins.b = n->imm;
        } else {
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.a = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_c) { uint32_t rn = remap_ref(remap, n->c_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
            ins.flags = n->flags;
        }
        instrs[instr_count++] = ins;
    }
    memset(&instrs[instr_count],0,sizeof(ccvm_instr_t));
    instrs[instr_count++].op = CCVM_OP_END;

    /* count inputs */
    uint16_t input_count = 0;
    for (size_t i=0;i<b->node_count;i++) if (b->nodes[i].is_input) input_count++;

    /* compute sizes */
    uint32_t off = (uint32_t)sizeof(ccvm_header_t);
    uint32_t instr_bytes = (uint32_t)instr_count * (uint32_t)sizeof(ccvm_instr_t);
    off = align4_u32(off + instr_bytes);
    uint32_t const_bytes = (uint32_t)const_count * 4u;
    off += const_bytes;
    uint32_t in_bytes = (uint32_t)input_count * (uint32_t)sizeof(ccvm_io_desc_t);
    off = align4_u32(off + in_bytes);
    uint32_t out_bytes = (uint32_t)b->out_count * (uint32_t)sizeof(ccvm_io_desc_t);
    off = align4_u32(off + out_bytes);
    uint32_t st_bytes = (uint32_t)state_words * 4u;
    off += st_bytes;
    uint32_t tbl_bytes = (uint32_t)b->table_count * (uint32_t)sizeof(ccvm_table_desc_t);
    off += tbl_bytes;
    uint32_t td_bytes = (uint32_t)b->table_data_count * 4u;
    off += td_bytes;
    uint32_t total = off;

    uint8_t *buf = (uint8_t*)calloc(1, total);
    if (!buf) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"oom"); return false; }

    ccvm_header_t *h = (ccvm_header_t*)buf;
    h->magic = CCVM_MAGIC;
    h->version = CCVM_VERSION;
    h->instr_count = (uint16_t)instr_count;
    h->slot_count = slot_count;
    h->state_words = state_words;
    h->const_count = (uint16_t)const_count;
    h->input_count = input_count;
    h->output_count = (uint16_t)b->out_count;
    h->table_count = (uint16_t)b->table_count;
    h->reserved = 0;

    uint32_t w = (uint32_t)sizeof(ccvm_header_t);
    memcpy(buf + w, instrs, instr_bytes);
    w = align4_u32(w + instr_bytes);

    for (size_t i=0;i<const_count;i++) {
        uint32_t bits = consts[i].bits;
        memcpy(buf + w, &bits, 4);
        w += 4;
    }

    for (size_t i=0;i<b->node_count;i++) {
        if (!b->nodes[i].is_input) continue;
        ccvm_io_desc_t d; d.id = b->nodes[i].input_id; d.slot = b->nodes[i].slot; d.type = b->nodes[i].input_type;
        memcpy(buf + w, &d, sizeof(d));
        w += (uint32_t)sizeof(d);
    }
    w = align4_u32(w);

    for (size_t i=0;i<b->out_count;i++) {
        uint32_t sn = remap_ref(remap, b->outs[i].src_node);
        ccvm_io_desc_t d; d.id = b->outs[i].id; d.slot = b->nodes[sn].slot; d.type = b->outs[i].type;
        memcpy(buf + w, &d, sizeof(d));
        w += (uint32_t)sizeof(d);
    }
    w = align4_u32(w);

    for (size_t i=0;i<b->table_count;i++) { memcpy(buf+w, &b->tables[i].desc, sizeof(ccvm_table_desc_t)); w += (uint32_t)sizeof(ccvm_table_desc_t); }
    for (size_t i=0;i<b->table_data_count;i++) { memcpy(buf+w, &b->table_data[i], 4); w += 4; }

    free(instrs);
    free(emit_index);
    free(last_use);
    free(pinned);
    free(remap);
    free(alive);
    *out_blob = buf;
    *out_size = total;
    return true;
}

static float op_cost_units(uint16_t op) {
    switch(op){
        case CCVM_OP_NEG: return 1.00f;
        case CCVM_OP_I32_TO_F32: return 1.00f;
        case CCVM_OP_F32_TO_I32: return 1.01f;
        case CCVM_OP_BIT_NOT: return 1.01f;
        case CCVM_OP_NOT: return 1.04f;
        case CCVM_OP_ABS: return 1.04f;
        case CCVM_OP_MUL_I32: return 1.05f;
        case CCVM_OP_OR: return 1.05f;
        case CCVM_OP_ADD: return 1.07f;
        case CCVM_OP_MUL: return 1.07f;
        case CCVM_OP_SUB_I32: return 1.07f;
        case CCVM_OP_BIT_XOR: return 1.07f;
        case CCVM_OP_ADD_I32: return 1.08f;
        case CCVM_OP_BIT_OR: return 1.08f;
        case CCVM_OP_SHR: return 1.08f;
        case CCVM_OP_BIT_AND: return 1.08f;
        case CCVM_OP_SHL: return 1.08f;
        case CCVM_OP_CMP_LT_I32: return 1.10f;
        case CCVM_OP_CMP_GT: return 1.10f;
        case CCVM_OP_CMP_NE: return 1.11f;
        case CCVM_OP_CMP_EQ: return 1.11f;
        case CCVM_OP_CMP_GE: return 1.11f;
        case CCVM_OP_MAX: return 1.11f;
        case CCVM_OP_CMP_LT: return 1.12f;
        case CCVM_OP_CMP_LE: return 1.13f;
        case CCVM_OP_MIN: return 1.13f;
        case CCVM_OP_CMP_EQ_I32: return 1.13f;
        case CCVM_OP_SUB: return 1.16f;
        case CCVM_OP_SCALE: return 1.19f;
        case CCVM_OP_XOR: return 1.20f;
        case CCVM_OP_CLAMP_I32: return 1.23f;
        case CCVM_OP_MUX: return 1.27f;
        case CCVM_OP_DIV: return 1.29f;
        case CCVM_OP_MOD_I32: return 1.31f;
        case CCVM_OP_DIV_I32: return 1.32f;
        case CCVM_OP_AND: return 1.34f;
        case CCVM_OP_EDGE_RISE: return 1.46f;
        case CCVM_OP_EDGE_FALL: return 1.56f;
        case CCVM_OP_LPF_1P: return 1.57f;
        case CCVM_OP_HYST: return 1.63f;
        case CCVM_OP_SLEW: return 1.64f;
        case CCVM_OP_SR_LATCH: return 1.72f;
        case CCVM_OP_TIMER_MS: return 1.73f;
        case CCVM_OP_COUNTER: return 1.77f;
        case CCVM_OP_MOD: return 1.86f;
        case CCVM_OP_DELAY_OFF: return 1.91f;
        case CCVM_OP_MAX_HOLD: return 1.92f;
        case CCVM_OP_MIN_HOLD: return 1.94f;
        case CCVM_OP_DELAY_ON: return 1.94f;
        case CCVM_OP_CLAMP: return 1.98f;
        case CCVM_OP_FLASH: return 1.99f;
        case CCVM_OP_IN_RANGE: return 2.00f;
        case CCVM_OP_TABLE1D: return 2.04f;
        case CCVM_OP_TABLE2D: return 2.20f;
        case CCVM_OP_TOGGLE: return 2.28f;
        case CCVM_OP_CHANGED: return 2.51f;
        case CCVM_OP_PULSE: return 3.47f;
        case CCVM_OP_END: return 0.0f;
        case CCVM_OP_CONST: return 1.0f;
        case CCVM_OP_LOAD_INPUT: return 1.0f;
        case CCVM_OP_STORE_OUTPUT: return 1.0f;
        default: return 1.0f;
    }
}

ccvm_build_estimate_t ccvm_build_estimate(const uint8_t *blob, size_t size) {
    ccvm_build_estimate_t e; memset(&e,0,sizeof(e));
    ccvm_program_t p;
    if (!ccvm_program_load(blob,(uint32_t)size,&p)) return e;
    e.instr_count = p.header->instr_count;
    for (uint16_t i=0;i<p.header->instr_count;i++) e.total_units += op_cost_units(p.instrs[i].op);
    return e;
}

bool ccvm_build_emit_file(ccvm_builder_t *b, const char *path) {
    uint8_t *blob=NULL; size_t size=0;
    if (!ccvm_build_emit(b, &blob, &size)) return false;
    FILE *f = fopen(path, "wb");
    if (!f) { free(blob); set_err(b, "fopen failed"); return false; }
    size_t wr = fwrite(blob, 1, size, f);
    fclose(f);
    free(blob);
    if (wr != size) { set_err(b, "write failed"); return false; }
    return true;
}
