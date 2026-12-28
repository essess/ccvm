#include "ccvm_build.h"
#include "ccvm.h"
#include "ccvm_fx.h"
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
    ccvm_fx_t const_fx;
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
    uint32_t tag;       /* host-assigned tag for debug metadata */
    char name[CCVM_BUILD_NAME_MAX]; /* host label for debug metadata */
    uint32_t init_node; /* optional init input ref */
    int has_init;
    uint16_t init_flag_state;
} Node;

typedef struct {
    uint32_t id;
    uint16_t type;
    uint32_t src_node;
    uint16_t src_out;
    uint32_t tag;
    char name[CCVM_BUILD_NAME_MAX];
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
    ccvm_fx_t *table_data;
    size_t table_data_count;
    size_t table_data_cap;
    int opt_level;
    char err[256];
    uint32_t current_tag;
    char current_name[CCVM_BUILD_NAME_MAX];
    ccvm_build_node_info_t *dbg_nodes;
    uint32_t dbg_node_count;
    ccvm_build_io_info_t *dbg_inputs;
    uint32_t dbg_input_count;
    ccvm_build_io_info_t *dbg_outputs;
    uint32_t dbg_output_count;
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
    free(b->dbg_nodes);
    free(b->dbg_inputs);
    free(b->dbg_outputs);
    free(b);
}

static uint32_t push_node(ccvm_builder_t *b, Node n) {
    if (b->node_count == b->node_cap) {
        size_t nc = b->node_cap ? b->node_cap * 2 : 32;
        Node *nn = (Node*)realloc(b->nodes, nc * sizeof(Node));
        if (!nn) { set_err(b, "oom"); return UINT32_MAX; }
        b->nodes = nn; b->node_cap = nc;
    }
    n.tag = b->current_tag;
    memcpy(n.name, b->current_name, CCVM_BUILD_NAME_MAX);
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
        case CCVM_OP_I32_TO_FX: return CCVM_TYPE_FX;
        case CCVM_OP_FX_TO_I32: return CCVM_TYPE_I32;
        case CCVM_OP_U32_TO_FX: return CCVM_TYPE_FX;
        case CCVM_OP_FX_TO_U32: return CCVM_TYPE_U32;
        default:
            if (a < b->node_count) return b->nodes[a].out_type;
            if (bb_ < b->node_count) return b->nodes[bb_].out_type;
            return CCVM_TYPE_FX;
    }
}

ccvm_ref_t ccvm_build_const_fx(ccvm_builder_t *b, ccvm_fx_t value) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = CCVM_OP_CONST;
    n.const_fx = value;
    n.has_const = 1;
    n.out_type = CCVM_TYPE_FX;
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
ccvm_ref_t ccvm_build_const_u32(ccvm_builder_t *b, uint32_t value) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = CCVM_OP_CONST;
    n.const_i32 = (int32_t)value;
    n.has_const = 1;
    n.const_is_i32 = 1;
    n.out_type = CCVM_TYPE_U32;
    return make_ref(push_node(b, n));
}

ccvm_ref_t ccvm_build_op1(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = op; n.a_node = a; n.a_out = 0; n.has_a = 1;
    n.out_type = infer_out_type(b, op, a, UINT32_MAX);
    return make_ref(push_node(b, n));
}

ccvm_ref_t ccvm_build_op2(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = op; n.a_node = a; n.a_out = 0; n.has_a = 1;
    n.b_node = b_node; n.b_out = 0; n.has_b = 1;
    n.out_type = infer_out_type(b, op, a, b_node);
    return make_ref(push_node(b, n));
}

ccvm_ref_t ccvm_build_op3(ccvm_builder_t *b, uint16_t op, ccvm_ref_t a, ccvm_ref_t b_node, ccvm_ref_t c_node) {
    Node n; memset(&n, 0, sizeof(n));
    n.op = op;
    n.a_node = a; n.a_out = 0; n.has_a = 1;
    n.b_node = b_node; n.b_out = 0; n.has_b = 1;
    n.c_node = c_node; n.c_out = 0; n.has_c = 1;
    n.out_type = infer_out_type(b, op, b_node, c_node);
    return make_ref(push_node(b, n));
}

ccvm_ref_t ccvm_build_edge_rise(ccvm_builder_t *b, ccvm_ref_t in) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_EDGE_RISE; n.extra_state_words=1; n.a_node=in; n.has_a=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_edge_fall(ccvm_builder_t *b, ccvm_ref_t in) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_EDGE_FALL; n.extra_state_words=1; n.a_node=in; n.has_a=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_delay_on(ccvm_builder_t *b, ccvm_ref_t in, uint32_t delay_us) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_DELAY_ON; n.extra_state_words=2; n.a_node=in; n.has_a=1; n.const_fx=(ccvm_fx_t)delay_us; n.has_const=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_delay_off(ccvm_builder_t *b, ccvm_ref_t in, uint32_t delay_us) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_DELAY_OFF; n.extra_state_words=2; n.a_node=in; n.has_a=1; n.const_fx=(ccvm_fx_t)delay_us; n.has_const=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_sr_latch(ccvm_builder_t *b, ccvm_ref_t set, ccvm_ref_t reset) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_SR_LATCH; n.extra_state_words=1; n.a_node=set; n.has_a=1; n.b_node=reset; n.has_b=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_hysteresis(ccvm_builder_t *b, ccvm_ref_t in, ccvm_fx_t upper, ccvm_fx_t lower, bool polarity_high) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_HYST; n.extra_state_words=1; n.a_node=in; n.has_a=1;
    n.const_fx=upper; n.has_const=1; /* store upper in const_fx, lower in const_i32 bits */
    n.const_i32=(int32_t)lower;
    n.flags = polarity_high ? 0x8000 : 0;
    n.imm = 0xFFFF; /* marker */
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_toggle(ccvm_builder_t *b, ccvm_ref_t trig, ccvm_ref_t set, ccvm_ref_t reset) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_TOGGLE; n.extra_state_words=2; n.a_node=trig; n.has_a=1; n.b_node=set; n.has_b=1; n.c_node=reset; n.has_c=1; return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_changed(ccvm_builder_t *b, ccvm_ref_t in, ccvm_fx_t threshold, uint32_t time_on_us) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_CHANGED; n.extra_state_words=4; n.a_node=in; n.has_a=1;
    n.const_fx=threshold; n.has_const=1; n.const_i32=(int32_t)time_on_us; n.imm=0xFFFD;
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_flash(ccvm_builder_t *b, ccvm_ref_t enable, uint32_t time_on_us, uint32_t time_off_us) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_FLASH; n.extra_state_words=2; n.a_node=enable; n.has_a=1;
    n.const_fx=(ccvm_fx_t)time_on_us; n.has_const=1; n.const_i32=(int32_t)time_off_us; n.imm=0xFFFE;
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_pulse(ccvm_builder_t *b, ccvm_ref_t trig, uint32_t count, uint32_t time_on_us, uint32_t time_off_us, bool retrigger, bool rising) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_PULSE; n.extra_state_words=4; n.a_node=trig; n.has_a=1;
    n.const_fx=(ccvm_fx_t)count; n.has_const=1; n.const_i32=(int32_t)time_on_us;
    n.flags = (uint16_t)((retrigger?1:0) | (rising?2:0));
    n.imm = 0xFFFC;
    n.b_node = time_off_us; n.has_b = 0;
    n.c_node = 0;
    return make_ref(push_node(b,n));
}

static int push_fx(ccvm_builder_t *b, const ccvm_fx_t *v, uint16_t n, uint16_t *off_out) {
    if (b->table_data_count + n > b->table_data_cap) {
        size_t nc = b->table_data_cap ? b->table_data_cap*2 : 64;
        while (nc < b->table_data_count + n) nc*=2;
        ccvm_fx_t *nn = (ccvm_fx_t*)realloc(b->table_data, nc*sizeof(ccvm_fx_t));
        if(!nn){ set_err(b,"oom"); return 0; }
        b->table_data = nn; b->table_data_cap = nc;
    }
    *off_out = (uint16_t)b->table_data_count;
    for(uint16_t i=0;i<n;i++) b->table_data[b->table_data_count++] = v[i];
    return 1;
}

ccvm_ref_t ccvm_build_mod(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_MOD, a, b_); }
ccvm_ref_t ccvm_build_in_range(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi) { return ccvm_build_op3(b, CCVM_OP_IN_RANGE, x, lo, hi); }

ccvm_ref_t ccvm_build_slew(ccvm_builder_t *b, ccvm_ref_t in, ccvm_fx_t rate_up_per_ms, ccvm_fx_t rate_down_per_ms) {
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_SLEW; n.extra_state_words=1; n.a_node=in; n.has_a=1;
    n.const_fx = rate_up_per_ms; n.has_const = 1;
    n.imm = 0xFFFF; n.flags = 0xFFFF; n.out_type=CCVM_TYPE_FX;
    n.const_i32 = (int32_t)rate_down_per_ms;
    n.b_node = 0; n.has_b = 0;
    return make_ref(push_node(b,n));
}
ccvm_ref_t ccvm_build_min_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_MIN_HOLD; n.extra_state_words=2; n.a_node=in; n.has_a=1; n.b_node=reset; n.has_b=1; n.out_type=CCVM_TYPE_FX; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_max_hold(ccvm_builder_t *b, ccvm_ref_t in, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_MAX_HOLD; n.extra_state_words=2; n.a_node=in; n.has_a=1; n.b_node=reset; n.has_b=1; n.out_type=CCVM_TYPE_FX; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_counter(ccvm_builder_t *b, ccvm_ref_t inc, ccvm_ref_t dec, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_COUNTER; n.extra_state_words=1; n.a_node=inc; n.has_a=1; n.b_node=dec; n.has_b=1; n.c_node=reset; n.has_c=1; n.out_type=CCVM_TYPE_I32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_timer_us(ccvm_builder_t *b, ccvm_ref_t run, ccvm_ref_t reset) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_TIMER_US; n.extra_state_words=1; n.a_node=run; n.has_a=1; n.b_node=reset; n.has_b=1; n.out_type=CCVM_TYPE_U32; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_lpf_1p(ccvm_builder_t *b, ccvm_ref_t in, uint32_t tau_us) { Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_LPF_1P; n.extra_state_words=1; n.a_node=in; n.has_a=1; n.const_fx=(ccvm_fx_t)tau_us; n.has_const=1; n.out_type=CCVM_TYPE_FX; return make_ref(push_node(b,n)); }
ccvm_ref_t ccvm_build_div_i32(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_DIV_I32, a, b_); }
ccvm_ref_t ccvm_build_mod_i32(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_MOD_I32, a, b_); }
ccvm_ref_t ccvm_build_shl(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_SHL, a, b_); }
ccvm_ref_t ccvm_build_shr(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_SHR, a, b_); }
ccvm_ref_t ccvm_build_bit_and(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_BIT_AND, a, b_); }
ccvm_ref_t ccvm_build_bit_or(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_BIT_OR, a, b_); }
ccvm_ref_t ccvm_build_bit_xor(ccvm_builder_t *b, ccvm_ref_t a, ccvm_ref_t b_) { return ccvm_build_op2(b, CCVM_OP_BIT_XOR, a, b_); }
ccvm_ref_t ccvm_build_bit_not(ccvm_builder_t *b, ccvm_ref_t a) { return ccvm_build_op1(b, CCVM_OP_BIT_NOT, a); }
ccvm_ref_t ccvm_build_clamp_i32(ccvm_builder_t *b, ccvm_ref_t x, ccvm_ref_t lo, ccvm_ref_t hi) { return ccvm_build_op3(b, CCVM_OP_CLAMP_I32, x, lo, hi); }

ccvm_ref_t ccvm_build_table1d(ccvm_builder_t *b, ccvm_ref_t x, const ccvm_fx_t *xs, const ccvm_fx_t *ys, uint16_t count) {
    if (b->table_count == b->table_cap) {
        size_t nc = b->table_cap ? b->table_cap*2 : 8;
        Tbl *nt = (Tbl*)realloc(b->tables, nc*sizeof(Tbl));
        if(!nt){ set_err(b,"oom"); return 0; }
        b->tables = nt; b->table_cap = nc;
    }
    Tbl t; memset(&t,0,sizeof(t)); t.desc.kind=1; t.desc.x_count=count; t.desc.y_count=1;
    if(!push_fx(b,xs,count,&t.desc.x_offset)) return 0;
    if(!push_fx(b,ys,count,&t.desc.z_offset)) return 0;
    uint16_t tidx = (uint16_t)b->table_count;
    b->tables[b->table_count++] = t;
    Node n; memset(&n,0,sizeof(n)); n.op=CCVM_OP_TABLE1D; n.a_node=x; n.has_a=1; n.imm=tidx; n.out_type=CCVM_TYPE_FX; return make_ref(push_node(b,n));
}

void ccvm_build_output(ccvm_builder_t *b, uint32_t io_id, uint16_t type, ccvm_ref_t src) {
    if (b->out_count == b->out_cap) {
        size_t nc = b->out_cap ? b->out_cap * 2 : 16;
        OutDesc *nn = (OutDesc*)realloc(b->outs, nc * sizeof(OutDesc));
        if (!nn) { set_err(b, "oom"); return; }
        b->outs = nn; b->out_cap = nc;
    }
    OutDesc o; o.id = io_id; o.type = type; o.src_node = src; o.src_out = 0; o.tag = b->current_tag;
    memcpy(o.name, b->current_name, CCVM_BUILD_NAME_MAX);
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

static int node_is_const(const Node *n, ccvm_fx_t *out) {
    if (n->op == CCVM_OP_CONST && n->has_const && !n->const_is_i32) { *out = n->const_fx; return 1; }
    return 0;
}
static int node_is_const_i32(const Node *n, int32_t *out) {
    if (n->op == CCVM_OP_CONST && n->has_const && n->const_is_i32) { *out = n->const_i32; return 1; }
    return 0;
}

static uint32_t remap_ref(uint32_t *remap, uint32_t nidx) { return remap ? remap[nidx] : nidx; }

static void simplify_node(ccvm_builder_t *b, Node *n, uint32_t *remap, int level) {
    if (n->is_input) return;
    /* Capture operand types before remapping: typed lowering must follow the
     * expression's original types, not an aliased canonical node's type. */
    uint16_t orig_at = (n->has_a && n->a_node < b->node_count) ? b->nodes[n->a_node].out_type : CCVM_TYPE_FX;
    uint16_t orig_bt = (n->has_b && n->b_node < b->node_count) ? b->nodes[n->b_node].out_type : CCVM_TYPE_FX;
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
    if (n->has_a && n->has_b) {
        uint16_t at = orig_at;
        uint16_t bt = orig_bt;
        if (at == CCVM_TYPE_I32 && bt == CCVM_TYPE_I32) {
            if (n->op == CCVM_OP_ADD) n->op = CCVM_OP_ADD_I32;
            else if (n->op == CCVM_OP_SUB) n->op = CCVM_OP_SUB_I32;
            else if (n->op == CCVM_OP_MUL) n->op = CCVM_OP_MUL_I32;
            else if (n->op == CCVM_OP_CMP_LT) n->op = CCVM_OP_CMP_LT_I32;
            else if (n->op == CCVM_OP_CMP_EQ) n->op = CCVM_OP_CMP_EQ_I32;
        }
    }

    if (level < CCVM_OPT_O1) return;

    /* algebraic identities (fixed-point) */
    ccvm_fx_t av=0, bv=0, cv=0;
    int aconst = (n->has_a && n->a_node < b->node_count) ? node_is_const(&b->nodes[n->a_node], &av) : 0;
    int bconst = (n->has_b && n->b_node < b->node_count) ? node_is_const(&b->nodes[n->b_node], &bv) : 0;
    (void)cv;

    if (n->op == CCVM_OP_ADD) {
        if (aconst && av == 0 && b->node_count > n->b_node) { n->op = 0xFFFF; n->a_node = n->b_node; n->has_b=0; return; }
        if (bconst && bv == 0) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    if (n->op == CCVM_OP_SUB) {
        if (bconst && bv == 0) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    if (n->op == CCVM_OP_MUL) {
        if ((aconst && av == 0) || (bconst && bv == 0)) {
            n->op = CCVM_OP_CONST; n->has_const = 1; n->const_fx = 0; n->has_a=0; n->has_b=0; return;
        }
        if (aconst && av == CCVM_FX_ONE) { n->op = 0xFFFF; n->a_node = n->b_node; n->has_b=0; return; }
        if (bconst && bv == CCVM_FX_ONE) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    if (n->op == CCVM_OP_DIV) {
        if (aconst && av == 0) { n->op = CCVM_OP_CONST; n->has_const=1; n->const_fx=0; n->has_a=0; n->has_b=0; return; }
        if (bconst && bv == CCVM_FX_ONE) { n->op = 0xFFFF; n->has_b=0; return; }
    }
    /* x xor x => 0 (bitwise truthiness: a != 0 XOR a != 0 is false) */
    if (n->op == CCVM_OP_XOR && n->has_a && n->has_b && n->a_node == n->b_node) {
        n->op = CCVM_OP_CONST; n->has_const=1; n->const_fx=0; n->has_a=0; n->has_b=0; return;
    }
    /* NOTE: double NEG is not an identity at saturating boundaries (FX_MIN -> FX_MAX -> FX_MIN+1). */

    if (level < CCVM_OPT_O2) return;
    if (!is_pure_op(n->op)) return;
    if (n->op == CCVM_OP_CONST) return;

    /* i32 constant folding */
    {
        int32_t ai=0, bi=0;
        int ai_c = (n->has_a && n->a_node < b->node_count) ? node_is_const_i32(&b->nodes[n->a_node], &ai) : 0;
        int bi_c = (n->has_b && n->b_node < b->node_count) ? node_is_const_i32(&b->nodes[n->b_node], &bi) : 0;
        int32_t ri=0; int foldi=0;
        if (n->op == CCVM_OP_ADD_I32 && ai_c && bi_c) { ri = (int32_t)((uint32_t)ai + (uint32_t)bi); foldi=1; }
        else if (n->op == CCVM_OP_SUB_I32 && ai_c && bi_c) { ri = (int32_t)((uint32_t)ai - (uint32_t)bi); foldi=1; }
        else if (n->op == CCVM_OP_MUL_I32 && ai_c && bi_c) { ri = (int32_t)((uint32_t)ai * (uint32_t)bi); foldi=1; }
        if (foldi) { n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=1; n->const_i32=ri; n->const_fx=0; n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_I32; return; }
        if ((n->op==CCVM_OP_CMP_LT_I32 || n->op==CCVM_OP_CMP_EQ_I32) && ai_c && bi_c) {
            ccvm_fx_t rf = 0;
            if (n->op==CCVM_OP_CMP_LT_I32) rf = (ai < bi) ? CCVM_FX_ONE : 0;
            if (n->op==CCVM_OP_CMP_EQ_I32) rf = (ai == bi) ? CCVM_FX_ONE : 0;
            n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=0; n->const_fx=rf; n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_BOOL; return;
        }
        if (n->op == CCVM_OP_I32_TO_FX && ai_c) { n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=0; n->const_fx=ccvm_fx_from_int(ai); n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_FX; return; }
        if (n->op == CCVM_OP_FX_TO_I32 && aconst) { n->op=CCVM_OP_CONST; n->has_const=1; n->const_is_i32=1; n->const_i32=ccvm_fx_to_int(av); n->has_a=n->has_b=n->has_c=0; n->out_type=CCVM_TYPE_I32; return; }
    }

    /* FX constant folding (bit-exact with VM helpers) */
    ccvm_fx_t r = 0; int fold = 0;
    if (n->op == CCVM_OP_MUX && aconst) {
        n->op = 0xFFFF;
        if (av != 0) { n->a_node = n->c_node; } else { n->a_node = n->b_node; }
        n->has_b=0; n->has_c=0; return;
    }
    if (n->op == CCVM_OP_NEG && aconst) { r = ccvm_fx_neg(av); fold = 1; }
    else if (n->op == CCVM_OP_ABS && aconst) { r = ccvm_fx_abs(av); fold = 1; }
    else if (n->op == CCVM_OP_NOT && aconst) { r = (av == 0) ? CCVM_FX_ONE : 0; fold = 1; }
    else if (n->op == CCVM_OP_ADD && aconst && bconst) { r = ccvm_fx_add(av, bv); fold = 1; }
    else if (n->op == CCVM_OP_SUB && aconst && bconst) { r = ccvm_fx_sub(av, bv); fold = 1; }
    else if (n->op == CCVM_OP_MUL && aconst && bconst) { r = ccvm_fx_mul(av, bv); fold = 1; }
    else if (n->op == CCVM_OP_DIV && aconst && bconst) { r = (bv != 0) ? ccvm_fx_div(av, bv) : 0; fold = 1; }
    else if (n->op == CCVM_OP_MIN && aconst && bconst) { r = ccvm_fx_min(av, bv); fold = 1; }
    else if (n->op == CCVM_OP_MAX && aconst && bconst) { r = ccvm_fx_max(av, bv); fold = 1; }
    else if (n->op == CCVM_OP_CMP_GT && aconst && bconst) { r = (av > bv) ? CCVM_FX_ONE : 0; fold = 1; }
    else if (n->op == CCVM_OP_CMP_GE && aconst && bconst) { r = (av >= bv) ? CCVM_FX_ONE : 0; fold = 1; }
    else if (n->op == CCVM_OP_CMP_LT && aconst && bconst) { r = (av < bv) ? CCVM_FX_ONE : 0; fold = 1; }
    else if (n->op == CCVM_OP_CMP_LE && aconst && bconst) { r = (av <= bv) ? CCVM_FX_ONE : 0; fold = 1; }
    else if (n->op == CCVM_OP_CMP_EQ && aconst && bconst) { r = (av == bv) ? CCVM_FX_ONE : 0; fold = 1; }
    else if (n->op == CCVM_OP_CMP_NE && aconst && bconst) { r = (av != bv) ? CCVM_FX_ONE : 0; fold = 1; }
    if (fold) {
        n->op = CCVM_OP_CONST; n->has_const = 1; n->const_is_i32 = 0; n->const_fx = r; n->has_a = n->has_b = n->has_c = 0;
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

    free(b->dbg_nodes); b->dbg_nodes = NULL; b->dbg_node_count = 0;
    free(b->dbg_inputs); b->dbg_inputs = NULL; b->dbg_input_count = 0;
    free(b->dbg_outputs); b->dbg_outputs = NULL; b->dbg_output_count = 0;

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
                    if (m->has_const && n->has_const && m->const_is_i32 == n->const_is_i32) {
                        uint32_t mbits = 0, nbits = 0;
                        if (n->const_is_i32) { memcpy(&mbits, &m->const_i32, 4); memcpy(&nbits, &n->const_i32, 4); }
                        else { mbits = (uint32_t)m->const_fx; nbits = (uint32_t)n->const_fx; }
                        if (mbits == nbits) { found = (int)j; break; }
                    }
                    continue;
                }
                if (m->has_a==n->has_a && m->has_b==n->has_b && m->has_c==n->has_c &&
                    m->a_node==n->a_node && m->b_node==n->b_node && m->c_node==n->c_node && m->flags==n->flags) { found=(int)j; break; }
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
        if (b->nodes[i].has_init) emit_count++;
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
        if (n->has_init && n->init_node < b->node_count) last_use[remap_ref(remap, n->init_node)] = ei;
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
        if (n->has_init) { uint32_t rn=remap_ref(remap,n->init_node); MAYBE_FREE_NODE(rn, ei); }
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
        if (n->has_init) {
            if ((n->op == CCVM_OP_MIN_HOLD || n->op == CCVM_OP_MAX_HOLD) && n->extra_state_words >= 2) {
                n->init_flag_state = (uint16_t)(n->state_base + 1); /* reuse the "has value" state word */
            } else {
                n->init_flag_state = state_words;
                state_words += 1;
            }
        }
    }

    /* gather consts */
    ConstEnt consts[1024]; memset(consts,0,sizeof(consts)); size_t const_count = 0;

    /* build instructions */
    size_t instr_cap = emit_count + 1;
    ccvm_instr_t *instrs = (ccvm_instr_t*)calloc(instr_cap, sizeof(ccvm_instr_t));
    if (!instrs) { free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"oom"); return false; }
    size_t instr_count = 0;

    b->dbg_nodes = (ccvm_build_node_info_t*)calloc(b->node_count ? b->node_count : 1, sizeof(ccvm_build_node_info_t));
    if (!b->dbg_nodes) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"oom"); return false; }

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
            uint32_t bits = 0;
            if (n->const_is_i32) { memcpy(&bits, &n->const_i32, 4); }
            else { bits = (uint32_t)n->const_fx; }
            if (!find_or_add_const(consts,&const_count,1024,bits,&ci)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a = ci;
        } else if (n->op == CCVM_OP_EDGE_RISE || n->op == CCVM_OP_EDGE_FALL) {
            ins.a = n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_DELAY_ON || n->op == CCVM_OP_DELAY_OFF) {
            uint16_t ci=0;
            uint32_t bits=(uint32_t)n->const_fx;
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
            uint16_t cu=0, cd=0; uint32_t upbits=(uint32_t)n->const_fx;
            uint32_t downbits=(uint32_t)n->const_i32;
            if (!find_or_add_const(consts,&const_count,1024,upbits,&cu)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,downbits,&cd)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=cu; ins.flags=cd;
        } else if (n->op == CCVM_OP_MIN_HOLD || n->op == CCVM_OP_MAX_HOLD || n->op == CCVM_OP_TIMER_US) {
            ins.a=n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_COUNTER) {
            ins.a=n->state_base;
            if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            if (n->has_b) { uint32_t rn = remap_ref(remap, n->b_node); if (rn < b->node_count) ins.c = b->nodes[rn].slot; }
            if (n->has_c) { uint32_t rn = remap_ref(remap, n->c_node); if (rn < b->node_count) ins.flags = b->nodes[rn].slot; }
        } else if (n->op == CCVM_OP_LPF_1P) {
            uint16_t ci=0; uint32_t bits=(uint32_t)n->const_fx;
            if (!find_or_add_const(consts,&const_count,1024,bits,&ci)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=ci;
        } else if (n->op == CCVM_OP_HYST) {
            uint16_t cu=0, cl=0; uint32_t ub=(uint32_t)n->const_fx;
            uint32_t lb=(uint32_t)n->const_i32;
            if (!find_or_add_const(consts,&const_count,1024,ub,&cu)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,lb,&cl)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=cu; ins.flags = (uint16_t)((n->flags & 0x8000) | (cl & 0x7FFF));
        } else if (n->op == CCVM_OP_CHANGED) {
            uint16_t c0=0,c1i=0; uint32_t b0=(uint32_t)n->const_fx; uint32_t b1=(uint32_t)n->const_i32;
            if (!find_or_add_const(consts,&const_count,1024,b0,&c0)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            if (!find_or_add_const(consts,&const_count,1024,b1,&c1i)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=c0; ins.flags=c1i;
        } else if (n->op == CCVM_OP_FLASH) {
            uint32_t blk[2]; blk[0]=(uint32_t)n->const_fx; blk[1]=(uint32_t)n->const_i32;
            uint16_t c0=0; if (!add_const_block(consts,&const_count,1024,blk,2,&c0)) { free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"too many consts"); return false; }
            ins.a=n->state_base; if (n->has_a) { uint32_t rn = remap_ref(remap, n->a_node); if (rn < b->node_count) ins.b = b->nodes[rn].slot; }
            ins.c=c0;
        } else if (n->op == CCVM_OP_PULSE) {
            uint32_t blk[4];
            blk[0]=(uint32_t)n->const_fx; blk[1]=(uint32_t)n->const_i32; blk[2]=(uint32_t)n->b_node; blk[3]=(uint32_t)n->flags;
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
        if (n->has_init) {
            ccvm_instr_t init_ins; memset(&init_ins, 0, sizeof(init_ins));
            init_ins.op = CCVM_OP_INIT_STATE;
            init_ins.dst = n->init_flag_state;
            init_ins.a = n->state_base;
            uint32_t rn = remap_ref(remap, n->init_node);
            if (rn < b->node_count) init_ins.b = b->nodes[rn].slot;
            instrs[instr_count++] = init_ins;
        }
        {
            ccvm_build_node_info_t *di = &b->dbg_nodes[b->dbg_node_count];
            di->tag = n->tag;
            di->slot = n->slot;
            di->state_base = n->state_base;
            di->state_words = n->extra_state_words;
            di->out_type = n->out_type;
            di->pc = (uint16_t)instr_count;
            di->reserved = 0;
            memcpy(di->name, n->name, CCVM_BUILD_NAME_MAX);
            b->dbg_node_count++;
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

    if (input_count > 0) {
        b->dbg_inputs = (ccvm_build_io_info_t*)calloc(input_count, sizeof(ccvm_build_io_info_t));
        if (!b->dbg_inputs) { free(buf); free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"oom"); return false; }
    }
    if (b->out_count > 0) {
        b->dbg_outputs = (ccvm_build_io_info_t*)calloc(b->out_count, sizeof(ccvm_build_io_info_t));
        if (!b->dbg_outputs) { free(buf); free(b->dbg_inputs); b->dbg_inputs = NULL; free(instrs); free(emit_index); free(last_use); free(pinned); free(remap); free(alive); set_err(b,"oom"); return false; }
    }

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
        if (b->dbg_inputs && b->dbg_input_count < input_count) {
            ccvm_build_io_info_t *ii = &b->dbg_inputs[b->dbg_input_count++];
            ii->tag = b->nodes[i].tag;
            ii->id = b->nodes[i].input_id;
            ii->slot = b->nodes[i].slot;
            ii->type = b->nodes[i].input_type;
            memcpy(ii->name, b->nodes[i].name, CCVM_BUILD_NAME_MAX);
        }
    }
    w = align4_u32(w);

    for (size_t i=0;i<b->out_count;i++) {
        uint32_t sn = remap_ref(remap, b->outs[i].src_node);
        ccvm_io_desc_t d; d.id = b->outs[i].id; d.slot = b->nodes[sn].slot; d.type = b->outs[i].type;
        memcpy(buf + w, &d, sizeof(d));
        w += (uint32_t)sizeof(d);
        if (b->dbg_outputs) {
            ccvm_build_io_info_t *oi = &b->dbg_outputs[b->dbg_output_count++];
            oi->tag = b->outs[i].tag;
            oi->id = b->outs[i].id;
            oi->slot = b->nodes[sn].slot;
            oi->type = b->outs[i].type;
            memcpy(oi->name, b->outs[i].name, CCVM_BUILD_NAME_MAX);
        }
    }
    w = align4_u32(w);

    /* state_init section (all zeros; buffer is calloc'd) */
    w += (uint32_t)state_words * 4u;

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

static uint32_t op_cost_units(uint16_t op) {
    switch(op){
        case CCVM_OP_NEG: return 100u;
        case CCVM_OP_I32_TO_FX: return 100u;
        case CCVM_OP_FX_TO_I32: return 101u;
        case CCVM_OP_BIT_NOT: return 101u;
        case CCVM_OP_NOT: return 104u;
        case CCVM_OP_ABS: return 104u;
        case CCVM_OP_MUL_I32: return 105u;
        case CCVM_OP_OR: return 105u;
        case CCVM_OP_ADD: return 107u;
        case CCVM_OP_MUL: return 107u;
        case CCVM_OP_SUB_I32: return 107u;
        case CCVM_OP_BIT_XOR: return 107u;
        case CCVM_OP_ADD_I32: return 108u;
        case CCVM_OP_BIT_OR: return 108u;
        case CCVM_OP_SHR: return 108u;
        case CCVM_OP_BIT_AND: return 108u;
        case CCVM_OP_SHL: return 108u;
        case CCVM_OP_CMP_LT_I32: return 110u;
        case CCVM_OP_CMP_GT: return 110u;
        case CCVM_OP_CMP_NE: return 111u;
        case CCVM_OP_CMP_EQ: return 111u;
        case CCVM_OP_CMP_GE: return 111u;
        case CCVM_OP_MAX: return 111u;
        case CCVM_OP_CMP_LT: return 112u;
        case CCVM_OP_CMP_LE: return 113u;
        case CCVM_OP_MIN: return 113u;
        case CCVM_OP_CMP_EQ_I32: return 113u;
        case CCVM_OP_SUB: return 116u;
        case CCVM_OP_SCALE: return 119u;
        case CCVM_OP_XOR: return 120u;
        case CCVM_OP_CLAMP_I32: return 123u;
        case CCVM_OP_MUX: return 127u;
        case CCVM_OP_DIV: return 129u;
        case CCVM_OP_MOD_I32: return 131u;
        case CCVM_OP_DIV_I32: return 132u;
        case CCVM_OP_AND: return 134u;
        case CCVM_OP_EDGE_RISE: return 146u;
        case CCVM_OP_EDGE_FALL: return 156u;
        case CCVM_OP_LPF_1P: return 157u;
        case CCVM_OP_HYST: return 163u;
        case CCVM_OP_SLEW: return 164u;
        case CCVM_OP_SR_LATCH: return 172u;
        case CCVM_OP_TIMER_US: return 173u;
        case CCVM_OP_COUNTER: return 177u;
        case CCVM_OP_MOD: return 186u;
        case CCVM_OP_DELAY_OFF: return 191u;
        case CCVM_OP_MAX_HOLD: return 192u;
        case CCVM_OP_MIN_HOLD: return 194u;
        case CCVM_OP_DELAY_ON: return 194u;
        case CCVM_OP_CLAMP: return 198u;
        case CCVM_OP_FLASH: return 199u;
        case CCVM_OP_IN_RANGE: return 200u;
        case CCVM_OP_TABLE1D: return 204u;
        case CCVM_OP_TABLE2D: return 220u;
        case CCVM_OP_TOGGLE: return 228u;
        case CCVM_OP_CHANGED: return 251u;
        case CCVM_OP_PULSE: return 347u;
        case CCVM_OP_END: return 0u;
        case CCVM_OP_CONST: return 100u;
        case CCVM_OP_LOAD_INPUT: return 100u;
        case CCVM_OP_STORE_OUTPUT: return 100u;
        default: return 100u;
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

void ccvm_build_set_tag(ccvm_builder_t *b, uint32_t tag) {
    if (b) b->current_tag = tag;
}

void ccvm_build_set_name(ccvm_builder_t *b, const char *name) {
    if (!b) return;
    memset(b->current_name, 0, CCVM_BUILD_NAME_MAX);
    if (name) {
        size_t n = strlen(name);
        if (n > CCVM_BUILD_NAME_MAX - 1) n = CCVM_BUILD_NAME_MAX - 1;
        memcpy(b->current_name, name, n);
    }
}

void ccvm_build_attach_init(ccvm_builder_t *b, ccvm_ref_t node, ccvm_ref_t init_ref) {
    if (!b || node >= b->node_count) return;
    b->nodes[node].init_node = init_ref;
    b->nodes[node].has_init = 1;
}

void ccvm_build_set_out_type(ccvm_builder_t *b, ccvm_ref_t node, uint16_t type) {
    if (!b || node >= b->node_count) return;
    b->nodes[node].out_type = type;
}

void ccvm_build_set_flags(ccvm_builder_t *b, ccvm_ref_t node, uint16_t flags) {
    if (!b || node >= b->node_count) return;
    b->nodes[node].flags = flags;
}

bool ccvm_build_get_debug(const ccvm_builder_t *b, ccvm_build_debug_t *out) {
    if (!b || !out) return false;
    memset(out, 0, sizeof(*out));
    if (b->dbg_node_count > 0) {
        out->nodes = (const ccvm_build_node_info_t*)malloc(b->dbg_node_count * sizeof(ccvm_build_node_info_t));
        if (!out->nodes) { ccvm_build_debug_free((ccvm_build_debug_t*)out); return false; }
        memcpy((void*)out->nodes, b->dbg_nodes, b->dbg_node_count * sizeof(ccvm_build_node_info_t));
        out->node_count = b->dbg_node_count;
    }
    if (b->dbg_input_count > 0) {
        out->inputs = (const ccvm_build_io_info_t*)malloc(b->dbg_input_count * sizeof(ccvm_build_io_info_t));
        if (!out->inputs) { ccvm_build_debug_free((ccvm_build_debug_t*)out); return false; }
        memcpy((void*)out->inputs, b->dbg_inputs, b->dbg_input_count * sizeof(ccvm_build_io_info_t));
        out->input_count = b->dbg_input_count;
    }
    if (b->dbg_output_count > 0) {
        out->outputs = (const ccvm_build_io_info_t*)malloc(b->dbg_output_count * sizeof(ccvm_build_io_info_t));
        if (!out->outputs) { ccvm_build_debug_free((ccvm_build_debug_t*)out); return false; }
        memcpy((void*)out->outputs, b->dbg_outputs, b->dbg_output_count * sizeof(ccvm_build_io_info_t));
        out->output_count = b->dbg_output_count;
    }
    return true;
}

void ccvm_build_debug_free(ccvm_build_debug_t *debug) {
    if (!debug) return;
    free((void*)debug->nodes);
    free((void*)debug->inputs);
    free((void*)debug->outputs);
    memset(debug, 0, sizeof(*debug));
}
