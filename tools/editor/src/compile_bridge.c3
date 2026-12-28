module ccvm_editor::bridge;
import std::core::mem;
import std::io::file;
import ccvm_editor::graph;

struct BuildNodeInfo {
    uint tag;
    ushort slot;
    ushort state_base;
    ushort state_words;
    ushort out_type;
    ushort pc;
    ushort reserved;
    char[48] name;
}

struct BuildIoInfo {
    uint tag;
    uint id;
    ushort slot;
    ushort type;
    char[48] name;
}

struct BuildDebug {
    BuildNodeInfo* nodes;
    uint node_count;
    BuildIoInfo* inputs;
    uint input_count;
    BuildIoInfo* outputs;
    uint output_count;
}

extern fn void* ccvm_build_new();
extern fn void  ccvm_build_free(void* b);
extern fn void  ccvm_build_set_opt(void* b, int level);
extern fn void  ccvm_build_set_tag(void* b, uint tag);
extern fn void  ccvm_build_set_name(void* b, ZString name);
extern fn void  ccvm_build_set_out_type(void* b, uint node, ushort type);
extern fn void  ccvm_build_set_flags(void* b, uint node, ushort flags);
extern fn void  ccvm_build_attach_init(void* b, uint node, uint init_ref);
extern fn uint  ccvm_build_input(void* b, uint io_id, ushort type);
extern fn uint  ccvm_build_const_fx(void* b, int value);
extern fn uint  ccvm_build_const_i32(void* b, int value);
extern fn uint  ccvm_build_op1(void* b, ushort op, uint a);
extern fn uint  ccvm_build_op2(void* b, ushort op, uint a, uint b_node);
extern fn uint  ccvm_build_op3(void* b, ushort op, uint a, uint b_node, uint c_node);
extern fn void  ccvm_build_output(void* b, uint io_id, ushort type, uint src);
extern fn bool  ccvm_build_emit(void* b, void** out_blob, usz* out_size);
extern fn ZString ccvm_build_error(void* b);
extern fn bool ccvm_build_get_debug(void* b, BuildDebug* out);
extern fn uint ccvm_build_delay_on(void* b, uint in_ref, uint delay_us);
extern fn uint ccvm_build_delay_off(void* b, uint in_ref, uint delay_us);
extern fn uint ccvm_build_hysteresis(void* b, uint in_ref, int upper, int lower, bool polarity_high);
extern fn uint ccvm_build_lpf_1p(void* b, uint in_ref, uint tau_us);
extern fn uint ccvm_build_sr_latch(void* b, uint set_ref, uint reset_ref);
extern fn uint ccvm_build_toggle(void* b, uint trig_ref, uint set_ref, uint reset_ref);
extern fn uint ccvm_build_edge_rise(void* b, uint in_ref);
extern fn uint ccvm_build_edge_fall(void* b, uint in_ref);
extern fn uint ccvm_build_changed(void* b, uint in_ref, int threshold, uint time_on_us);
extern fn uint ccvm_build_flash(void* b, uint enable_ref, uint time_on_us, uint time_off_us);
extern fn uint ccvm_build_pulse(void* b, uint trig_ref, uint count, uint time_on_us, uint time_off_us, bool retrigger, bool rising);
extern fn uint ccvm_build_mod(void* b, uint a, uint b_);
extern fn uint ccvm_build_in_range(void* b, uint x, uint lo, uint hi);
extern fn uint ccvm_build_slew(void* b, uint in_ref, int rate_up_per_ms, int rate_down_per_ms);
extern fn uint ccvm_build_min_hold(void* b, uint in_ref, uint reset_ref);
extern fn uint ccvm_build_max_hold(void* b, uint in_ref, uint reset_ref);
extern fn uint ccvm_build_counter(void* b, uint inc_ref, uint dec_ref, uint reset_ref);
extern fn uint ccvm_build_timer_us(void* b, uint run_ref, uint reset_ref);
extern fn uint ccvm_build_div_i32(void* b, uint a, uint b_);
extern fn uint ccvm_build_mod_i32(void* b, uint a, uint b_);
extern fn uint ccvm_build_shl(void* b, uint a, uint b_);
extern fn uint ccvm_build_shr(void* b, uint a, uint b_);
extern fn uint ccvm_build_bit_and(void* b, uint a, uint b_);
extern fn uint ccvm_build_bit_or(void* b, uint a, uint b_);
extern fn uint ccvm_build_bit_xor(void* b, uint a, uint b_);
extern fn uint ccvm_build_bit_not(void* b, uint a);
extern fn uint ccvm_build_clamp_i32(void* b, uint x, uint lo, uint hi);
extern fn uint ccvm_build_table1d(void* b, uint x, int* xs, int* ys, ushort count);

/* value types (match vm/bytecode.h CCVM_TYPE_*) */
const ushort TY_FX = 0;
const ushort TY_I32 = 1;
const ushort TY_U32 = 2;
const ushort TY_BOOL = 3;
const ushort TY_FX8 = 4;
const ushort TY_FX24 = 5;

/* opcode numbers (match vm/bytecode.h) */
const ushort OP_ADD = 4;
const ushort OP_SUB = 5;
const ushort OP_MUL = 6;
const ushort OP_DIV = 7;
const ushort OP_NEG = 8;
const ushort OP_ABS = 9;
const ushort OP_MIN = 10;
const ushort OP_MAX = 11;
const ushort OP_CLAMP = 12;
const ushort OP_CMP_EQ = 14;
const ushort OP_CMP_NE = 15;
const ushort OP_CMP_LT = 16;
const ushort OP_CMP_LE = 17;
const ushort OP_CMP_GT = 18;
const ushort OP_CMP_GE = 19;
const ushort OP_AND = 20;
const ushort OP_OR = 21;
const ushort OP_XOR = 22;
const ushort OP_NOT = 23;
const ushort OP_MUX = 24;
const ushort OP_MOD = 44;
const ushort OP_DIV_I32 = 45;
const ushort OP_MOD_I32 = 46;
const ushort OP_SHL = 47;
const ushort OP_SHR = 48;
const ushort OP_BIT_AND = 49;
const ushort OP_BIT_OR = 50;
const ushort OP_BIT_XOR = 51;
const ushort OP_BIT_NOT = 52;
const ushort OP_CLAMP_I32 = 53;
const ushort OP_ADD_I32 = 37;
const ushort OP_SUB_I32 = 38;
const ushort OP_MUL_I32 = 39;
const ushort OP_CMP_LT_I32 = 40;
const ushort OP_CMP_EQ_I32 = 41;
const ushort OP_I32_TO_FX = 42;
const ushort OP_FX_TO_I32 = 43;
const ushort OP_DIV_U32 = 62;
const ushort OP_MOD_U32 = 63;
const ushort OP_SHR_U32 = 64;
const ushort OP_CMP_LT_U32 = 65;
const ushort OP_CLAMP_U32 = 66;
const ushort OP_U32_TO_FX = 67;
const ushort OP_FX_TO_U32 = 68;
const ushort OP_FX_SHL = 69;
const ushort OP_FX_SHR = 70;
const ushort OP_FX_MUL_SHIFT = 71;
const ushort OP_FX_DIV_SHIFT = 72;

String compile_error_text = "";
bool compile_had_error = false;

fn ZString compile_error() {
    if (compile_error_text.len == 0) return "";
    return (ZString)compile_error_text.ptr;
}

fn void set_compile_error(ZString msg) {
    if (compile_error_text.len > 0) { mem::free(compile_error_text.ptr); }
    compile_error_text = msg.copy(mem);
}

fn void clear_compile_error() {
    if (compile_error_text.len > 0) { mem::free(compile_error_text.ptr); }
    compile_error_text = "";
}

fn void compile_debug_free(BuildDebug* d) {
    if (d.nodes != null) { mem::free(d.nodes); d.nodes = null; }
    if (d.inputs != null) { mem::free(d.inputs); d.inputs = null; }
    if (d.outputs != null) { mem::free(d.outputs); d.outputs = null; }
    d.node_count = 0;
    d.input_count = 0;
    d.output_count = 0;
}

struct BuildCtx {
    void* b;
    graph::Graph* g;
    graph::NodeId[] ids;
    uint[] refs;
    ushort[] types;
    bool[] done;
    usz n;
    uint zero_ref;
    bool zero_ready;
    uint cur_tag;
    String cur_label;
}

fn void ctx_internal_begin(BuildCtx* c) {
    ccvm_build_set_tag(c.b, 0);
    ccvm_build_set_name(c.b, "");
}

fn void ctx_internal_end(BuildCtx* c) {
    ccvm_build_set_tag(c.b, c.cur_tag);
    ccvm_build_set_name(c.b, (ZString)c.cur_label.ptr);
}

fn uint ctx_zero(BuildCtx* c) {
    if (!c.zero_ready) {
        ctx_internal_begin(c);
        c.zero_ref = ccvm_build_const_fx(c.b, 0);
        ctx_internal_end(c);
        c.zero_ready = true;
    }
    return c.zero_ref;
}

fn uint ctx_const_fx(BuildCtx *c, int value) {
    ctx_internal_begin(c);
    uint r = ccvm_build_const_fx(c.b, value);
    ctx_internal_end(c);
    return r;
}

fn graph::Link find_link_to(graph::Graph* g, graph::PortId in_port) {
    graph::Link none;
    none.id = 0;
    for (usz i = 0; i < (usz)g.links.len(); i++) {
        graph::Link l = g.links.get((sz)i);
        if (l.to_port == in_port) return l;
    }
    return none;
}

fn bool is_fx_type(ushort t) {
    return t == TY_FX || t == TY_FX8 || t == TY_FX24;
}

fn int frac_of_type(ushort t) {
    if (t == TY_FX8) return 8;
    if (t == TY_FX24) return 24;
    return 16;
}

fn ushort type_from_frac(int f) {
    if (f == 8) return TY_FX8;
    if (f == 24) return TY_FX24;
    return TY_FX;
}

fn ushort normalize_num_type(ushort t) {
    if (t == TY_FX || t == TY_FX8 || t == TY_FX24 || t == TY_I32 || t == TY_U32) return t;
    return TY_FX;
}

fn ushort authored_type(graph::Node* n) {
    if (n.kind == graph::NodeKind.NK_CONST_I32) return TY_I32;
    if (n.kind == graph::NodeKind.NK_CONST_U32) return TY_U32;
    return normalize_num_type(n.vtype);
}

fn ushort ctx_in_type(BuildCtx *c, graph::Node* node, usz idx) {
    if (idx >= (usz)node.inputs.len()) return TY_FX;
    graph::PortId in_port = node.inputs.get((sz)idx);
    graph::Link l = find_link_to(c.g, in_port);
    if (l.id == 0) return TY_FX;
    for (usz k = 0; k < c.n; k++) {
        if (c.ids[k] == l.from_node) return c.types[k];
    }
    return TY_FX;
}

fn uint ctx_op1_internal(BuildCtx *c, ushort op, uint ref, ushort flags) {
    ctx_internal_begin(c);
    uint r = ccvm_build_op1(c.b, op, ref);
    ccvm_build_set_flags(c.b, r, flags);
    ctx_internal_end(c);
    return r;
}

fn uint ctx_fx_align(BuildCtx *c, uint ref, int from_frac, int to_frac) {
    if (from_frac == to_frac) return ref;
    if (to_frac > from_frac) return ctx_op1_internal(c, OP_FX_SHL, ref, (ushort)(to_frac - from_frac));
    return ctx_op1_internal(c, OP_FX_SHR, ref, (ushort)(from_frac - to_frac));
}

fn uint ctx_cast(BuildCtx *c, uint ref, ushort from, ushort to) {
    if (from == to) return ref;
    if (from == TY_BOOL) from = TY_FX; /* bool is stored as FX 0/1 */
    if (is_fx_type(to)) {
        uint r = ref;
        if (from == TY_I32) { r = ctx_op1_internal(c, OP_I32_TO_FX, ref, 0); }
        else if (from == TY_U32) { r = ctx_op1_internal(c, OP_U32_TO_FX, ref, 0); }
        int ff = is_fx_type(from) ? frac_of_type(from) : 16;
        int tf = frac_of_type(to);
        return ctx_fx_align(c, r, ff, tf);
    }
    if (is_fx_type(from)) {
        int ff = frac_of_type(from);
        uint r = ctx_fx_align(c, ref, ff, 16);
        if (to == TY_I32) return ctx_op1_internal(c, OP_FX_TO_I32, r, 0);
        if (to == TY_U32) return ctx_op1_internal(c, OP_FX_TO_U32, r, 0);
        return r;
    }
    return ref; /* i32 <-> u32 reinterpret */
}

fn uint ctx_in_as(BuildCtx *c, graph::Node* node, usz idx, ushort to) {
    if (idx >= (usz)node.inputs.len()) return ctx_zero(c);
    graph::PortId in_port = node.inputs.get((sz)idx);
    graph::Link l = find_link_to(c.g, in_port);
    if (l.id == 0) return ctx_zero(c);
    for (usz k = 0; k < c.n; k++) {
        if (c.ids[k] == l.from_node) return ctx_cast(c, c.refs[k], c.types[k], to);
    }
    return ctx_zero(c);
}

fn uint ctx_in_f(BuildCtx *c, graph::Node* node, usz idx) {
    return ctx_in_as(c, node, idx, TY_FX);
}

fn uint ctx_in_raw(BuildCtx *c, graph::Node* node, usz idx) {
    if (idx >= (usz)node.inputs.len()) return ctx_zero(c);
    graph::PortId in_port = node.inputs.get((sz)idx);
    graph::Link l = find_link_to(c.g, in_port);
    if (l.id == 0) return ctx_zero(c);
    for (usz k = 0; k < c.n; k++) {
        if (c.ids[k] == l.from_node) return c.refs[k];
    }
    return ctx_zero(c);
}

fn ushort promote_numeric(ushort a, ushort b) {
    if (a == b && (a == TY_I32 || a == TY_U32)) return a;
    if (is_fx_type(a) || is_fx_type(b)) {
        int fa = is_fx_type(a) ? frac_of_type(a) : 16;
        int fb = is_fx_type(b) ? frac_of_type(b) : 16;
        return type_from_frac(fa > fb ? fa : fb);
    }
    return TY_FX;
}

fn bool deps_ready(BuildCtx *c, graph::Node* node) {
    for (usz j = 0; j < (usz)node.inputs.len(); j++) {
        graph::PortId in_port = node.inputs.get((sz)j);
        graph::Link l = find_link_to(c.g, in_port);
        if (l.id == 0) continue;
        bool found = false;
        for (usz k = 0; k < c.n; k++) {
            if (c.ids[k] == l.from_node) { found = true; break; }
        }
        if (!found) return false;
    }
    return true;
}

fn bool kind_has_init(graph::NodeKind k) {
    switch (k) {
        case graph::NodeKind.NK_HYST:
        case graph::NodeKind.NK_EDGE_RISE:
        case graph::NodeKind.NK_EDGE_FALL:
        case graph::NodeKind.NK_DELAY_ON:
        case graph::NodeKind.NK_DELAY_OFF:
        case graph::NodeKind.NK_SR_LATCH:
        case graph::NodeKind.NK_TOGGLE:
        case graph::NodeKind.NK_LPF:
        case graph::NodeKind.NK_SLEW:
        case graph::NodeKind.NK_MIN_HOLD:
        case graph::NodeKind.NK_MAX_HOLD:
        case graph::NodeKind.NK_COUNTER:
        case graph::NodeKind.NK_TIMER_US:
            return true;
        default:
            return false;
    }
}

fn ushort first_input_type(BuildCtx *c, graph::Node* node) {
    return ctx_in_type(c, node, 0);
}

fn ushort second_input_type(BuildCtx *c, graph::Node* node) {
    return ctx_in_type(c, node, 1);
}

fn ushort third_input_type(BuildCtx *c, graph::Node* node) {
    return ctx_in_type(c, node, 2);
}

/* Build polymorphic (typeless) operation nodes. Returns true if node.kind was handled. */
fn bool build_poly(BuildCtx *c, graph::Node* node, uint* out_ref, ushort* out_type) {
    void* b = c.b;
    graph::NodeKind k = node.kind;
    /* arithmetic */
    if (k == graph::NodeKind.NK_ADD || k == graph::NodeKind.NK_SUB || k == graph::NodeKind.NK_MUL ||
        k == graph::NodeKind.NK_DIV || k == graph::NodeKind.NK_MOD || k == graph::NodeKind.NK_MIN ||
        k == graph::NodeKind.NK_MAX) {
        ushort at = first_input_type(c, node);
        ushort bt = second_input_type(c, node);
        ushort rt = promote_numeric(at, bt);
        uint ar = ctx_in_as(c, node, 0, rt);
        uint br = ctx_in_as(c, node, 1, rt);
        uint r = 0;
        if (k == graph::NodeKind.NK_ADD) {
            r = ccvm_build_op2(b, is_fx_type(rt) ? OP_ADD : OP_ADD_I32, ar, br);
        } else if (k == graph::NodeKind.NK_SUB) {
            r = ccvm_build_op2(b, is_fx_type(rt) ? OP_SUB : OP_SUB_I32, ar, br);
        } else if (k == graph::NodeKind.NK_MUL) {
            if (is_fx_type(rt)) {
                r = ccvm_build_op2(b, OP_FX_MUL_SHIFT, ar, br);
                ccvm_build_set_flags(b, r, (ushort)frac_of_type(rt));
            } else {
                r = ccvm_build_op2(b, OP_MUL_I32, ar, br);
            }
        } else if (k == graph::NodeKind.NK_DIV) {
            if (rt == TY_I32) { r = ccvm_build_div_i32(b, ar, br); }
            else if (rt == TY_U32) { r = ccvm_build_op2(b, OP_DIV_U32, ar, br); }
            else {
                r = ccvm_build_op2(b, OP_FX_DIV_SHIFT, ar, br);
                ccvm_build_set_flags(b, r, (ushort)frac_of_type(rt));
            }
        } else if (k == graph::NodeKind.NK_MOD) {
            if (rt == TY_I32) { r = ccvm_build_mod_i32(b, ar, br); }
            else if (rt == TY_U32) { r = ccvm_build_op2(b, OP_MOD_U32, ar, br); }
            else { r = ccvm_build_mod(b, ar, br); }
        } else if (is_fx_type(rt)) {
            r = ccvm_build_op2(b, k == graph::NodeKind.NK_MIN ? OP_MIN : OP_MAX, ar, br);
        } else {
            /* int min/max via compare + mux (VM MIN/MAX are FX-only) */
            ctx_internal_begin(c);
            uint lt = ccvm_build_op2(b, rt == TY_I32 ? OP_CMP_LT_I32 : OP_CMP_LT_U32, ar, br);
            ctx_internal_end(c);
            if (k == graph::NodeKind.NK_MIN) { r = ccvm_build_op3(b, OP_MUX, lt, br, ar); }
            else { r = ccvm_build_op3(b, OP_MUX, lt, ar, br); }
        }
        *out_ref = r;
        *out_type = rt;
        return true;
    }
    if (k == graph::NodeKind.NK_NEG) {
        ushort at = first_input_type(c, node);
        if (at == TY_I32 || at == TY_U32) {
            uint ar = ctx_in_as(c, node, 0, at);
            uint z = ctx_zero(c);
            *out_ref = ccvm_build_op2(b, OP_SUB_I32, z, ar);
            *out_type = at;
        } else {
            ushort rt = is_fx_type(at) ? at : TY_FX;
            uint ar = ctx_in_as(c, node, 0, rt);
            *out_ref = ccvm_build_op1(b, OP_NEG, ar);
            *out_type = rt;
        }
        return true;
    }
    if (k == graph::NodeKind.NK_ABS) {
        ushort at = first_input_type(c, node);
        if (at == TY_U32) {
            uint ar = ctx_in_as(c, node, 0, TY_U32);
            uint z = ctx_zero(c);
            *out_ref = ccvm_build_bit_or(b, ar, z);
            *out_type = TY_U32;
        } else if (at == TY_I32) {
            uint ar = ctx_in_as(c, node, 0, TY_I32);
            uint z = ctx_zero(c);
            ctx_internal_begin(c);
            uint lt = ccvm_build_op2(b, OP_CMP_LT_I32, ar, z);
            uint nz = ccvm_build_op2(b, OP_SUB_I32, z, ar);
            ctx_internal_end(c);
            *out_ref = ccvm_build_op3(b, OP_MUX, lt, ar, nz);
            *out_type = TY_I32;
        } else {
            ushort rt = is_fx_type(at) ? at : TY_FX;
            uint ar = ctx_in_as(c, node, 0, rt);
            *out_ref = ccvm_build_op1(b, OP_ABS, ar);
            *out_type = rt;
        }
        return true;
    }
    if (k == graph::NodeKind.NK_CLAMP) {
        ushort at = first_input_type(c, node);
        ushort bt = second_input_type(c, node);
        ushort ct = third_input_type(c, node);
        ushort rt = TY_FX;
        if (at == TY_I32 && bt == TY_I32 && ct == TY_I32) { rt = TY_I32; }
        else if (at == TY_U32 && bt == TY_U32 && ct == TY_U32) { rt = TY_U32; }
        else { ushort p1 = promote_numeric(at, bt); rt = promote_numeric(p1, ct); if (!is_fx_type(rt)) rt = TY_FX; }
        uint ar = ctx_in_as(c, node, 0, rt);
        uint br = ctx_in_as(c, node, 1, rt);
        uint cr = ctx_in_as(c, node, 2, rt);
        if (rt == TY_I32) { *out_ref = ccvm_build_clamp_i32(b, ar, br, cr); }
        else if (rt == TY_U32) { *out_ref = ccvm_build_op3(b, OP_CLAMP_U32, ar, br, cr); }
        else { *out_ref = ccvm_build_op3(b, OP_CLAMP, ar, br, cr); }
        *out_type = rt;
        return true;
    }
    if (k == graph::NodeKind.NK_SCALE) {
        ushort at = first_input_type(c, node);
        ushort rt = is_fx_type(at) ? at : TY_FX;
        uint ar = ctx_in_as(c, node, 0, rt);
        uint kref = ctx_const_fx(c, node.param0); // dimensionless FX16 factor
        *out_ref = ccvm_build_op2(b, OP_FX_MUL_SHIFT, ar, kref);
        ccvm_build_set_flags(b, *out_ref, 16);
        *out_type = rt;
        return true;
    }
    if (k == graph::NodeKind.NK_IN_RANGE) {
        ushort p1 = promote_numeric(first_input_type(c, node), second_input_type(c, node));
        ushort rt = promote_numeric(p1, third_input_type(c, node));
        if (!is_fx_type(rt)) rt = TY_FX;
        uint x = ctx_in_as(c, node, 0, rt);
        uint lo = ctx_in_as(c, node, 1, rt);
        uint hi = ctx_in_as(c, node, 2, rt);
        *out_ref = ccvm_build_in_range(b, x, lo, hi);
        *out_type = TY_BOOL;
        return true;
    }
    if (k == graph::NodeKind.NK_MUX) {
        ushort t1 = second_input_type(c, node);
        ushort t2 = third_input_type(c, node);
        ushort rt = (t1 == t2 && (t1 == TY_I32 || t1 == TY_U32)) ? t1 : promote_numeric(t1, t2);
        if (!is_fx_type(rt) && rt != TY_I32 && rt != TY_U32) rt = TY_FX;
        uint cond = ctx_in_raw(c, node, 0);
        uint ar = ctx_in_as(c, node, 1, rt);
        uint br = ctx_in_as(c, node, 2, rt);
        /* VM MUX(cond,b,c) returns c when cond!=0, so pass (cond, b, a) for a:b */
        *out_ref = ccvm_build_op3(b, OP_MUX, cond, br, ar);
        *out_type = rt;
        return true;
    }
    if (k == graph::NodeKind.NK_CMP_EQ || k == graph::NodeKind.NK_CMP_NE ||
        k == graph::NodeKind.NK_CMP_LT || k == graph::NodeKind.NK_CMP_LE ||
        k == graph::NodeKind.NK_CMP_GT || k == graph::NodeKind.NK_CMP_GE) {
        ushort at = first_input_type(c, node);
        ushort bt = second_input_type(c, node);
        bool int_path = (at == bt) && (at == TY_I32 || at == TY_U32);
        if (!int_path) {
            ushort rt = promote_numeric(at, bt);
            if (!is_fx_type(rt)) rt = TY_FX;
            uint ar = ctx_in_as(c, node, 0, rt);
            uint br = ctx_in_as(c, node, 1, rt);
            ushort op = OP_CMP_EQ;
            if (k == graph::NodeKind.NK_CMP_NE) { op = OP_CMP_NE; }
            else if (k == graph::NodeKind.NK_CMP_LT) { op = OP_CMP_LT; }
            else if (k == graph::NodeKind.NK_CMP_LE) { op = OP_CMP_LE; }
            else if (k == graph::NodeKind.NK_CMP_GT) { op = OP_CMP_GT; }
            else if (k == graph::NodeKind.NK_CMP_GE) { op = OP_CMP_GE; }
            *out_ref = ccvm_build_op2(b, op, ar, br);
        } else {
            uint ar = ctx_in_as(c, node, 0, at);
            uint br = ctx_in_as(c, node, 1, at);
            ushort lt_op = (at == TY_I32) ? OP_CMP_LT_I32 : OP_CMP_LT_U32;
            if (k == graph::NodeKind.NK_CMP_EQ) {
                *out_ref = ccvm_build_op2(b, OP_CMP_EQ_I32, ar, br);
            } else if (k == graph::NodeKind.NK_CMP_LT) {
                *out_ref = ccvm_build_op2(b, lt_op, ar, br);
            } else if (k == graph::NodeKind.NK_CMP_GT) {
                *out_ref = ccvm_build_op2(b, lt_op, br, ar);
            } else if (k == graph::NodeKind.NK_CMP_LE) {
                ctx_internal_begin(c);
                uint lt = ccvm_build_op2(b, lt_op, br, ar);
                ctx_internal_end(c);
                *out_ref = ccvm_build_op1(b, OP_NOT, lt);
            } else if (k == graph::NodeKind.NK_CMP_GE) {
                ctx_internal_begin(c);
                uint lt = ccvm_build_op2(b, lt_op, ar, br);
                ctx_internal_end(c);
                *out_ref = ccvm_build_op1(b, OP_NOT, lt);
            } else { /* NE */
                ctx_internal_begin(c);
                uint eq = ccvm_build_op2(b, OP_CMP_EQ_I32, ar, br);
                ctx_internal_end(c);
                *out_ref = ccvm_build_op1(b, OP_NOT, eq);
            }
        }
        *out_type = TY_BOOL;
        return true;
    }
    if (k == graph::NodeKind.NK_AND || k == graph::NodeKind.NK_OR || k == graph::NodeKind.NK_XOR || k == graph::NodeKind.NK_NOT) {
        if (k == graph::NodeKind.NK_NOT) {
            uint ar = ctx_in_raw(c, node, 0);
            *out_ref = ccvm_build_op1(b, OP_NOT, ar);
        } else {
            uint ar = ctx_in_raw(c, node, 0);
            uint br = ctx_in_raw(c, node, 1);
            ushort op = (k == graph::NodeKind.NK_AND) ? OP_AND : ((k == graph::NodeKind.NK_OR) ? OP_OR : OP_XOR);
            *out_ref = ccvm_build_op2(b, op, ar, br);
        }
        *out_type = TY_BOOL;
        return true;
    }
    if (k == graph::NodeKind.NK_SHL || k == graph::NodeKind.NK_SHR ||
        k == graph::NodeKind.NK_BIT_AND || k == graph::NodeKind.NK_BIT_OR ||
        k == graph::NodeKind.NK_BIT_XOR || k == graph::NodeKind.NK_BIT_NOT) {
        if (k == graph::NodeKind.NK_BIT_NOT) {
            ushort at = first_input_type(c, node);
            ushort rt = at == TY_U32 ? TY_U32 : TY_I32;
            uint ar = ctx_in_as(c, node, 0, rt);
            *out_ref = ccvm_build_bit_not(b, ar);
            *out_type = rt;
        } else {
            ushort at = first_input_type(c, node);
            ushort bt = second_input_type(c, node);
            ushort rt = (at == TY_U32 && bt == TY_U32) ? TY_U32 : TY_I32;
            uint ar = ctx_in_as(c, node, 0, rt);
            uint br = ctx_in_as(c, node, 1, rt);
            if (k == graph::NodeKind.NK_SHL) {
                *out_ref = ccvm_build_shl(b, ar, br);
            } else if (k == graph::NodeKind.NK_SHR) {
                if (rt == TY_U32) { *out_ref = ccvm_build_op2(b, OP_SHR_U32, ar, br); }
                else { *out_ref = ccvm_build_shr(b, ar, br); }
            } else if (k == graph::NodeKind.NK_BIT_AND) {
                *out_ref = ccvm_build_bit_and(b, ar, br);
            } else if (k == graph::NodeKind.NK_BIT_OR) {
                *out_ref = ccvm_build_bit_or(b, ar, br);
            } else {
                *out_ref = ccvm_build_bit_xor(b, ar, br);
            }
            *out_type = rt;
        }
        return true;
    }
    if (k == graph::NodeKind.NK_TABLE1D) {
        uint x = ctx_in_as(c, node, 0, TY_FX);
        int tc = node.table_count;
        if (tc > 8) tc = 8;
        uint r = 0;
        if (tc >= 2) { r = ccvm_build_table1d(b, x, &node.table_x[0], &node.table_y[0], (ushort)tc); }
        else { r = ctx_const_fx(c, 0); }
        *out_ref = r;
        *out_type = TY_FX;
        return true;
    }
    return false;
}

/* Static type for legacy typed nodes and stateful nodes. */
fn ushort static_node_type(graph::NodeKind k) {
    switch (k) {
        case graph::NodeKind.NK_CONST_I32:
        case graph::NodeKind.NK_ADD_I32:
        case graph::NodeKind.NK_SUB_I32:
        case graph::NodeKind.NK_MUL_I32:
        case graph::NodeKind.NK_DIV_I32:
        case graph::NodeKind.NK_MOD_I32:
        case graph::NodeKind.NK_CLAMP_I32:
        case graph::NodeKind.NK_FX_TO_I32:
        case graph::NodeKind.NK_CMP_LT_I32:
        case graph::NodeKind.NK_CMP_EQ_I32:
        case graph::NodeKind.NK_COUNTER:
            return TY_I32;
        case graph::NodeKind.NK_CONST_U32:
        case graph::NodeKind.NK_ADD_U32:
        case graph::NodeKind.NK_SUB_U32:
        case graph::NodeKind.NK_MUL_U32:
        case graph::NodeKind.NK_DIV_U32:
        case graph::NodeKind.NK_MOD_U32:
        case graph::NodeKind.NK_SHL_U32:
        case graph::NodeKind.NK_SHR_U32:
        case graph::NodeKind.NK_BIT_AND_U32:
        case graph::NodeKind.NK_BIT_OR_U32:
        case graph::NodeKind.NK_BIT_XOR_U32:
        case graph::NodeKind.NK_BIT_NOT_U32:
        case graph::NodeKind.NK_CLAMP_U32:
        case graph::NodeKind.NK_FX_TO_U32:
        case graph::NodeKind.NK_CMP_LT_U32:
        case graph::NodeKind.NK_CMP_EQ_U32:
            return TY_U32;
        case graph::NodeKind.NK_HYST:
        case graph::NodeKind.NK_EDGE_RISE:
        case graph::NodeKind.NK_EDGE_FALL:
        case graph::NodeKind.NK_DELAY_ON:
        case graph::NodeKind.NK_DELAY_OFF:
        case graph::NodeKind.NK_SR_LATCH:
        case graph::NodeKind.NK_TOGGLE:
        case graph::NodeKind.NK_CHANGED:
        case graph::NodeKind.NK_FLASH:
        case graph::NodeKind.NK_PULSE:
            return TY_BOOL;
        default:
            return TY_FX;
    }
}

fn void* build_graph(graph::Graph* g) {
    void* b = ccvm_build_new();
    if (b == null) return null;
    /* O0: every non-input graph node gets its own VM instruction for stepping. */
    ccvm_build_set_opt(b, 0);

    usz count = (usz)g.nodes.len();
    BuildCtx c;
    c.b = b;
    c.g = g;
    c.ids = mem::new_array(graph::NodeId, (sz)count + 1);
    c.refs = mem::new_array(uint, (sz)count + 1);
    c.types = mem::new_array(ushort, (sz)count + 1);
    c.done = mem::new_array(bool, (sz)count);
    c.n = 0;
    c.zero_ready = false;
    c.zero_ref = 0;
    c.cur_tag = 0;
    c.cur_label = "";
    for (usz i = 0; i < count; i++) c.done[i] = false;

    /* inputs first */
    for (usz i = 0; i < count; i++) {
        graph::Node* nodep = g.node_at(i);
        if (nodep.kind != graph::NodeKind.NK_INPUT) continue;
        ushort t = authored_type(nodep);
        ccvm_build_set_tag(b, nodep.id);
        ccvm_build_set_name(b, (ZString)nodep.label.ptr);
        uint r = ccvm_build_input(b, (uint)nodep.id, t);
        c.ids[c.n] = nodep.id;
        c.refs[c.n] = r;
        c.types[c.n] = t;
        c.n++;
        c.done[i] = true;
    }

    bool progress = true;
    while (progress) {
        progress = false;
        for (usz i = 0; i < count; i++) {
            if (c.done[i]) continue;
            graph::Node* nodep = g.node_at(i);
            graph::Node node = *nodep;
            if (node.kind == graph::NodeKind.NK_OUTPUT) continue;
            if (!deps_ready(&c, &node)) continue;
            c.cur_tag = node.id;
            c.cur_label = node.label;
            ccvm_build_set_tag(b, node.id);
            ccvm_build_set_name(b, (ZString)node.label.ptr);
            uint r = 0;
            ushort rt = TY_FX;

            if (node.kind == graph::NodeKind.NK_CONST) {
                ushort t = authored_type(&node);
                if (t == TY_I32) { r = ccvm_build_const_i32(b, (int)node.param0); }
                else if (t == TY_U32) { r = ccvm_build_const_i32(b, (int)(uint)node.param0); }
                else { r = ccvm_build_const_fx(b, node.param0); }
                rt = t;
            } else if (build_poly(&c, &node, &r, &rt)) {
                /* handled by type-inferring lowering */
            } else if (node.kind == graph::NodeKind.NK_CONST_I32) {
                r = ccvm_build_const_i32(b, (int)node.param0); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_CONST_U32) {
                r = ccvm_build_const_i32(b, (int)(uint)node.param0); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_ADD_I32) {
                r = ccvm_build_op2(b, OP_ADD_I32, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_SUB_I32) {
                r = ccvm_build_op2(b, OP_SUB_I32, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_MUL_I32) {
                r = ccvm_build_op2(b, OP_MUL_I32, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_DIV_I32) {
                r = ccvm_build_div_i32(b, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_MOD_I32) {
                r = ccvm_build_mod_i32(b, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_CLAMP_I32) {
                r = ccvm_build_clamp_i32(b, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32), ctx_in_as(&c, &node, 2, TY_I32)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_I32_TO_FX) {
                r = ccvm_build_op1(b, OP_I32_TO_FX, ctx_in_as(&c, &node, 0, TY_I32)); rt = TY_FX;
            } else if (node.kind == graph::NodeKind.NK_FX_TO_I32) {
                r = ccvm_build_op1(b, OP_FX_TO_I32, ctx_in_as(&c, &node, 0, TY_FX)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_CMP_LT_I32) {
                r = ccvm_build_op2(b, OP_CMP_LT_I32, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_CMP_EQ_I32) {
                r = ccvm_build_op2(b, OP_CMP_EQ_I32, ctx_in_as(&c, &node, 0, TY_I32), ctx_in_as(&c, &node, 1, TY_I32)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_ADD_U32) {
                r = ccvm_build_op2(b, OP_ADD_I32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_SUB_U32) {
                r = ccvm_build_op2(b, OP_SUB_I32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_MUL_U32) {
                r = ccvm_build_op2(b, OP_MUL_I32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_DIV_U32) {
                r = ccvm_build_op2(b, OP_DIV_U32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_MOD_U32) {
                r = ccvm_build_op2(b, OP_MOD_U32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_SHL_U32) {
                r = ccvm_build_shl(b, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_SHR_U32) {
                r = ccvm_build_op2(b, OP_SHR_U32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_BIT_AND_U32) {
                r = ccvm_build_bit_and(b, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_BIT_OR_U32) {
                r = ccvm_build_bit_or(b, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_BIT_XOR_U32) {
                r = ccvm_build_bit_xor(b, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_BIT_NOT_U32) {
                r = ccvm_build_bit_not(b, ctx_in_as(&c, &node, 0, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_CLAMP_U32) {
                r = ccvm_build_op3(b, OP_CLAMP_U32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32), ctx_in_as(&c, &node, 2, TY_U32)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_U32_TO_FX) {
                r = ccvm_build_op1(b, OP_U32_TO_FX, ctx_in_as(&c, &node, 0, TY_U32)); rt = TY_FX;
            } else if (node.kind == graph::NodeKind.NK_FX_TO_U32) {
                r = ccvm_build_op1(b, OP_FX_TO_U32, ctx_in_as(&c, &node, 0, TY_FX)); rt = TY_U32;
            } else if (node.kind == graph::NodeKind.NK_CMP_LT_U32) {
                r = ccvm_build_op2(b, OP_CMP_LT_U32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_CMP_EQ_U32) {
                r = ccvm_build_op2(b, OP_CMP_EQ_I32, ctx_in_as(&c, &node, 0, TY_U32), ctx_in_as(&c, &node, 1, TY_U32)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_HYST) {
                r = ccvm_build_hysteresis(b, ctx_in_f(&c, &node, 0), node.param0, node.param1, node.flags != 0); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_DELAY_ON) {
                r = ccvm_build_delay_on(b, ctx_in_f(&c, &node, 0), (uint)node.param0); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_DELAY_OFF) {
                r = ccvm_build_delay_off(b, ctx_in_f(&c, &node, 0), (uint)node.param0); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_LPF) {
                r = ccvm_build_lpf_1p(b, ctx_in_f(&c, &node, 0), (uint)node.param0); rt = TY_FX;
            } else if (node.kind == graph::NodeKind.NK_SR_LATCH) {
                r = ccvm_build_sr_latch(b, ctx_in_f(&c, &node, 0), ctx_in_f(&c, &node, 1)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_TOGGLE) {
                r = ccvm_build_toggle(b, ctx_in_f(&c, &node, 0), ctx_in_f(&c, &node, 1), ctx_in_f(&c, &node, 2)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_EDGE_RISE) {
                r = ccvm_build_edge_rise(b, ctx_in_f(&c, &node, 0)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_EDGE_FALL) {
                r = ccvm_build_edge_fall(b, ctx_in_f(&c, &node, 0)); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_CHANGED) {
                r = ccvm_build_changed(b, ctx_in_f(&c, &node, 0), node.param0, (uint)node.param1); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_FLASH) {
                r = ccvm_build_flash(b, ctx_in_f(&c, &node, 0), (uint)node.param0, (uint)node.param1); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_PULSE) {
                r = ccvm_build_pulse(b, ctx_in_f(&c, &node, 0), node.param2 > 0 ? (uint)node.param2 : 1u, (uint)node.param0, (uint)node.param1, (node.flags & 1) != 0, (node.flags & 2) != 0); rt = TY_BOOL;
            } else if (node.kind == graph::NodeKind.NK_SLEW) {
                r = ccvm_build_slew(b, ctx_in_f(&c, &node, 0), node.param0, node.param1); rt = TY_FX;
            } else if (node.kind == graph::NodeKind.NK_MIN_HOLD) {
                r = ccvm_build_min_hold(b, ctx_in_f(&c, &node, 0), ctx_in_f(&c, &node, 1)); rt = TY_FX;
            } else if (node.kind == graph::NodeKind.NK_MAX_HOLD) {
                r = ccvm_build_max_hold(b, ctx_in_f(&c, &node, 0), ctx_in_f(&c, &node, 1)); rt = TY_FX;
            } else if (node.kind == graph::NodeKind.NK_COUNTER) {
                r = ccvm_build_counter(b, ctx_in_f(&c, &node, 0), ctx_in_f(&c, &node, 1), ctx_in_f(&c, &node, 2)); rt = TY_I32;
            } else if (node.kind == graph::NodeKind.NK_TIMER_US) {
                r = ccvm_build_timer_us(b, ctx_in_f(&c, &node, 0), ctx_in_f(&c, &node, 1)); rt = TY_U32;
            } else {
                r = ccvm_build_const_fx(b, 0);
                rt = TY_FX;
            }

            if (kind_has_init(node.kind) && node.inputs.len() > 0) {
                usz init_idx = (usz)node.inputs.len() - 1;
                graph::PortId init_port = node.inputs.get((sz)init_idx);
                graph::Link il = find_link_to(g, init_port);
                if (il.id != 0) {
                    ushort it = (node.kind == graph::NodeKind.NK_COUNTER) ? TY_I32 : TY_FX;
                    uint init_ref = ctx_in_as(&c, &node, init_idx, it);
                    ccvm_build_attach_init(b, r, init_ref);
                }
            }

            ccvm_build_set_out_type(b, r, rt);

            c.ids[c.n] = node.id;
            c.refs[c.n] = r;
            c.types[c.n] = rt;
            c.n++;
            c.done[i] = true;
            progress = true;
        }
    }

    /* detect unresolved nodes (cycles or missing deps) */
    for (usz i = 0; i < count; i++) {
        if (c.done[i]) continue;
        graph::Node node = g.nodes.get((sz)i);
        if (node.kind == graph::NodeKind.NK_OUTPUT) continue;
        set_compile_error("cycle or unresolved dependency");
        compile_had_error = true;
        break;
    }

    /* outputs */
    for (usz i = 0; i < count; i++) {
        graph::Node node = g.nodes.get((sz)i);
        if (node.kind != graph::NodeKind.NK_OUTPUT) continue;
        ccvm_build_set_tag(b, node.id);
        ccvm_build_set_name(b, (ZString)node.label.ptr);
        uint src = 0;
        ushort src_type = TY_FX;
        if (node.inputs.len() > 0) {
            graph::PortId pid = node.inputs.get(0);
            graph::Link l = find_link_to(g, pid);
            if (l.id != 0) {
                for (usz k = 0; k < c.n; k++) {
                    if (c.ids[k] == l.from_node) { src = c.refs[k]; src_type = c.types[k]; break; }
                }
            } else {
                src = ctx_zero(&c);
            }
        } else {
            src = ctx_zero(&c);
        }
        ccvm_build_output(b, (uint)node.id, src_type, src);
    }

    mem::free(c.ids);
    mem::free(c.refs);
    mem::free(c.types);
    mem::free(c.done);
    return b;
}

fn bool write_blob_file(String path, void* blob, usz size) {
    File? f_opt = file::open(path, "wb");
    if (catch err = f_opt) return false;
    File f = f_opt;
    bool ok = true;
    char[] bytes = ((char*)blob)[0:(sz)size];
    if (catch err = f.write(bytes)) ok = false;
    if (catch err = f.close()) ok = false;
    return ok;
}

fn bool compile_graph_blob_debug(graph::Graph* g, void** out_blob, usz* out_size, BuildDebug* out_dbg) {
    out_dbg.nodes = null; out_dbg.node_count = 0;
    out_dbg.inputs = null; out_dbg.input_count = 0;
    out_dbg.outputs = null; out_dbg.output_count = 0;
    clear_compile_error();
    compile_had_error = false;
    void* b = build_graph(g);
    if (b == null) { set_compile_error("builder init failed"); return false; }
    if (compile_had_error) { ccvm_build_free(b); return false; }
    bool ok = ccvm_build_emit(b, out_blob, out_size);
    if (!ok) {
        ZString err = ccvm_build_error(b);
        if (err != null && *(char*)err != 0) set_compile_error(err);
    } else if (*out_blob != null && *out_size > 0) {
        BuildDebug dbg;
        if (ccvm_build_get_debug(b, &dbg)) {
            out_dbg.nodes = dbg.nodes;
            out_dbg.node_count = dbg.node_count;
            out_dbg.inputs = dbg.inputs;
            out_dbg.input_count = dbg.input_count;
            out_dbg.outputs = dbg.outputs;
            out_dbg.output_count = dbg.output_count;
        }
    }
    ccvm_build_free(b);
    return ok;
}

fn bool compile_graph_blob(graph::Graph* g, void** out_blob, usz* out_size) {
    BuildDebug dbg;
    bool ok = compile_graph_blob_debug(g, out_blob, out_size, &dbg);
    if (ok) compile_debug_free(&dbg);
    return ok;
}

fn bool compile_graph(graph::Graph* g, String out_path) {
    void* blob = null;
    usz size = 0;
    BuildDebug dbg;
    if (!compile_graph_blob_debug(g, &blob, &size, &dbg)) return false;
    compile_debug_free(&dbg);
    bool ok = write_blob_file(out_path, blob, size);
    mem::free(blob);
    if (!ok) set_compile_error("failed to write output file");
    return ok;
}
