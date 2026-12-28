module ccvm_editor::editor;
import std::io::path;
import std::collections::list;
import raylib6::rl;
import raygui::rg;
import ccvm_editor::graph;
import std::io::file;

extern fn bool ccvm_program_load(void* blob, uint size, void* out);
extern fn uint ccvm_program_slot_count(void* p);
extern fn uint ccvm_program_state_words(void* p);
extern fn uint ccvm_program_input_count(void* p);
extern fn uint ccvm_program_output_count(void* p);
extern fn int ccvm_find_input(void* p, uint id);
extern fn void ccvm_init(void* vm, void* program, void* slots, uint* state);
extern fn void ccvm_set_input_u(void* vm, uint input_index, uint v) @cname("ccvm_set_input");
extern fn uint ccvm_get_output_u(void* vm, uint output_index) @cname("ccvm_get_output");
extern fn bool ccvm_eval_begin(void* vm, uint dt_us);
extern fn int ccvm_eval_step(void* vm);
extern fn void ccvm_eval_abort(void* vm);
extern fn uint ccvm_get_slot_u(void* vm, uint slot) @cname("ccvm_get_slot_bits");
extern fn uint ccvm_get_state_u(void* vm, uint index) @cname("ccvm_get_state_bits");
import ccvm_editor::bridge;
import ccvm_editor::iojson;
import ccvm_editor::validate;




const int CCVM_STEP_RUNNING = 0;
const int CCVM_STEP_DONE = 1;
const int CCVM_STEP_ERROR = -1;
const int MENU_COLS = 3;
const int FX_ONE = 65536;
const int FX_STEP_SMALL = 6553;
const ushort VT_FX = 0;
const ushort VT_I32 = 1;
const ushort VT_U32 = 2;
const ushort VT_BOOL = 3;
const ushort VT_FX8 = 4;
const ushort VT_FX24 = 5;
const int EDITOR_TOP_H = 60;
const int EDITOR_STATUS_DEFAULT_H = 250;
const int EDITOR_PANEL_W = 520;
const float EDITOR_PORT_Y0 = 56.0f;
const float EDITOR_TITLE_H = 32.0f;
const float EDITOR_PORT_STEP = 40.0f;
const float EDITOR_PORT_HIT = 14.0f;

fn ZString fx_to_zstr_bits(int v, int frac_bits) {
    long one = (long)1 << frac_bits;
    long a = v < 0 ? -(long)v : (long)v;
    long whole = a / one;
    long frac = ((a % one) * 10000 + one / 2) / one;
    if (frac >= 10000) { frac -= 10000; whole++; }
    if (frac == 0) {
        if (v < 0) return string::tformat_zstr("-%d", (int)whole);
        return string::tformat_zstr("%d", (int)whole);
    }
    if (frac % 1000 == 0) {
        if (v < 0) return string::tformat_zstr("-%d.%d", (int)whole, (int)(frac / 1000));
        return string::tformat_zstr("%d.%d", (int)whole, (int)(frac / 1000));
    }
    if (frac % 100 == 0) {
        if (v < 0) return string::tformat_zstr("-%d.%02d", (int)whole, (int)(frac / 100));
        return string::tformat_zstr("%d.%02d", (int)whole, (int)(frac / 100));
    }
    if (frac % 10 == 0) {
        if (v < 0) return string::tformat_zstr("-%d.%03d", (int)whole, (int)(frac / 10));
        return string::tformat_zstr("%d.%03d", (int)whole, (int)(frac / 10));
    }
    if (v < 0) return string::tformat_zstr("-%d.%04d", (int)whole, (int)frac);
    return string::tformat_zstr("%d.%04d", (int)whole, (int)frac);
}

fn ZString fx_to_zstr(int v) {
    return fx_to_zstr_bits(v, 16);
}

fn int frac_bits_for_vtype(ushort t) {
    if (t == VT_FX8) return 8;
    if (t == VT_FX24) return 24;
    if (t == VT_FX) return 16;
    return 0;
}

/* Parse a decimal string into a fixed-point value with frac_bits fractional
 * bits, rounding to nearest (half away from zero). Returns int64. */
fn long parse_scaled_decimal(String s, int frac_bits) {
    String t = s.trim();
    if (t.len == 0) return 0;
    usz i = 0;
    bool neg = false;
    if (t[0] == '-') { neg = true; i = 1; }
    else if (t[0] == '+') { i = 1; }
    long ip = 0;
    while (i < t.len && t[i] >= '0' && t[i] <= '9') {
        ip = ip * 10 + (long)(t[i] - '0');
        if (ip > 1000000000) { return neg ? -((long)1 << 60) : ((long)1 << 60); }
        i++;
    }
    long frac = 0;
    long denom = 1;
    if (i < t.len && t[i] == '.') {
        i++;
        int fdigits = 0;
        while (i < t.len && t[i] >= '0' && t[i] <= '9' && fdigits < 9) {
            frac = frac * 10 + (long)(t[i] - '0');
            denom *= 10;
            fdigits++;
            i++;
        }
    }
    long one = (long)1 << frac_bits;
    long frac_fx = (frac * one + denom / 2) / denom;
    long val = ip * one + frac_fx;
    if (neg) val = -val;
    return val;
}

fn int clamp_fx_bits(long v) {
    if (v > 2147483647L) return 2147483647;
    if (v < -2147483648L) return -2147483647 - 1;
    return (int)v;
}

fn int fx_from_decimal_bits(String s, int frac_bits) {
    return clamp_fx_bits(parse_scaled_decimal(s, frac_bits));
}

fn int fx_from_decimal(String s) {
    return fx_from_decimal_bits(s, 16);
}

fn int parse_param_text(String s, ushort type) {
    if (type == VT_I32) {
        long v = parse_scaled_decimal(s, 0);
        if (v > 2147483647L) v = 2147483647L;
        if (v < -2147483648L) v = -2147483648L;
        return (int)v;
    }
    if (type == VT_U32) {
        long v = parse_scaled_decimal(s, 0);
        if (v < 0) return 0;
        if (v > (long)0xFFFFFFFF) return (int)0xFFFFFFFF;
        return (int)(uint)v;
    }
    int fb = frac_bits_for_vtype(type);
    if (fb == 0) fb = 16;
    return fx_from_decimal_bits(s, fb);
}

fn void set_param_bits(graph::Node* n, int idx, int bits) {
    if (idx == 0) { n.param0 = bits; }
    else if (idx == 1) { n.param1 = bits; }
    else { n.param2 = bits; }
}

fn String Editor.param_buf_string(&self) {
    ZString z = (ZString)&self.param_edit_buf[0];
    return z.str_view();
}

fn void Editor.set_param_buf(&self, String text) {
    for (usz i = 0; i < 32; i++) self.param_edit_buf[i] = 0;
    usz n = text.len;
    if (n > 31) n = 31;
    for (usz i = 0; i < n; i++) self.param_edit_buf[i] = text[i];
}

fn void Editor.start_param_edit(&self, graph::Node* n, int pidx) {
    self.param_edit_node = n.id;
    self.param_edit_idx = pidx;
    self.set_param_buf(param_value_text(n, pidx).str_view());
}

fn void Editor.commit_param_edit(&self) {
    if (self.param_edit_node == 0) return;
    int idx = self.g.find_node_idx(self.param_edit_node);
    if (idx < 0) { self.param_edit_node = 0; return; }
    Node* n = self.g.node_at((usz)idx);
    String text = self.param_buf_string();
    ushort t = param_type(n, self.param_edit_idx);
    int bits = parse_param_text(text, t);
    if (n.kind == graph::NodeKind.NK_PULSE && self.param_edit_idx == 2 && bits < 1) { bits = 1; }
    self.edit_begin();
    set_param_bits(n, self.param_edit_idx, bits);
    self.graph_changed();
    self.param_edit_node = 0;
}

fn ZString Editor.elapsed_value(&self) {
    ulong t = self.elapsed_us;
    ulong us = t % 1000;
    ulong ms = (t / 1000) % 1000;
    ulong sec = (t / 1000000) % 60;
    ulong min = (t / 60000000) % 60;
    ulong hr = t / 3600000000;
    return string::tformat_zstr("%d:%02d:%02d:%03d:%03d", hr, (int)min, (int)sec, (int)ms, (int)us);
}

fn void Editor.draw_elapsed_overlay(&self, int sw, int sh) {
    ZString txt = string::tformat_zstr("elapsed %s", self.elapsed_value());
    int tw = 0;
    if (self.font_ok) { rl::RLVector2 tsz = rl::measure_text_ex(self.font, txt, 20, 1); tw = (int)tsz.x; }
    else { tw = rl::measure_text(txt, 20); }
    int pad = 10;
    int box_w = tw + pad * 2;
    int box_h = 32;
    int bx = 10;
    int by = sh - box_h - 10;
    rl::draw_rectangle_rounded((rl::RLRectangle){ (float)bx, (float)by, (float)box_w, (float)box_h }, 0.25f, 6, (rl::RLColor){ 20, 22, 28, 215 });
    rl::draw_rectangle_rounded_lines_ex((rl::RLRectangle){ (float)bx, (float)by, (float)box_w, (float)box_h }, 0.25f, 6, 1.0f, (rl::RLColor){ 90, 96, 110, 255 });
    if (self.font_ok) {
        rl::draw_text_ex(self.font, txt, (rl::RLVector2){ (float)(bx + pad), (float)(by + 6) }, 20, 1, (rl::RLColor){ 220, 225, 235, 255 });
    } else {
        rl::draw_text(txt, bx + pad, by + 6, 20, (rl::RLColor){ 220, 225, 235, 255 });
    }
    (void)sw;
}

fn ushort param_type(graph::Node* n, int idx) {
    if (n.kind == graph::NodeKind.NK_INPUT || n.kind == graph::NodeKind.NK_CONST ||
        n.kind == graph::NodeKind.NK_CONST_I32 || n.kind == graph::NodeKind.NK_CONST_U32) {
        return authored_vtype(n);
    }
    switch (n.kind) {
        case graph::NodeKind.NK_DELAY_ON:
        case graph::NodeKind.NK_DELAY_OFF:
        case graph::NodeKind.NK_LPF:
            return idx == 0 ? VT_U32 : VT_FX;
        case graph::NodeKind.NK_CHANGED:
            if (idx == 1) return VT_U32;
            return VT_FX;
        case graph::NodeKind.NK_FLASH:
        case graph::NodeKind.NK_PULSE:
            return VT_U32;
        default:
            return VT_FX;
    }
}

fn int param_bits(graph::Node* n, int idx) {
    if (idx == 0) return n.param0;
    if (idx == 1) return n.param1;
    return n.param2;
}

fn ZString param_value_text(graph::Node* n, int idx) {
    int v = param_bits(n, idx);
    ushort t = param_type(n, idx);
    if (t == VT_I32) return string::tformat_zstr("%d", v);
    if (t == VT_U32) return string::tformat_zstr("%d", (uint)v);
    return fx_to_zstr_bits(v, frac_bits_for_vtype(t));
}

fn void Editor.adjust_param(&self, Node* n, int idx, int delta) {
    self.edit_begin();
    if (idx == 0) { n.param0 += delta; }
    else if (idx == 1) { n.param1 += delta; }
    else {
        n.param2 += delta;
        if (n.kind == graph::NodeKind.NK_PULSE && n.param2 < 1) { n.param2 = 1; }
    }
    self.graph_changed();
}

fn void Editor.draw_param_row(&self, Node* n, int pidx, ZString pname, int x, int y, int label_w, int cw) {
    bool editing = (self.param_edit_node == n.id && self.param_edit_idx == pidx);
    if (editing) {
        self.insp_text(x, y + 4, label_w - 4, string::tformat_zstr("%s:", pname), (rl::RLColor){ 210, 215, 225, 255 });
        rg::text_box((rl::RLRectangle){ (float)(x + label_w), (float)y, (float)(cw - label_w), 30 },
            (ZString)&self.param_edit_buf[0], 31, true);
    } else {
        ZString lbl = string::tformat_zstr("%s: %s", pname, param_value_text(n, pidx));
        if (!self.dt_edit && self.ui_button((rl::RLRectangle){ (float)x, (float)y, (float)cw, 30 }, lbl)) {
            self.start_param_edit(n, pidx);
        }
    }
}

struct Camera2 { float x; float y; float zoom; }

struct MenuItem { String label; graph::NodeKind kind; String node_label; }

const MenuItem[] MENU_ITEMS = {
    { "Input", graph::NodeKind.NK_INPUT, "input" },
    { "Output", graph::NodeKind.NK_OUTPUT, "output" },
    { "Const", graph::NodeKind.NK_CONST, "const" },
    { "Add", graph::NodeKind.NK_ADD, "add" },
    { "Sub", graph::NodeKind.NK_SUB, "sub" },
    { "Mul", graph::NodeKind.NK_MUL, "mul" },
    { "Div", graph::NodeKind.NK_DIV, "div" },
    { "Neg", graph::NodeKind.NK_NEG, "neg" },
    { "Abs", graph::NodeKind.NK_ABS, "abs" },
    { "Mod", graph::NodeKind.NK_MOD, "mod" },
    { "Min", graph::NodeKind.NK_MIN, "min" },
    { "Max", graph::NodeKind.NK_MAX, "max" },
    { "Clamp", graph::NodeKind.NK_CLAMP, "clamp" },
    { "Scale", graph::NodeKind.NK_SCALE, "scale" },
    { "InRange", graph::NodeKind.NK_IN_RANGE, "in_range" },
    { "Mux", graph::NodeKind.NK_MUX, "mux" },
    { "CmpEq", graph::NodeKind.NK_CMP_EQ, "cmp_eq" },
    { "CmpNe", graph::NodeKind.NK_CMP_NE, "cmp_ne" },
    { "CmpLt", graph::NodeKind.NK_CMP_LT, "cmp_lt" },
    { "CmpLe", graph::NodeKind.NK_CMP_LE, "cmp_le" },
    { "CmpGt", graph::NodeKind.NK_CMP_GT, "cmp_gt" },
    { "CmpGe", graph::NodeKind.NK_CMP_GE, "cmp_ge" },
    { "And", graph::NodeKind.NK_AND, "and" },
    { "Or", graph::NodeKind.NK_OR, "or" },
    { "Xor", graph::NodeKind.NK_XOR, "xor" },
    { "Not", graph::NodeKind.NK_NOT, "not" },
    { "Shl", graph::NodeKind.NK_SHL, "shl" },
    { "Shr", graph::NodeKind.NK_SHR, "shr" },
    { "BitAnd", graph::NodeKind.NK_BIT_AND, "bit_and" },
    { "BitOr", graph::NodeKind.NK_BIT_OR, "bit_or" },
    { "BitXor", graph::NodeKind.NK_BIT_XOR, "bit_xor" },
    { "BitNot", graph::NodeKind.NK_BIT_NOT, "bit_not" },
    { "Table1D", graph::NodeKind.NK_TABLE1D, "table1d" },
    { "Hyst", graph::NodeKind.NK_HYST, "hyst" },
    { "EdgeRise", graph::NodeKind.NK_EDGE_RISE, "edge_rise" },
    { "EdgeFall", graph::NodeKind.NK_EDGE_FALL, "edge_fall" },
    { "DelayOn", graph::NodeKind.NK_DELAY_ON, "delay_on" },
    { "DelayOff", graph::NodeKind.NK_DELAY_OFF, "delay_off" },
    { "SrLatch", graph::NodeKind.NK_SR_LATCH, "sr_latch" },
    { "Toggle", graph::NodeKind.NK_TOGGLE, "toggle" },
    { "Changed", graph::NodeKind.NK_CHANGED, "changed" },
    { "Flash", graph::NodeKind.NK_FLASH, "flash" },
    { "Pulse", graph::NodeKind.NK_PULSE, "pulse" },
    { "LPF", graph::NodeKind.NK_LPF, "lpf" },
    { "Slew", graph::NodeKind.NK_SLEW, "slew" },
    { "MinHold", graph::NodeKind.NK_MIN_HOLD, "min_hold" },
    { "MaxHold", graph::NodeKind.NK_MAX_HOLD, "max_hold" },
    { "Counter", graph::NodeKind.NK_COUNTER, "counter" },
    { "TimerUs", graph::NodeKind.NK_TIMER_US, "timer_us" },
};

fn int menu_item_height(int sh) {
    int rows = ((int)MENU_ITEMS.len + MENU_COLS - 1) / MENU_COLS;
    if (rows < 1) return 30;
    int avail = sh - EDITOR_TOP_H - 24;
    int ih = avail / rows;
    if (ih > 30) ih = 30;
    if (ih < 18) ih = 18;
    return ih;
}

struct Editor {
    graph::Graph g;
    Camera2 cam;
    graph::NodeId selected;
    graph::LinkId selected_link;
    uint tick_dt_us;
    uint cycle_dt_us;
    // scenario
    bool scenario_loaded;
    int scenario_current;
    int scenario_row_count;
    int scenario_col_count;
    int scenario_dt_col;
    uint[] scenario_row_dt;
    int[] scenario_map; // node id per column (0 if none)
    int[] scenario_rows; // flat row_count * col_count (raw bits)
    bool scenario_has_dt_default;
    uint scenario_dt_default;
    int scenario_active_row; // 0-based row applied to current cycle (-1 = none yet)
    bool panning;
    float pan_sx;
    float pan_sy;
    Camera2 pan_cam;
    bool dragging;
    bool drag_moved;
    graph::NodeId drag_node;
    float drag_offx;
    float drag_offy;
    bool mouse_press_active;
    float mouse_press_x;
    float mouse_press_y;
    bool linking;
    graph::NodeId link_from_node;
    graph::PortId link_from_port;
    bool menu_open;
    float menu_x;
    float menu_y;
    float menu_wx;
    float menu_wy;
    char[256] status;
    rl::RLFont font;
    bool font_ok;
    // vm simulation
    bool running;
    bool vm_ready;
    bool vm_eval_active;
    ushort vm_next_pc;
    uint dt_us;
    bool dt_edit;
    char[16] dt_buf;
    graph::NodeId param_edit_node;
    int param_edit_idx;
    char[32] param_edit_buf;
    void* vm_blob;
    usz vm_blob_size;
    char[] vm_prog_buf;
    char[] vm_slots_buf;
    uint[] vm_state_buf;
    char[] vm_vm_buf;
    int[16] last_out;
    uint last_out_count;
    ulong elapsed_us;
    bool eval_ran;
    bridge::BuildDebug dbg;
    int[] node_values;
    bool[] node_valid;
    usz node_values_cap;
    List{graph::NodeId} step_order;
    usz step_cursor;
    List{String} validation_msgs;
    // file picker
    bool picker_open;
    int picker_mode; // 1=open graph, 2=save graph, 3=open scenario, 4=compile to .bb
    String picker_dir;
    List{String} picker_entries;
    List{bool} picker_is_dir;
    char[256] picker_name;
    char[512] picker_dir_buf;
    int picker_scroll;
    bool picker_dir_edit;
    bool picker_name_edit;
    String start_dir;
    String examples_dir;
    String graph_path;
    bool graph_path_owned;
    String csv_path;
    bool csv_path_owned;
    String last_error;
    // clipboard / undo
    List{String} undo_stack;
    List{String} redo_stack;
    bool has_clip;
    graph::NodeKind clip_kind;
    String clip_label;
    int clip_p0;
    int clip_p1;
    int clip_flags;
    // inspector scroll + compile output
    int panel_w;
    bool resizing_panel;
    bool resizing_status;
    int status_h;
    int inspector_scroll;
    int inspector_content_h;
    int status_scroll;
    int status_content_h;
    bool ui_clip_active;
    int ui_clip_left;
    int ui_clip_right;
    int ui_clip_top;
    int ui_clip_bottom;
    String compile_path;
    bool compile_path_owned;
}

fn void Editor.init_logic(&self, Allocator alloc) {
    self.g.init(alloc);
    self.cam = { 20, 60, 1.0f };
    self.selected = 0;
    self.selected_link = 0;
    self.tick_dt_us = 10000;
    self.cycle_dt_us = 10000;
    self.dt_us = 10000;
    self.dt_edit = false;
    self.set_dt_buf_from_us();
    self.param_edit_node = 0;
    self.param_edit_idx = 0;
    self.scenario_loaded = false;
    self.scenario_current = 0;
    self.scenario_row_count = 0;
    self.scenario_col_count = 0;
    self.scenario_has_dt_default = false;
    self.scenario_dt_default = 0;
    self.scenario_dt_col = -1;
    self.scenario_active_row = -1;
    // arrays default null
    self.panning = false;
    self.dragging = false;
    self.linking = false;
    self.menu_open = false;
    self.set_status("ready");
    self.font_ok = false;
    self.running = false;
    self.vm_ready = false;
    self.vm_eval_active = false;
    self.vm_next_pc = 0;
    self.vm_blob = null;
    self.vm_blob_size = 0;
    self.last_out_count = 0;
    self.elapsed_us = 0;
    self.eval_ran = false;
    self.node_values_cap = 0;
    self.step_order.init(mem);
    self.step_cursor = 0;
    self.validation_msgs.init(mem);
    self.picker_entries.init(mem);
    self.picker_is_dir.init(mem);
    self.picker_open = false;
    self.picker_mode = 0;
    Path? cwd_opt = path::cwd(mem);
    if (try cwd = cwd_opt) {
        self.start_dir = cwd;
    } else {
        self.start_dir = ".".copy(mem);
    }
    self.picker_dir = self.start_dir.copy(mem);
    self.examples_dir = resolve_examples_dir(self.start_dir);
    self.picker_scroll = 0;
    self.picker_dir_edit = false;
    self.picker_name_edit = false;
    self.graph_path = "/tmp/ccvm_editor_graph.json";
    self.graph_path_owned = false;
    self.csv_path = "/tmp/ccvm_scenario.csv";
    self.csv_path_owned = false;
    self.last_error = "";
    self.undo_stack.init(mem);
    self.redo_stack.init(mem);
    self.has_clip = false;
    self.panel_w = EDITOR_PANEL_W;
    self.resizing_panel = false;
    self.resizing_status = false;
    self.status_h = 0;
    self.inspector_scroll = 0;
    self.inspector_content_h = 0;
    self.status_scroll = 0;
    self.status_content_h = 0;
    self.ui_clip_active = false;
    self.compile_path = "";
    self.compile_path_owned = false;

}

fn void Editor.init(&self, Allocator alloc) {
    self.init_logic(alloc);

    // Dark raygui style (set defaults first; load_style_default resets font).
    rg::load_style_default();
    rg::set_style(rg::RGGuiControl.DEFAULT, rg::RGGuiProperty.BORDER_WIDTH, 1);
    rg::set_style(rg::RGGuiControl.DEFAULT, rg::RGGuiProperty.TEXT_PADDING, 6);
    // colors: 0xRRGGBBAA
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)0,  (int)(0x5a5f6effu)); // BORDER_NORMAL
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)1,  (int)(0x3a3f48ffu)); // BASE_NORMAL
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)2,  (int)(0xe6e8ecffu)); // TEXT_NORMAL
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)3,  (int)(0x7a8292ffu)); // BORDER_FOCUSED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)4,  (int)(0x4a5260ffu)); // BASE_FOCUSED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)5,  (int)(0xf2f4f8ffu)); // TEXT_FOCUSED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)6,  (int)(0x9aa4b8ffu)); // BORDER_PRESSED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)7,  (int)(0x5a6478ffu)); // BASE_PRESSED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)8,  (int)(0xffffffffu)); // TEXT_PRESSED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)9,  (int)(0x3a3f48ffu)); // BORDER_DISABLED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)10, (int)(0x2a2e36ffu)); // BASE_DISABLED
    rg::set_style(rg::RGGuiControl.DEFAULT, (rg::RGGuiProperty)11, (int)(0x7a7f88ffu)); // TEXT_DISABLED
    rg::set_style(rg::RGGuiControl.DEFAULT, rg::RGGuiProperty.BACKGROUND_COLOR, (int)(0x1e2028ffu));
    rg::set_style(rg::RGGuiControl.DEFAULT, rg::RGGuiProperty.LINE_COLOR, (int)(0x5a6070ffu));

    // Load bundled DejaVu Sans Mono.
    ZString[4] font_paths = {
        "assets/DejaVuSansMono.ttf",
        "tools/editor/assets/DejaVuSansMono.ttf",
        "../assets/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    };
    for (int i = 0; i < 4; i++) {
        if (rl::file_exists(font_paths[i])) {
            rl::RLFont f = rl::load_font_ex(font_paths[i], 28, null, 0);
            if (f.texture.id != 0) {
                self.font = f;
                self.font_ok = true;
                rg::set_font(f);
                rg::set_style(rg::RGGuiControl.DEFAULT, rg::RGGuiProperty.TEXT_SIZE, 20);
                break;
            }
        }
    }

    graph::NodeId a = self.g.add_node(graph::NodeKind.NK_INPUT, "in_a", 60, 100);
    graph::NodeId b = self.g.add_node(graph::NodeKind.NK_INPUT, "in_b", 60, 220);
    graph::NodeId add = self.g.add_node(graph::NodeKind.NK_ADD, "add", 300, 150);
    graph::NodeId out = self.g.add_node(graph::NodeKind.NK_OUTPUT, "out", 540, 150);
    Node* na = self.g.node_at((usz)self.g.find_node_idx(a));
    Node* nb = self.g.node_at((usz)self.g.find_node_idx(b));
    Node* nadd = self.g.node_at((usz)self.g.find_node_idx(add));
    Node* nout = self.g.node_at((usz)self.g.find_node_idx(out));
    self.g.add_link(a, na.outputs.get(0), add, nadd.inputs.get(0));
    self.g.add_link(b, nb.outputs.get(0), add, nadd.inputs.get(1));
    self.g.add_link(add, nadd.outputs.get(0), out, nout.inputs.get(0));
    self.g.auto_layout();
    self.center_view();
    self.graph_changed();
}

fn void Editor.free(&self) {
    self.vm_free();
    bridge::clear_compile_error();
    mem::free(self.node_values);
    mem::free(self.node_valid);
    self.step_order.free();
    validate::clear_messages(&self.validation_msgs);
    self.validation_msgs.free();
    for (usz i = 0; i < (usz)self.picker_entries.len(); i++) mem::free(self.picker_entries.get((sz)i).ptr);
    self.picker_entries.free();
    self.picker_is_dir.free();
    if (self.picker_dir.len > 0) { mem::free(self.picker_dir.ptr); }
    if (self.start_dir.len > 0) { mem::free(self.start_dir.ptr); }
    if (self.examples_dir.len > 0) { mem::free(self.examples_dir.ptr); }
    if (self.graph_path_owned && self.graph_path.len > 0) { mem::free(self.graph_path.ptr); }
    if (self.csv_path_owned && self.csv_path.len > 0) { mem::free(self.csv_path.ptr); }
    if (self.clip_label.len > 0) { mem::free(self.clip_label.ptr); }
    if (self.compile_path_owned && self.compile_path.len > 0) { mem::free(self.compile_path.ptr); }
    for (usz i = 0; i < (usz)self.undo_stack.len(); i++) mem::free(self.undo_stack.get((sz)i).ptr);
    self.undo_stack.free();
    for (usz i = 0; i < (usz)self.redo_stack.len(); i++) mem::free(self.redo_stack.get((sz)i).ptr);
    self.redo_stack.free();
    mem::free(self.scenario_map);
    mem::free(self.scenario_rows);
    mem::free(self.scenario_row_dt);
    if (self.last_error.len > 0) mem::free(self.last_error.ptr);
    // Restore default font before exit; skip manual UnloadFont to avoid
    // a double-free/crash in this raylib/raygui binding path.
    if (self.font_ok) {
        rg::set_font(rl::get_font_default());
    }
    self.g.free();
}

fn void Editor.set_dt_buf_from_us(&self) {
    for (usz i = 0; i < 16; i++) self.dt_buf[i] = 0;
    String str = string::tformat("%d", self.dt_us);
    usz n = str.len;
    if (n > 15) n = 15;
    for (usz i = 0; i < n; i++) self.dt_buf[i] = str[i];
}

fn void Editor.set_status(&self, ZString msg) {
    for (usz i = 0; i < 256; i++) self.status[i] = 0;
    usz len = 0;
    while (msg[len] != 0 && len < 255) {
        self.status[len] = msg[len];
        len++;
    }
}

fn bool Editor.ui_button(&self, rl::RLRectangle r, ZString label) {
    rl::RLVector2 mouse = rl::get_mouse_position();
    bool hover = rl::check_collision_point_rec(mouse, r);
    bool down = hover && rl::is_mouse_button_down((rl::RLMouseButton)0);
    rl::RLColor bg = (rl::RLColor){ 58, 63, 74, 255 };
    if (hover) bg = (rl::RLColor){ 78, 86, 100, 255 };
    if (down) bg = (rl::RLColor){ 95, 108, 128, 255 };
    rl::draw_rectangle_rounded(r, 0.25f, 6, bg);
    rl::draw_rectangle_rounded_lines_ex(r, 0.25f, 6, 1.5f, (rl::RLColor){ 110, 118, 132, 255 });
    float fs = 20;
    if (self.font_ok) {
        rl::RLVector2 ts = rl::measure_text_ex(self.font, label, fs, 1);
        rl::draw_text_ex(self.font, label, (rl::RLVector2){ r.x + (r.width - ts.x) / 2, r.y + (r.height - fs) / 2 }, fs, 1, (rl::RLColor){ 235, 238, 242, 255 });
    } else {
        int tw = rl::measure_text(label, (int)fs);
        rl::draw_text(label, (int)r.x + ((int)r.width - tw) / 2, (int)r.y + ((int)r.height - (int)fs) / 2, (int)fs, (rl::RLColor){ 235, 238, 242, 255 });
    }
    bool press_inside = self.mouse_press_active && rl::check_collision_point_rec((rl::RLVector2){ self.mouse_press_x, self.mouse_press_y }, r);
    if (self.ui_clip_active) {
        if (self.mouse_press_x < (float)self.ui_clip_left || self.mouse_press_x > (float)self.ui_clip_right) return false;
        if (self.mouse_press_y < (float)self.ui_clip_top || self.mouse_press_y > (float)self.ui_clip_bottom) return false;
        rl::RLVector2 cur = rl::get_mouse_position();
        if (cur.x < (float)self.ui_clip_left || cur.x > (float)self.ui_clip_right) return false;
        if (cur.y < (float)self.ui_clip_top || cur.y > (float)self.ui_clip_bottom) return false;
    }
    return hover && press_inside && rl::is_mouse_button_released((rl::RLMouseButton)0);
}

fn void Editor.ui_text(&self, float x, float y, ZString text, float size, rl::RLColor color) {
    if (self.font_ok) {
        rl::draw_text_ex(self.font, text, (rl::RLVector2){ x, y }, size, 1, color);
    } else {
        rl::draw_text(text, (int)x, (int)y, (int)size, color);
    }
}

fn void Editor.insp_text(&self, int x, int y, int w, ZString text, rl::RLColor color) {
    if (w <= 0) return;
    rl::begin_scissor_mode(x, y, w, 22);
    self.ui_text((float)x, (float)(y + 2), text, 20, color);
    rl::end_scissor_mode();
}

fn void Editor.insp_sep(&self, int x, int y, int w) {
    rl::draw_line(x, y, x + w, y, (rl::RLColor){ 60, 64, 74, 255 });
}

fn bool Editor.ui_list_button(&self, rl::RLRectangle r, String label, bool is_dir) {
    rl::RLVector2 mouse = rl::get_mouse_position();
    bool hover = rl::check_collision_point_rec(mouse, r);
    bool down = hover && rl::is_mouse_button_down((rl::RLMouseButton)0);
    rl::RLColor bg = (rl::RLColor){ 50, 55, 66, 255 };
    if (hover) bg = (rl::RLColor){ 78, 86, 100, 255 };
    if (down) bg = (rl::RLColor){ 95, 108, 128, 255 };
    rl::draw_rectangle_rounded(r, 0.25f, 6, bg);
    rl::draw_rectangle_rounded_lines_ex(r, 0.25f, 6, 1.0f, (rl::RLColor){ 96, 104, 118, 255 });

    int icon_x = (int)r.x + 8;
    int icon_y = (int)(r.y + (r.height - 20.0f) / 2.0f);
    if (is_dir) {
        rl::draw_rectangle(icon_x, icon_y + 2, 10, 6, (rl::RLColor){ 235, 200, 120, 255 });
        rl::draw_rectangle_rounded((rl::RLRectangle){ (float)icon_x, (float)(icon_y + 6), 20.0f, 13.0f }, 0.25f, 4, (rl::RLColor){ 235, 200, 120, 255 });
    } else {
        rl::draw_rectangle_rounded((rl::RLRectangle){ (float)(icon_x + 2), (float)(icon_y + 1), 16.0f, 18.0f }, 0.2f, 4, (rl::RLColor){ 150, 175, 205, 255 });
        rl::draw_rectangle(icon_x + 6, icon_y + 6, 8, 2, (rl::RLColor){ 40, 44, 54, 255 });
        rl::draw_rectangle(icon_x + 6, icon_y + 10, 8, 2, (rl::RLColor){ 40, 44, 54, 255 });
    }

    int text_x = (int)r.x + 36;
    float max_w = r.width - 42.0f;
    usz len = label.len;
    if (len > 255) len = 255;
    char[256] buf;
    float fs = 20;
    bool fits = false;
    while (len > 0) {
        for (usz i = 0; i < len; i++) buf[i] = label[i];
        buf[len] = 0;
        float tw = 0;
        if (self.font_ok) { rl::RLVector2 ts = rl::measure_text_ex(self.font, (ZString)&buf[0], fs, 1); tw = ts.x; }
        else { tw = (float)rl::measure_text((ZString)&buf[0], (int)fs); }
        if (tw <= max_w) { fits = true; break; }
        len--;
    }
    if (fits && len > 0) {
        if (self.font_ok) {
            rl::draw_text_ex(self.font, (ZString)&buf[0], (rl::RLVector2){ (float)text_x, r.y + (r.height - fs) / 2 }, fs, 1, (rl::RLColor){ 235, 238, 242, 255 });
        } else {
            rl::draw_text((ZString)&buf[0], text_x, (int)(r.y + (r.height - fs) / 2), (int)fs, (rl::RLColor){ 235, 238, 242, 255 });
        }
    }
    bool press_inside = self.mouse_press_active && rl::check_collision_point_rec((rl::RLVector2){ self.mouse_press_x, self.mouse_press_y }, r);
    return hover && press_inside && rl::is_mouse_button_released((rl::RLMouseButton)0);
}

fn void Editor.center_view(&self) {
    if (self.g.nodes.len() == 0) return;
    float minx = self.g.nodes.get(0).x;
    float maxx = self.g.nodes.get(0).x + self.g.nodes.get(0).w;
    float miny = self.g.nodes.get(0).y;
    float maxy = self.g.nodes.get(0).y + self.g.nodes.get(0).h;
    for (usz i = 1; i < (usz)self.g.nodes.len(); i++) {
        Node* n = self.g.node_at(i);
        if (n.x < minx) minx = n.x;
        if (n.x + n.w > maxx) maxx = n.x + n.w;
        if (n.y < miny) miny = n.y;
        if (n.y + n.h > maxy) maxy = n.y + n.h;
    }
    float cx = (minx + maxx) * 0.5f;
    float cy = (miny + maxy) * 0.5f;
    int sw = rl::get_screen_width();
    int sh = rl::get_screen_height();
    int panel_w = self.panel_w;
    int tb_h = EDITOR_TOP_H;
    float margin = 60.0f;
    float canvas_w = (float)(sw - panel_w) - 2.0f * margin;
    float canvas_h = (float)(sh - tb_h) - 2.0f * margin;
    if (canvas_w < 100) canvas_w = 100;
    if (canvas_h < 100) canvas_h = 100;
    float gw = maxx - minx;
    float gh = maxy - miny;
    if (gw < 1) gw = 1;
    if (gh < 1) gh = 1;
    float zoom = (canvas_w / gw) < (canvas_h / gh) ? (canvas_w / gw) : (canvas_h / gh);
    if (zoom > 1.5f) zoom = 1.5f;
    if (zoom < 0.2f) zoom = 0.2f;
    self.cam.zoom = zoom;
    float canvas_cx = (float)(sw - panel_w) * 0.5f;
    float canvas_cy = (float)tb_h + (float)(sh - tb_h) * 0.5f;
    self.cam.x = cx - canvas_cx / zoom;
    self.cam.y = cy - canvas_cy / zoom;
}

fn String resolve_scenario_graph_path(String csv_path, String rel) {
    if (rel.len > 0 && rel[0] == '/') return rel.copy(mem);
    int slash = -1;
    for (usz i = 0; i < csv_path.len; i++) {
        if (csv_path[i] == '/') slash = (int)i;
    }
    if (slash >= 0) {
        String dir = csv_path[:slash];
        String cand = join_path(dir, rel);
        if (path::is_file((path::Path)cand)) return cand;
        mem::free(cand.ptr);
    }
    return rel.copy(mem);
}

fn bool Editor.load_scenario(&self, String path) {
    self.clear_scenario();
    char[]? data_opt = file::load_temp(path);
    if (catch err = data_opt) return false;
    char[] data = data_opt;
    String text = (String)data;
    String[] lines = text.split(mem, "\n");

    // directives in comment lines: "# graph: <path>" and "# dt_us: <value>"
    bool has_graph_directive = false;
    String graph_directive = "";
    for (usz i = 0; i < (usz)lines.len; i++) {
        String t = lines[i].trim();
        if (t.len < 2 || t[0] != '#') continue;
        String content = t[1:t.len - 1].trim();
        String lower = content.to_lower_tcopy();
        if (lower.starts_with("graph:") && content.len > 6) {
            graph_directive = content[6:content.len - 6].trim();
            has_graph_directive = graph_directive.len > 0;
        } else if (lower.starts_with("dt_us:") && content.len > 6) {
            String dval = content[6:content.len - 6].trim();
            if (try dtv = dval.to_uint()) {
                self.scenario_has_dt_default = true;
                self.scenario_dt_default = dtv;
            }
        }
    }

    if (!has_graph_directive) {
        self.set_error("scenario missing '# graph:' metadata");
        mem::free(lines.ptr);
        return false;
    }
    {
        String gpath = resolve_scenario_graph_path(path, graph_directive);
        if (path::is_file((path::Path)gpath) == false || !iojson::load_graph(&self.g, gpath)) {
            self.set_error(string::tformat("scenario graph not found: %s", gpath));
            mem::free(gpath.ptr);
            mem::free(lines.ptr);
            return false;
        }
        self.set_graph_path(gpath);
        mem::free(gpath.ptr);
        self.selected = 0;
        self.selected_link = 0;
        self.g.auto_layout();
        if (rl::is_window_ready()) self.center_view();
        self.graph_changed();
    }

    // collect non-empty, non-comment lines
    String[] rows = mem::new_array(String, (sz)lines.len);
    usz rc = 0;
    for (usz i = 0; i < (usz)lines.len; i++) {
        String t = lines[i].trim();
        if (t.len == 0) continue;
        if (t[0] == '#') continue;
        rows[rc++] = t;
    }
    mem::free(lines.ptr);
    if (rc < 2) { mem::free(rows.ptr); return false; }

    String[] header = rows[0].split(mem, ",");
    int col_count = (int)header.len;
    if (col_count <= 0 || col_count > 256) { mem::free(header.ptr); mem::free(rows.ptr); return false; }

    // reset via clear_scenario done at start; set up mapping
    self.scenario_col_count = col_count;
    self.scenario_map = mem::new_array(int, (sz)col_count);
    for (int i = 0; i < col_count; i++) self.scenario_map[i] = 0;

    for (int i = 0; i < col_count; i++) {
        String cname = header[i].trim();
        if (cname == "dt_us") { self.scenario_map[i] = -1; self.scenario_dt_col = i; continue; }
        // try integer node id
        bool isnum = cname.len > 0;
        int nid = 0;
        for (usz k = 0; k < cname.len; k++) {
            char c = cname[k];
            if (c < '0' || c > '9') { isnum = false; break; }
            nid = nid * 10 + (int)(c - '0');
        }
        if (isnum && nid > 0) {
            int idx = self.g.find_node_idx((uint)nid);
            if (idx >= 0 && self.g.nodes.get((sz)idx).kind == graph::NodeKind.NK_INPUT) {
                self.scenario_map[i] = nid;
                continue;
            }
        }
        // match by label
        for (usz j = 0; j < (usz)self.g.nodes.len(); j++) {
            graph::Node n = self.g.nodes.get((sz)j);
            if (n.kind == graph::NodeKind.NK_INPUT && n.label == cname) {
                self.scenario_map[i] = (int)n.id;
                break;
            }
        }
    }
    mem::free(header.ptr);

    int row_count = (int)rc - 1;
    self.scenario_row_count = row_count;
    self.scenario_rows = mem::new_array(int, (sz)(row_count * col_count));
    if (self.scenario_dt_col >= 0) {
        self.scenario_row_dt = mem::new_array(uint, (sz)row_count);
        for (int r = 0; r < row_count; r++) self.scenario_row_dt[r] = 0;
    }
    for (int r = 0; r < row_count; r++) {
        String[] vals = rows[r+1].split(mem, ",");
        for (int c = 0; c < col_count; c++) {
            String vs = "";
            if (c < (int)vals.len) vs = vals[c].trim();
            if (c == self.scenario_dt_col) {
                if (try dtu = vs.to_uint()) {
                    if (self.scenario_row_dt.len > (usz)r) self.scenario_row_dt[r] = dtu;
                }
                self.scenario_rows[(usz)(r * col_count + c)] = 0;
                continue;
            }
            int bits = 0;
            int nid = self.scenario_map[c];
            ushort vt = VT_FX;
            if (nid > 0) {
                int nidx = self.g.find_node_idx((uint)nid);
                if (nidx >= 0) vt = authored_vtype(self.g.node_at((usz)nidx));
            }
            if (vs.len > 0) {
                String vl = vs.to_lower_tcopy();
                int fb = frac_bits_for_vtype(vt);
                if (vl == "true") { bits = (fb > 0) ? (1 << fb) : 1; }
                else if (vl == "false") { bits = 0; }
                else if (vt == VT_I32) { bits = parse_param_text(vs, VT_I32); }
                else if (vt == VT_U32) { bits = parse_param_text(vs, VT_U32); }
                else { bits = fx_from_decimal_bits(vs, fb > 0 ? fb : 16); }
            }
            self.scenario_rows[(usz)(r * col_count + c)] = bits;
        }
        mem::free(vals.ptr);
    }

    self.scenario_loaded = true;
    self.scenario_current = 0;
    self.elapsed_us = 0;
    mem::free(rows.ptr);
    return true;
}

fn void Editor.clear_scenario(&self) {
    mem::free(self.scenario_map);
    mem::free(self.scenario_rows);
    self.scenario_map = {};
    self.scenario_rows = {};
    self.scenario_loaded = false;
    self.scenario_current = 0;
    self.scenario_row_count = 0;
    self.scenario_col_count = 0;
    self.scenario_has_dt_default = false;
    self.scenario_dt_default = 0;
    self.scenario_dt_col = -1;
    mem::free(self.scenario_row_dt);
    self.scenario_row_dt = {};
    self.scenario_active_row = -1;
}

fn void Editor.apply_scenario_row(&self) {
    if (!self.scenario_loaded || self.scenario_row_count <= 0) return;
    int r = self.scenario_current;
    int cc = self.scenario_col_count;
    self.scenario_active_row = r;
    uint dt = self.scenario_has_dt_default ? self.scenario_dt_default : self.tick_dt_us;
    if (self.scenario_dt_col >= 0 && self.scenario_row_dt.len > (usz)r) {
        dt = self.scenario_row_dt[r];
    }
    for (int c = 0; c < cc; c++) {
        int nid = self.scenario_map[c];
        if (nid == -1) {
            continue; // dt_us handled via scenario_row_dt above
        } else if (nid != 0) {
            int idx = self.g.find_node_idx((uint)nid);
            if (idx >= 0) { graph::Node* np = self.g.node_at((usz)idx); np.param0 = self.scenario_rows[(usz)(r * cc + c)]; }
        }
    }
    self.tick_dt_us = dt;
    self.scenario_current++;
    if (self.scenario_current >= self.scenario_row_count) self.scenario_current = 0;
}

fn int Editor.scenario_display_row(&self) {
    if (!self.scenario_loaded || self.scenario_row_count <= 0) return 0;
    int r = self.scenario_active_row >= 0 ? self.scenario_active_row : self.scenario_current;
    if (r < 0) { r = 0; }
    if (r >= self.scenario_row_count) { r = self.scenario_row_count - 1; }
    return r + 1;
}

fn void Editor.set_error(&self, String msg) {
    if (self.last_error.len > 0) { mem::free(self.last_error.ptr); }
    if (msg.len == 0) { self.last_error = {}; return; }
    self.last_error = msg.copy(mem);
}

fn void Editor.set_graph_path(&self, String path) {
    if (self.graph_path_owned && self.graph_path.len > 0) { mem::free(self.graph_path.ptr); }
    self.graph_path = path.copy(mem);
    self.graph_path_owned = true;
}

fn void Editor.set_csv_path(&self, String path) {
    if (self.csv_path_owned && self.csv_path.len > 0) { mem::free(self.csv_path.ptr); }
    self.csv_path = path.copy(mem);
    self.csv_path_owned = true;
}

fn void Editor.set_compile_path(&self, String path) {
    if (self.compile_path_owned && self.compile_path.len > 0) { mem::free(self.compile_path.ptr); }
    self.compile_path = path.copy(mem);
    self.compile_path_owned = true;
}

fn String json_path_for_bb(String bb_path) {
    int slash = -1;
    int dot = -1;
    for (usz i = 0; i < bb_path.len; i++) {
        if (bb_path[i] == '/') { slash = (int)i; dot = -1; }
        else if (bb_path[i] == '.' && (int)i > slash) { dot = (int)i; }
    }
    if (dot > slash) {
        return string::tformat("%s.json", bb_path[:(usz)dot]).copy(mem);
    }
    return string::tformat("%s.json", bb_path).copy(mem);
}

fn bool Editor.compile_to(&self, String out_path) {
    bool ok = ccvm_editor::bridge::compile_graph(&self.g, out_path);
    if (!ok) {
        self.set_status("compile failed");
        self.set_error(bridge::compile_error().str_view());
        return false;
    }
    String jpath = json_path_for_bb(out_path);
    bool jok = iojson::save_graph(&self.g, jpath);
    if (jok) {
        self.set_status(string::tformat("compiled %s (+json)", out_path).zstr_tcopy());
        self.set_error("");
    } else {
        self.set_status(string::tformat("compiled %s (json export failed)", out_path).zstr_tcopy());
        self.set_error("graph json export failed");
    }
    mem::free(jpath.ptr);
    return jok;
}

fn void Editor.graph_changed(&self) {
    self.vm_free();
    self.running = false;
    validate::validate_graph(&self.g, &self.validation_msgs);
    self.vm_compile_and_init();
    self.eval_ran = false;
    self.scenario_active_row = -1;
}

const int UNDO_MAX = 64;

fn void Editor.edit_begin(&self) {
    String snap = iojson::graph_to_json(&self.g);
    while (self.undo_stack.len() >= UNDO_MAX) {
        String old = self.undo_stack.get(0);
        mem::free(old.ptr);
        self.undo_stack.remove_at(0);
    }
    self.undo_stack.push(snap);
    for (usz i = 0; i < (usz)self.redo_stack.len(); i++) {
        mem::free(self.redo_stack.get((sz)i).ptr);
    }
    self.redo_stack.clear();
}

fn void Editor.restore_snapshot(&self, String snap) {
    if (iojson::load_graph_from_json(&self.g, snap)) {
        self.selected = 0;
        self.selected_link = 0;
        self.graph_changed();
    }
}

fn void Editor.undo(&self) {
    if (self.undo_stack.len() == 0) { self.set_status("nothing to undo"); return; }
    String cur = iojson::graph_to_json(&self.g);
    String? prev_opt = self.undo_stack.pop();
    if (catch err = prev_opt) return;
    String prev = prev_opt;
    self.redo_stack.push(cur);
    self.restore_snapshot(prev);
    mem::free(prev.ptr);
    self.set_status("undo");
}

fn void Editor.redo(&self) {
    if (self.redo_stack.len() == 0) { self.set_status("nothing to redo"); return; }
    String cur = iojson::graph_to_json(&self.g);
    String? nxt_opt = self.redo_stack.pop();
    if (catch err = nxt_opt) return;
    String nxt = nxt_opt;
    self.undo_stack.push(cur);
    self.restore_snapshot(nxt);
    mem::free(nxt.ptr);
    self.set_status("redo");
}

fn void Editor.copy_selected(&self) {
    if (self.selected == 0) return;
    int idx = self.g.find_node_idx(self.selected);
    if (idx < 0) return;
    Node* n = self.g.node_at((usz)idx);
    self.has_clip = true;
    self.clip_kind = n.kind;
    if (self.clip_label.len > 0) { mem::free(self.clip_label.ptr); }
    self.clip_label = n.label.copy(mem);
    self.clip_p0 = n.param0;
    self.clip_p1 = n.param1;
    self.clip_flags = n.flags;
    self.set_status("copied node");
}

fn void Editor.paste_at(&self, float x, float y) {
    if (!self.has_clip) return;
    graph::NodeId nid = self.g.add_node(self.clip_kind, self.clip_label, x, y);
    int idx = self.g.find_node_idx(nid);
    if (idx >= 0) {
        Node* n = self.g.node_at((usz)idx);
        n.param0 = self.clip_p0;
        n.param1 = self.clip_p1;
        n.flags = self.clip_flags;
    }
    self.selected = nid;
    self.selected_link = 0;
    self.graph_changed();
    self.set_status("pasted node");
}

fn void Editor.focus_selected(&self) {
    if (self.selected == 0) return;
    int idx = self.g.find_node_idx(self.selected);
    if (idx < 0) return;
    Node* n = self.g.node_at((usz)idx);
    int sw = rl::get_screen_width();
    int sh = rl::get_screen_height();
    int panel_w = self.panel_w;
    int tb_h = EDITOR_TOP_H;
    float cx = n.x + n.w * 0.5f;
    float cy = n.y + n.h * 0.5f;
    float canvas_cx = (float)(sw - panel_w) * 0.5f;
    float canvas_cy = (float)tb_h + (float)(sh - tb_h) * 0.5f;
    self.cam.x = cx - canvas_cx / self.cam.zoom;
    self.cam.y = cy - canvas_cy / self.cam.zoom;
}

fn String Editor.picker_name_string(&self) {
    ZString z = (ZString)&self.picker_name[0];
    return z.str_view();
}

fn void Editor.picker_set_name(&self, String name) {
    for (usz i = 0; i < 256; i++) self.picker_name[i] = 0;
    usz n = name.len;
    if (n > 255) n = 255;
    for (usz i = 0; i < n; i++) self.picker_name[i] = name[i];
}

fn String Editor.picker_dir_buf_string(&self) {
    ZString z = (ZString)&self.picker_dir_buf[0];
    return z.str_view();
}

fn void Editor.picker_set_dir_buf(&self, String dir) {
    for (usz i = 0; i < 512; i++) self.picker_dir_buf[i] = 0;
    usz n = dir.len;
    if (n > 511) n = 511;
    for (usz i = 0; i < n; i++) self.picker_dir_buf[i] = dir[i];
}

fn void Editor.picker_chdir(&self, String nd) {
    if (self.picker_dir.len > 0) { mem::free(self.picker_dir.ptr); }
    self.picker_dir = nd.copy(mem);
    self.picker_scroll = 0;
    self.picker_dir_edit = false;
    self.picker_set_dir_buf(self.picker_dir);
    self.picker_refresh();
}

fn void Editor.picker_apply_dir_buf(&self) {
    String np = self.picker_dir_buf_string();
    if (np.len == 0 || !path::is_dir((path::Path)np)) {
        self.set_error("not a directory");
        self.picker_set_dir_buf(self.picker_dir);
        self.picker_dir_edit = false;
        return;
    }
    self.set_error("");
    self.picker_chdir(np);
}

fn String resolve_examples_dir(String start_dir) {
    String c1 = join_path(start_dir, "examples");
    if (path::is_dir((path::Path)c1)) return c1;
    mem::free(c1.ptr);
    String c2 = join_path(start_dir, "../examples");
    if (path::is_dir((path::Path)c2)) return c2;
    mem::free(c2.ptr);
    String c3 = join_path(start_dir, "tools/editor/examples");
    if (path::is_dir((path::Path)c3)) return c3;
    mem::free(c3.ptr);
    return start_dir.copy(mem);
}

fn String join_path(String dir, String name) {
    if (dir.len == 0) return name.copy(mem);
    char last = dir[dir.len - 1];
    if (last == '/') return string::tformat("%s%s", dir, name).copy(mem);
    return string::tformat("%s/%s", dir, name).copy(mem);
}

fn String dir_of(String path) {
    int slash = -1;
    for (usz i = 0; i < path.len; i++) if (path[i] == '/') slash = (int)i;
    if (slash <= 0) return "/".copy(mem);
    return path[:slash].copy(mem);
}

fn String base_of(String path) {
    int slash = -1;
    for (usz i = 0; i < path.len; i++) if (path[i] == '/') slash = (int)i;
    if (slash < 0) return path.copy(mem);
    usz start = (usz)(slash + 1);
    return path[start:path.len - start].copy(mem);
}

fn bool str_has_ext(String name, String ext) {
    if (ext.len == 0 || name.len < ext.len + 1) return false;
    usz d = name.len - ext.len;
    if (name[d - 1] != '.') return false;
    for (usz i = 0; i < ext.len; i++) {
        char a = name[d + i];
        char b = ext[i];
        if (a >= 'A' && a <= 'Z') { a = (char)(a - 'A' + 'a'); }
        if (b >= 'A' && b <= 'Z') { b = (char)(b - 'A' + 'a'); }
        if (a != b) return false;
    }
    return true;
}

fn bool str_has_csv_ext(String name) {
    return str_has_ext(name, "csv");
}

fn bool str_has_json_ext(String name) {
    return str_has_ext(name, "json");
}

fn bool str_less(String a, String b) {
    usz n = a.len < b.len ? a.len : b.len;
    for (usz i = 0; i < n; i++) {
        if (a[i] < b[i]) return true;
        if (a[i] > b[i]) return false;
    }
    return a.len < b.len;
}

fn void Editor.picker_refresh(&self) {
    for (usz i = 0; i < (usz)self.picker_entries.len(); i++) {
        mem::free(self.picker_entries.get((sz)i).ptr);
    }
    self.picker_entries.clear();
    self.picker_is_dir.clear();

    path::PathList? list_opt = path::ls(mem, (path::Path)self.picker_dir, false, false, "", false, true);
    if (catch err = list_opt) {
        return;
    }
    path::PathList list = list_opt;
    usz count = (usz)list.len();
    for (usz i = 0; i < count; i++) {
        String name = list.get((sz)i);
        String full = join_path(self.picker_dir, name);
        bool isd = path::is_dir((path::Path)full);
        mem::free(full.ptr);
        if (!isd) {
            if (self.picker_mode == 3 && !str_has_csv_ext(name)) { mem::free(name.ptr); continue; }
            if (self.picker_mode == 1 && !str_has_json_ext(name)) { mem::free(name.ptr); continue; }
        }
        self.picker_entries.push(name);
        self.picker_is_dir.push(isd);
    }
    list.free();
    count = (usz)self.picker_entries.len();

    // simple insertion sort by name (dirs first, then files)
    for (usz i = 1; i < count; i++) {
        String key = self.picker_entries.get((sz)i);
        bool key_dir = self.picker_is_dir.get((sz)i);
        usz j = i;
        while (j > 0) {
            bool before = false;
            if (self.picker_is_dir.get((sz)(j-1)) != key_dir) {
                before = self.picker_is_dir.get((sz)(j-1));
            } else {
                before = str_less(self.picker_entries.get((sz)(j-1)), key);
            }
            if (before) break;
            self.picker_entries.set_at((sz)j, self.picker_entries.get((sz)(j-1)));
            self.picker_is_dir.set_at((sz)j, self.picker_is_dir.get((sz)(j-1)));
            j--;
        }
        self.picker_entries.set_at((sz)j, key);
        self.picker_is_dir.set_at((sz)j, key_dir);
    }
}

fn void Editor.picker_open_for(&self, int mode) {
    self.picker_open = true;
    self.picker_mode = mode;
    self.set_error("");
    if (mode == 1) {
        if (self.graph_path_owned) {
            String base = base_of(self.graph_path);
            self.picker_set_name(base);
            mem::free(base.ptr);
        } else {
            self.picker_set_name("");
        }
    } else if (mode == 3) {
        if (self.csv_path_owned) {
            String base = base_of(self.csv_path);
            self.picker_set_name(base);
            mem::free(base.ptr);
        } else {
            self.picker_set_name("");
        }
    } else if (mode == 4) {
        if (self.compile_path_owned && self.compile_path.len > 0) {
            String base = base_of(self.compile_path);
            self.picker_set_name(base);
            mem::free(base.ptr);
        } else {
            self.picker_set_name("out.bb");
        }
    } else {
        String base = base_of(self.graph_path);
        self.picker_set_name(base);
        mem::free(base.ptr);
    }
    self.picker_name_edit = false;
    self.picker_dir_edit = false;
    if (mode == 1 || mode == 3) {
        self.picker_chdir(self.examples_dir);
    } else if (mode == 4 && self.compile_path_owned && self.compile_path.len > 0) {
        String dir = dir_of(self.compile_path);
        self.picker_chdir(dir);
        mem::free(dir.ptr);
    } else {
        self.picker_chdir(self.start_dir);
    }
}

fn void Editor.picker_confirm(&self) {
    String name = self.picker_name_string();
    if (name.len == 0) { self.set_error("no filename"); return; }
    String full = join_path(self.picker_dir, name);
    if (self.picker_mode == 1) {
        if (iojson::load_graph(&self.g, full)) {
            bool had_scenario = self.scenario_loaded;
            self.set_graph_path(full);
            self.clear_scenario();
            self.elapsed_us = 0;
            self.selected = 0;
            self.selected_link = 0;
            self.graph_changed();
            self.g.auto_layout();
            self.center_view();
            if (had_scenario) {
                self.set_status("loaded graph (scenario unloaded)");
            } else {
                self.set_status("loaded graph");
            }
            self.set_error("");
            self.picker_open = false;
        } else {
            self.set_error(string::tformat("load failed: %s", full));
        }
    } else if (self.picker_mode == 2) {
        if (iojson::save_graph(&self.g, full)) {
            self.set_graph_path(full);
            self.set_status("saved graph");
            self.set_error("");
            self.picker_open = false;
        } else {
            self.set_error(string::tformat("save failed: %s", full));
        }
    } else if (self.picker_mode == 3) {
        if (self.load_scenario(full)) {
            self.set_csv_path(full);
            self.set_status("loaded scenario");
            self.set_error("");
            self.picker_open = false;
        } else {
            if (self.last_error.len > 0) {
                self.set_error(string::tformat("%s [%s]", self.last_error, full));
            } else {
                self.set_error(string::tformat("scenario load failed: %s", full));
            }
        }
    } else if (self.picker_mode == 4) {
        if (self.compile_to(full)) {
            self.set_compile_path(full);
            self.picker_open = false;
        }
    }
    mem::free(full.ptr);
}

fn void Editor.picker_navigate(&self, String subdir) {
    String nd = join_path(self.picker_dir, subdir);
    self.picker_chdir(nd);
    mem::free(nd.ptr);
}

fn void Editor.picker_up(&self) {
    if (self.picker_dir == "/" || self.picker_dir.len == 0) return;
    int slash = -1;
    for (usz i = 0; i + 1 < self.picker_dir.len; i++) if (self.picker_dir[i] == '/') slash = (int)i;
    if (slash <= 0) {
        self.picker_chdir("/");
    } else {
        String cp = self.picker_dir[:slash].copy(mem);
        self.picker_chdir(cp);
        mem::free(cp.ptr);
    }
}

fn bool kind_is_int_output(graph::NodeKind k) {
    switch (k) {
        case graph::NodeKind.NK_CONST_I32:
        case graph::NodeKind.NK_ADD_I32:
        case graph::NodeKind.NK_SUB_I32:
        case graph::NodeKind.NK_MUL_I32:
        case graph::NodeKind.NK_DIV_I32:
        case graph::NodeKind.NK_MOD_I32:
        case graph::NodeKind.NK_SHL:
        case graph::NodeKind.NK_SHR:
        case graph::NodeKind.NK_BIT_AND:
        case graph::NodeKind.NK_BIT_OR:
        case graph::NodeKind.NK_BIT_XOR:
        case graph::NodeKind.NK_BIT_NOT:
        case graph::NodeKind.NK_CLAMP_I32:
        case graph::NodeKind.NK_FX_TO_I32:
        case graph::NodeKind.NK_COUNTER:
            return true;
        default:
            return false;
    }
}

fn ushort authored_vtype(graph::Node* n) {
    if (n.kind == graph::NodeKind.NK_CONST_I32) return VT_I32;
    if (n.kind == graph::NodeKind.NK_CONST_U32) return VT_U32;
    if (n.vtype == VT_I32 || n.vtype == VT_U32 || n.vtype == VT_FX8 || n.vtype == VT_FX24) return n.vtype;
    return VT_FX;
}

fn uint input_slot_bits(graph::Node* n) {
    return (uint)n.param0;
}

fn bool kind_is_known_value(graph::NodeKind k) {
    return k == graph::NodeKind.NK_INPUT || k == graph::NodeKind.NK_CONST || k == graph::NodeKind.NK_CONST_I32 || k == graph::NodeKind.NK_CONST_U32;
}

fn bool kind_is_u32_output(graph::NodeKind k) {
    switch (k) {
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
            return true;
        default:
            return false;
    }
}

fn bool kind_is_stateful(graph::NodeKind k) {
    switch (k) {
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
        case graph::NodeKind.NK_SLEW:
        case graph::NodeKind.NK_MIN_HOLD:
        case graph::NodeKind.NK_MAX_HOLD:
        case graph::NodeKind.NK_COUNTER:
        case graph::NodeKind.NK_TIMER_US:
        case graph::NodeKind.NK_LPF:
            return true;
        default:
            return false;
    }
}

fn void Editor.ensure_node_values(&self, uint max_id) {
    usz need = (usz)max_id + 1;
    if (need <= self.node_values_cap) return;
    usz ncap = self.node_values_cap * 2;
    if (ncap < need) ncap = need;
    if (ncap < 64) ncap = 64;
    int[] nv = mem::new_array(int, (sz)ncap);
    bool[] nl = mem::new_array(bool, (sz)ncap);
    for (usz i = 0; i < self.node_values_cap; i++) {
        nv[i] = self.node_values[i];
        nl[i] = self.node_valid[i];
    }
    mem::free(self.node_values);
    mem::free(self.node_valid);
    self.node_values = nv;
    self.node_valid = nl;
    self.node_values_cap = ncap;
}

fn void Editor.clear_node_values(&self) {
    for (usz i = 0; i < self.node_values_cap; i++) {
        self.node_values[i] = 0;
        self.node_valid[i] = false;
    }
}

fn void Editor.invalidate_node_value(&self, graph::NodeId id) {
    if ((usz)id < self.node_values_cap) {
        self.node_values[id] = 0;
        self.node_valid[id] = false;
    }
}

// Output nodes are passive: whenever their source node is evaluated, the output
// shows that value immediately (an Output node has no VM instruction to step).
fn void Editor.refresh_outputs(&self) {
    for (usz i = 0; i < (usz)self.g.nodes.len(); i++) {
        Node* n = self.g.node_at(i);
        if (n.kind != graph::NodeKind.NK_OUTPUT) continue;
        graph::NodeId src = n.inputs.len() > 0 ? self.input_source(n.inputs.get(0)) : 0;
        if (src != 0 && self.node_is_evaluated(src)) {
            self.set_node_value(n.id, self.node_value(src));
        } else {
            self.invalidate_node_value(n.id);
        }
    }
}

// Input, Const and ConstI32 values are known from the graph configuration and
// are valid immediately at reset / cycle start (unlike computed nodes).
fn void Editor.seed_known_values(&self) {
    for (usz i = 0; i < (usz)self.g.nodes.len(); i++) {
        Node* n = self.g.node_at(i);
        if (n.kind == graph::NodeKind.NK_INPUT || n.kind == graph::NodeKind.NK_CONST ||
            n.kind == graph::NodeKind.NK_CONST_I32 || n.kind == graph::NodeKind.NK_CONST_U32) {
            self.set_node_value(n.id, n.param0);
        }
    }
    self.refresh_outputs();
}

fn void Editor.set_node_value(&self, graph::NodeId id, int bits) {
    if ((usz)id < self.node_values_cap) {
        self.node_values[id] = bits;
        self.node_valid[id] = true;
    }
}

fn int Editor.node_value(&self, graph::NodeId id) {
    if ((usz)id >= self.node_values_cap) return 0;
    return self.node_values[id];
}

fn bool Editor.node_is_evaluated(&self, graph::NodeId id) {
    if ((usz)id >= self.node_values_cap) return false;
    return self.node_valid[id];
}

fn bridge::BuildNodeInfo* Editor.find_dbg_node(&self, uint tag) {
    if (self.dbg.nodes == null) return null;
    for (usz i = 0; i < (usz)self.dbg.node_count; i++) {
        if (self.dbg.nodes[i].tag == tag) return &self.dbg.nodes[i];
    }
    return null;
}

fn bridge::BuildNodeInfo* Editor.find_dbg_node_pc(&self, uint pc) {
    if (self.dbg.nodes == null) return null;
    for (usz i = 0; i < (usz)self.dbg.node_count; i++) {
        if ((uint)self.dbg.nodes[i].pc == pc) return &self.dbg.nodes[i];
    }
    return null;
}

fn bridge::BuildIoInfo* Editor.find_dbg_input(&self, uint tag) {
    if (self.dbg.inputs == null) return null;
    for (usz i = 0; i < (usz)self.dbg.input_count; i++) {
        if (self.dbg.inputs[i].tag == tag) return &self.dbg.inputs[i];
    }
    return null;
}

fn bridge::BuildIoInfo* Editor.find_dbg_output(&self, uint tag) {
    if (self.dbg.outputs == null) return null;
    for (usz i = 0; i < (usz)self.dbg.output_count; i++) {
        if (self.dbg.outputs[i].tag == tag) return &self.dbg.outputs[i];
    }
    return null;
}

fn uint Editor.state_u(&self, uint index) {
    if (!self.vm_ready) return 0;
    return ccvm_get_state_u((void*)self.vm_vm_buf.ptr, index);
}

fn String Editor.state_text(&self, graph::Node* n) {
    if (!self.vm_ready) return "state: (no vm)";
    bridge::BuildNodeInfo* di = self.find_dbg_node(n.id);
    if (di == null || di.state_words == 0) return "state: (none)";
    uint b = di.state_base;
    switch (n.kind) {
        case graph::NodeKind.NK_HYST:
            return string::tformat("state: out=%d", (int)self.state_u(b));
        case graph::NodeKind.NK_EDGE_RISE:
        case graph::NodeKind.NK_EDGE_FALL:
            return string::tformat("state: prev=%d", (int)self.state_u(b));
        case graph::NodeKind.NK_DELAY_ON:
        case graph::NodeKind.NK_DELAY_OFF:
            return string::tformat("state: out=%d accum=%d", (int)self.state_u(b), (int)(uint)self.state_u(b + 1));
        case graph::NodeKind.NK_SR_LATCH:
            return string::tformat("state: out=%d", (int)self.state_u(b));
        case graph::NodeKind.NK_TOGGLE:
            return string::tformat("state: out=%d prev=%d", (int)self.state_u(b), (int)self.state_u(b + 1));
        case graph::NodeKind.NK_CHANGED:
            return string::tformat("state: out=%d accum=%d", (int)self.state_u(b + 2), (int)(uint)self.state_u(b + 3));
        case graph::NodeKind.NK_FLASH:
            return string::tformat("state: on=%d accum=%d", (int)self.state_u(b), (int)(uint)self.state_u(b + 1));
        case graph::NodeKind.NK_PULSE:
            return string::tformat("state: on=%d rem=%d acc=%d", (int)self.state_u(b + 2), bitcast(self.state_u(b + 1), int), (int)(uint)self.state_u(b + 3));
        case graph::NodeKind.NK_SLEW:
            return string::tformat("state: cur=%s", fx_to_zstr(bitcast(self.state_u(b), int)));
        case graph::NodeKind.NK_MIN_HOLD:
        case graph::NodeKind.NK_MAX_HOLD:
            return string::tformat("state: hold=%s", fx_to_zstr(bitcast(self.state_u(b), int)));
        case graph::NodeKind.NK_COUNTER:
            return string::tformat("state: count=%d", bitcast(self.state_u(b), int));
        case graph::NodeKind.NK_TIMER_US:
            return string::tformat("state: acc=%d", (int)(uint)self.state_u(b));
        case graph::NodeKind.NK_LPF:
            return string::tformat("state: y=%s", fx_to_zstr(bitcast(self.state_u(b), int)));
        default:
            return "";
    }
}

fn bool Editor.step_order_contains(&self, graph::NodeId id) {
    for (usz i = 0; i < (usz)self.step_order.len(); i++) {
        if (self.step_order.get((sz)i) == id) return true;
    }
    return false;
}

fn void Editor.step_order_add(&self, graph::NodeId id) {
    if (id == 0) return;
    if (self.step_order_contains(id)) return;
    self.step_order.push(id);
}

fn void Editor.build_step_order(&self) {
    self.step_order.clear();
    // Only computed nodes are step targets. Input/Const/ConstI32 are known values
    // and Output nodes are passive eager mirrors of their source.
    for (usz i = 0; i < (usz)self.dbg.node_count; i++) {
        if (self.dbg.nodes[i].pc == 0xFFFF) continue;
        graph::NodeId tag = self.dbg.nodes[i].tag;
        if (tag == 0) continue;
        int gi = self.g.find_node_idx(tag);
        if (gi >= 0) {
            graph::NodeKind k = self.g.nodes.get((sz)gi).kind;
            if (kind_is_known_value(k) || k == graph::NodeKind.NK_OUTPUT) continue;
        }
        self.step_order_add(tag);
    }
    // Safety net: include any computed graph node missing from debug metadata.
    for (usz i = 0; i < (usz)self.g.nodes.len(); i++) {
        Node* n = self.g.node_at(i);
        if (kind_is_known_value(n.kind) || n.kind == graph::NodeKind.NK_OUTPUT) continue;
        self.step_order_add(n.id);
    }
    self.step_cursor = 0;
}

fn graph::NodeId Editor.step_next_node(&self) {
    if (self.step_order.len() == 0) return 0;
    usz c = self.step_cursor;
    if (c >= (usz)self.step_order.len()) c = 0;
    return self.step_order.get((sz)c);
}

fn void Editor.vm_free(&self) {
    if (self.vm_blob != null) { mem::free(self.vm_blob); self.vm_blob = null; }
    if (self.vm_prog_buf.ptr != null) { mem::free(self.vm_prog_buf); self.vm_prog_buf = {}; }
    if (self.vm_slots_buf.ptr != null) { mem::free(self.vm_slots_buf); self.vm_slots_buf = {}; }
    if (self.vm_state_buf.ptr != null) { mem::free(self.vm_state_buf); self.vm_state_buf = {}; }
    if (self.vm_vm_buf.ptr != null) { mem::free(self.vm_vm_buf); self.vm_vm_buf = {}; }
    bridge::compile_debug_free(&self.dbg);
    self.step_order.clear();
    self.step_cursor = 0;
    self.vm_ready = false;
    self.vm_eval_active = false;
    self.vm_next_pc = 0;
    self.last_out_count = 0;
}

fn void Editor.vm_reset_state(&self) {
    if (!self.vm_ready) return;
    if (self.vm_eval_active) { ccvm_eval_abort((void*)self.vm_vm_buf.ptr); self.vm_eval_active = false; }
    ccvm_init((void*)self.vm_vm_buf.ptr, (void*)self.vm_prog_buf.ptr, (void*)self.vm_slots_buf.ptr, self.vm_state_buf.ptr);
    self.clear_node_values();
    self.seed_known_values();
    self.vm_next_pc = 0;
}

fn bool Editor.vm_compile_and_init(&self) {
    self.vm_free();
    void* blob = null;
    usz size = 0;
    bridge::BuildDebug dbg;
    if (!bridge::compile_graph_blob_debug(&self.g, &blob, &size, &dbg) || blob == null || size == 0) {
        bridge::compile_debug_free(&dbg);
        self.set_status("compile failed");
        self.set_error(bridge::compile_error().str_view());
        return false;
    }
    self.dbg = dbg;
    self.vm_blob = blob;
    self.vm_blob_size = size;
    self.vm_prog_buf = mem::new_array(char, 256);
    if (!ccvm_program_load(self.vm_blob, (uint)self.vm_blob_size, (void*)self.vm_prog_buf.ptr)) {
        self.set_status("VM load failed");
        self.set_error("VM load failed");
        self.vm_free();
        return false;
    }
    void* prog = (void*)self.vm_prog_buf.ptr;
    uint sc = ccvm_program_slot_count(prog);
    uint sw = ccvm_program_state_words(prog);
    self.vm_slots_buf = mem::new_array(char, (sz)(sc * 4));
    self.vm_state_buf = mem::new_array(uint, (sz)sw);
    self.vm_vm_buf = mem::new_array(char, 128);
    ccvm_init((void*)self.vm_vm_buf.ptr, prog, (void*)self.vm_slots_buf.ptr, self.vm_state_buf.ptr);
    self.ensure_node_values(self.g.next_node);
    self.clear_node_values();
    self.seed_known_values();
    self.build_step_order();
    self.vm_ready = true;
    self.vm_eval_active = false;
    self.vm_next_pc = 0;
    self.last_out_count = 0;
    self.eval_ran = false;
    return true;
}

fn void Editor.vm_set_inputs_all(&self) {
    void* prog = (void*)self.vm_prog_buf.ptr;
    void* vm = (void*)self.vm_vm_buf.ptr;
    uint ic = ccvm_program_input_count(prog);
    for (uint i = 0; i < ic; i++) ccvm_set_input_u(vm, i, bitcast(0.0f, uint));
    for (usz i = 0; i < (usz)self.g.nodes.len(); i++) {
        graph::Node n = self.g.nodes.get((sz)i);
        if (n.kind != graph::NodeKind.NK_INPUT) continue;
        int idx = ccvm_find_input(prog, (uint)n.id);
        if (idx >= 0) ccvm_set_input_u(vm, (uint)idx, input_slot_bits(&n));
    }
}

fn void Editor.vm_set_input_node(&self, Node* n) {
    void* prog = (void*)self.vm_prog_buf.ptr;
    int idx = ccvm_find_input(prog, (uint)n.id);
    if (idx >= 0) ccvm_set_input_u((void*)self.vm_vm_buf.ptr, (uint)idx, input_slot_bits(n));
    self.set_node_value(n.id, n.param0);
}

fn int Editor.vm_step_instruction(&self) {
    if (!self.vm_eval_active) return CCVM_STEP_DONE;
    uint pc = self.vm_next_pc;
    int res = ccvm_eval_step((void*)self.vm_vm_buf.ptr);
    if (res == CCVM_STEP_ERROR) {
        self.vm_eval_active = false;
        return res;
    }
    self.vm_next_pc = (ushort)(pc + 1);
    bridge::BuildNodeInfo* di = self.find_dbg_node_pc(pc);
    if (di != null && di.tag != 0) {
        uint bits = ccvm_get_slot_u((void*)self.vm_vm_buf.ptr, di.slot);
        self.set_node_value(di.tag, (int)bits);
    }
    if (res == CCVM_STEP_DONE) self.vm_eval_active = false;
    return res;
}

fn void Editor.vm_finish_eval_capture(&self) {
    void* prog = (void*)self.vm_prog_buf.ptr;
    void* vm = (void*)self.vm_vm_buf.ptr;
    uint oc = ccvm_program_output_count(prog);
    self.last_out_count = oc;
    if (self.last_out_count > 16) self.last_out_count = 16;
    for (uint i = 0; i < self.last_out_count; i++) {
        self.last_out[i] = (int)ccvm_get_output_u(vm, i);
    }
    for (usz i = 0; i < (usz)self.dbg.input_count; i++) {
        bridge::BuildIoInfo* ii = &self.dbg.inputs[i];
        if (ii.tag == 0) continue;
        uint bits = ccvm_get_slot_u(vm, ii.slot);
        self.set_node_value(ii.tag, (int)bits);
    }
    for (usz i = 0; i < (usz)self.dbg.output_count; i++) {
        bridge::BuildIoInfo* oi = &self.dbg.outputs[i];
        if (oi.tag == 0) continue;
        uint bits = ccvm_get_slot_u(vm, oi.slot);
        self.set_node_value(oi.tag, (int)bits);
    }
}

fn ZString Editor.out_status_value(&self, uint idx) {
    int v = idx < self.last_out_count ? self.last_out[idx] : 0;
    ushort t = 0;
    if (idx < self.dbg.output_count) t = self.dbg.outputs[idx].type;
    if (t == 1) return string::tformat_zstr("%d", v);
    if (t == 2) return string::tformat_zstr("%d", (uint)v);
    if (t == 3) return v != 0 ? "1" : "0";
    return fx_text_for_type(v, t);
}

fn void Editor.update_output_status(&self) {
    uint oc = ccvm_program_output_count((void*)self.vm_prog_buf.ptr);
    if (oc == 0) {
        self.set_status("eval ok (no outputs)");
    } else if (oc == 1) {
        self.set_status(string::tformat_zstr("out0=%s", self.out_status_value(0)));
    } else {
        self.set_status(string::tformat_zstr("out0=%s out1=%s", self.out_status_value(0), self.out_status_value(1)));
    }
}

fn bool Editor.vm_run_one_eval(&self, bool update_status) {
    if (!self.vm_ready) {
        if (!self.vm_compile_and_init()) return false;
    }
    if (self.vm_eval_active) { ccvm_eval_abort((void*)self.vm_vm_buf.ptr); self.vm_eval_active = false; }
    if (self.scenario_loaded && self.scenario_row_count > 0) {
        self.apply_scenario_row();
    }
    self.vm_set_inputs_all();
    uint eval_dt = self.tick_dt_us;
    if (!ccvm_eval_begin((void*)self.vm_vm_buf.ptr, eval_dt)) return false;
    self.vm_eval_active = true;
    self.vm_next_pc = 0;
    while (self.vm_eval_active) {
        int r = self.vm_step_instruction();
        if (r != CCVM_STEP_RUNNING) break;
    }
    self.vm_finish_eval_capture();
    self.refresh_outputs();
    self.elapsed_us += (ulong)eval_dt;
    self.step_cursor = 0;
    self.eval_ran = true;
    if (update_status) self.update_output_status();
    return true;
}

fn void Editor.vm_step_node(&self) {
    if (!self.vm_ready) {
        if (!self.vm_compile_and_init()) return;
    }
    if (self.step_order.len() == 0) {
        // Only known values / passive outputs: running an eval completes the cycle.
        self.vm_run_one_eval(true);
        return;
    }
    if (self.step_cursor == 0) {
        // Cycle start: computed nodes are unevaluated; Input/Const values are known immediately.
        self.clear_node_values();
        self.eval_ran = false;
        if (self.scenario_loaded && self.scenario_row_count > 0) {
            self.apply_scenario_row();
        }
        self.seed_known_values();
        self.vm_set_inputs_all();
        if (!self.vm_eval_active) {
            self.cycle_dt_us = self.tick_dt_us;
            if (!ccvm_eval_begin((void*)self.vm_vm_buf.ptr, self.cycle_dt_us)) return;
            self.vm_eval_active = true;
            self.vm_next_pc = 0;
        }
    }

    graph::NodeId nid = self.step_order.get((sz)self.step_cursor);
    int idx = self.g.find_node_idx(nid);
    if (idx >= 0) {
        Node* n = self.g.node_at((usz)idx);
        if (n.kind == graph::NodeKind.NK_INPUT) {
            self.vm_set_input_node(n);
        } else if (n.kind == graph::NodeKind.NK_OUTPUT) {
            bridge::BuildIoInfo* oi = self.find_dbg_output(n.id);
            if (oi != null) {
                uint bits = ccvm_get_slot_u((void*)self.vm_vm_buf.ptr, oi.slot);
                self.set_node_value(n.id, (int)bits);
            }
        } else {
            bridge::BuildNodeInfo* di = self.find_dbg_node(n.id);
            if (di != null) {
                while (self.vm_eval_active && (uint)self.vm_next_pc <= (uint)di.pc) {
                    int r = self.vm_step_instruction();
                    if (r != CCVM_STEP_RUNNING) break;
                }
            }
        }
        self.set_status(string::tformat("step: %s (id %d)", n.label, (int)n.id).zstr_tcopy());
    }

    self.refresh_outputs();

    self.step_cursor++;
    if (self.step_cursor >= (usz)self.step_order.len()) {
        while (self.vm_eval_active) {
            int r = self.vm_step_instruction();
            if (r != CCVM_STEP_RUNNING) break;
        }
        self.step_cursor = 0;
        self.vm_finish_eval_capture();
        self.elapsed_us += (ulong)self.cycle_dt_us;
        self.eval_ran = true;
        self.update_output_status();
    }
}

fn void Editor.toggle_run(&self) {
    if (!self.running) {
        if (!self.vm_ready) {
            self.vm_compile_and_init();
        }
        if (self.vm_ready) {
            if (self.step_cursor != 0 || self.vm_eval_active) {
                self.vm_reset_state();
                self.step_cursor = 0;
            }
            self.running = true;
        }
    } else {
        self.running = false;
    }
}

fn void Editor.reset_runtime(&self) {
    self.running = false;
    self.scenario_current = 0;
    self.scenario_active_row = -1;
    if (self.vm_ready) {
        self.vm_reset_state();
    } else {
        self.vm_compile_and_init();
    }
    self.step_cursor = 0;
    self.elapsed_us = 0;
    self.eval_ran = false;
    self.set_status("reset");
}

fn void Editor.run_once(&self) {
    self.running = false;
    if (!self.vm_ready) {
        if (!self.vm_compile_and_init()) return;
    }
    if (self.vm_eval_active) { ccvm_eval_abort((void*)self.vm_vm_buf.ptr); self.vm_eval_active = false; }
    self.vm_reset_state();
    self.step_cursor = 0;
    self.vm_run_one_eval(true);
}

fn void Editor.run_vm(&self) {
    if (!self.vm_ready) {
        if (!self.vm_compile_and_init()) return;
    }
    if (self.step_cursor != 0 || self.vm_eval_active) {
        self.vm_reset_state();
        self.step_cursor = 0;
    }
    self.vm_run_one_eval(true);
}

fn void wire_ctrl(rl::RLVector2 a, rl::RLVector2 b, rl::RLVector2* c1, rl::RLVector2* c2) {
    float dx = (b.x - a.x) * 0.5f;
    if (dx < 40.0f) dx = 40.0f;
    *c1 = { a.x + dx, a.y };
    *c2 = { b.x - dx, b.y };
}

fn rl::RLVector2 bezier_at(float t, rl::RLVector2 p0, rl::RLVector2 p1, rl::RLVector2 p2, rl::RLVector2 p3) {
    float u = 1.0f - t;
    return {
        u*u*u*p0.x + 3*u*u*t*p1.x + 3*u*t*t*p2.x + t*t*t*p3.x,
        u*u*u*p0.y + 3*u*u*t*p1.y + 3*u*t*t*p2.y + t*t*t*p3.y
    };
}

fn graph::LinkId hit_link(Editor* e, float wx, float wy) {
    for (usz i = 0; i < (usz)e.g.links.len(); i++) {
        graph::Link l = e.g.links.get((sz)i);
        int fi = e.g.find_node_idx(l.from_node);
        int ti = e.g.find_node_idx(l.to_node);
        if (fi < 0 || ti < 0) continue;
        graph::Node* from_n = e.g.node_at((usz)fi);
        graph::Node* to_n = e.g.node_at((usz)ti);
        int si = -1; int di = -1;
        for (usz j = 0; j < (usz)from_n.outputs.len(); j++) if (from_n.outputs.get((sz)j) == l.from_port) { si = (int)j; break; }
        for (usz j = 0; j < (usz)to_n.inputs.len(); j++) if (to_n.inputs.get((sz)j) == l.to_port) { di = (int)j; break; }
        if (si < 0 || di < 0) continue;
        rl::RLVector2 p0 = e.ws(from_n.x + from_n.w, from_n.y + EDITOR_PORT_Y0 + (float)si * EDITOR_PORT_STEP);
        rl::RLVector2 p3 = e.ws(to_n.x, to_n.y + EDITOR_PORT_Y0 + (float)di * EDITOR_PORT_STEP);
        rl::RLVector2 p1;
        rl::RLVector2 p2;
        wire_ctrl(p0, p3, &p1, &p2);
        rl::RLVector2 prev = p0;
        for (int seg = 1; seg <= 20; seg++) {
            float t = (float)seg / 20.0f;
            rl::RLVector2 cur = bezier_at(t, p0, p1, p2, p3);
            float vx = cur.x - prev.x;
            float vy = cur.y - prev.y;
            float rx = wx - prev.x;
            float ry = wy - prev.y;
            float len2 = vx * vx + vy * vy;
            float tt = len2 > 0 ? (rx * vx + ry * vy) / len2 : 0.0f;
            if (tt < 0) tt = 0;
            if (tt > 1) tt = 1;
            float dx = wx - (prev.x + tt * vx);
            float dy = wy - (prev.y + tt * vy);
            if (dx * dx + dy * dy < 36.0f) return l.id;
            prev = cur;
        }
    }
    return 0;
}

struct NodeVmInfo {
    bool found;
    int slot;
    ushort type;
    ushort state_base;
    ushort state_words;
    ushort pc;
    bool is_channel;
    uint channel_id;
    ZString name;
}

fn ZString vm_type_name(ushort t) {
    if (t == 0) return "fx16";
    if (t == 1) return "i32";
    if (t == 2) return "u32";
    if (t == 3) return "bool";
    if (t == 4) return "fx8";
    if (t == 5) return "fx24";
    return "?";
}

fn ZString fx_text_for_type(int v, ushort t) {
    if (t == 4) return fx_to_zstr_bits(v, 8);
    if (t == 5) return fx_to_zstr_bits(v, 24);
    return fx_to_zstr_bits(v, 16);
}

fn NodeVmInfo Editor.node_vm_info(&self, graph::NodeId id) {
    NodeVmInfo info;
    info.found = false;
    info.slot = -1;
    info.type = 0;
    info.state_base = 0;
    info.state_words = 0;
    info.pc = 0xFFFF;
    info.is_channel = false;
    info.channel_id = 0;
    info.name = "";
    if (!self.vm_ready) return info;
    bridge::BuildNodeInfo* dn = self.find_dbg_node(id);
    if (dn != null) {
        info.found = true;
        info.slot = (int)dn.slot;
        info.type = dn.out_type;
        info.state_base = dn.state_base;
        info.state_words = dn.state_words;
        info.pc = dn.pc;
        info.name = (ZString)&dn.name[0];
        return info;
    }
    bridge::BuildIoInfo* din = self.find_dbg_input(id);
    if (din != null) {
        info.found = true;
        info.slot = (int)din.slot;
        info.type = din.type;
        info.is_channel = true;
        info.channel_id = din.id;
        info.name = (ZString)&din.name[0];
        return info;
    }
    bridge::BuildIoInfo* dout = self.find_dbg_output(id);
    if (dout != null) {
        info.found = true;
        info.slot = (int)dout.slot;
        info.type = dout.type;
        info.is_channel = true;
        info.channel_id = dout.id;
        info.name = (ZString)&dout.name[0];
        return info;
    }
    return info;
}

fn int Editor.node_slot(&self, graph::NodeId id) {
    NodeVmInfo info = self.node_vm_info(id);
    return info.found ? info.slot : -1;
}

fn String Editor.node_label_by_id(&self, graph::NodeId id) {
    int idx = self.g.find_node_idx(id);
    if (idx < 0) return "?";
    return self.g.node_at((usz)idx).label;
}

fn ushort Editor.node_type(&self, graph::NodeId id) {
    NodeVmInfo info = self.node_vm_info(id);
    return info.found ? info.type : VT_FX;
}

fn ZString Editor.out_badge(&self, Node* n) {
    if (!self.node_is_evaluated(n.id)) return "= ?";
    int ov = self.node_value(n.id);
    ushort t = self.node_type(n.id);
    if (t == VT_U32) return string::tformat_zstr("= %d", (uint)ov);
    if (t == VT_I32) return string::tformat_zstr("= %d", ov);
    if (t == VT_BOOL) return ((uint)ov != 0) ? "= 1" : "= 0";
    return string::tformat_zstr("= %s", fx_text_for_type(ov, t));
}

fn ZString Editor.out_inspector(&self, Node* n) {
    if (!self.node_is_evaluated(n.id)) return "out = ?";
    int ov = self.node_value(n.id);
    ushort t = self.node_type(n.id);
    if (t == VT_U32) return string::tformat_zstr("out = %d", (uint)ov);
    if (t == VT_I32) return string::tformat_zstr("out = %d", ov);
    if (t == VT_BOOL) return ((uint)ov != 0) ? "out = 1" : "out = 0";
    return string::tformat_zstr("out = %s", fx_text_for_type(ov, t));
}

fn ZString Editor.input_port_text(&self, graph::NodeId dst_node_id, graph::PortId pid) {
    graph::NodeId src = self.input_source(pid);
    if (src == 0) {
        if (self.node_is_evaluated(dst_node_id)) return "0";
        return "?";
    }
    if (!self.node_is_evaluated(src)) return "?";
    return self.format_value(src, self.node_value(src));
}

fn ZString Editor.format_value(&self, graph::NodeId source_id, int v) {
    ushort t = self.node_type(source_id);
    if (t == VT_U32) return string::tformat_zstr("%d", (uint)v);
    if (t == VT_I32) return string::tformat_zstr("%d", v);
    if (t == VT_BOOL) return ((uint)v != 0) ? "1" : "0";
    return fx_text_for_type(v, t);
}


fn graph::NodeId Editor.input_source(&self, graph::PortId pid) {
    for (usz i = 0; i < (usz)self.g.links.len(); i++) {
        graph::Link l = self.g.links.get((sz)i);
        if (l.to_port == pid) return l.from_node;
    }
    return 0;
}

fn rl::RLVector2 Editor.ws(&self, float x, float y) {
    return { (x - self.cam.x) * self.cam.zoom, (y - self.cam.y) * self.cam.zoom };
}
fn rl::RLVector2 Editor.sw(&self, float sx, float sy) {
    return { sx / self.cam.zoom + self.cam.x, sy / self.cam.zoom + self.cam.y };
}

fn rl::RLVector2 Editor.port_pos(&self, Node* n, graph::PortId port_id, bool output) {
    if (output) {
        for (usz j = 0; j < (usz)n.outputs.len(); j++) {
            if (n.outputs.get((sz)j) == port_id) return self.ws(n.x + n.w, n.y + EDITOR_PORT_Y0 + (float)j * EDITOR_PORT_STEP);
        }
        return self.ws(n.x + n.w, n.y + EDITOR_PORT_Y0);
    } else {
        for (usz j = 0; j < (usz)n.inputs.len(); j++) {
            if (n.inputs.get((sz)j) == port_id) return self.ws(n.x, n.y + EDITOR_PORT_Y0 + (float)j * EDITOR_PORT_STEP);
        }
        return self.ws(n.x, n.y + EDITOR_PORT_Y0);
    }
}

fn void Editor.draw(&self) {
    int w = rl::get_screen_width();
    int h = rl::get_screen_height();
    int step = (int)(40 * self.cam.zoom); if (step < 10) step = 10;
    int ox = (int)(-(self.cam.x * self.cam.zoom)) % step;
    int oy = (int)(-(self.cam.y * self.cam.zoom)) % step;
    rl::RLColor grid = (rl::RLColor){45,45,50,255};
    for (int x = ox; x < w; x += step) rl::draw_line(x, 0, x, h, grid);
    for (int y = oy; y < h; y += step) rl::draw_line(0, y, w, y, grid);

    foreach (link : self.g.links.array_view()) {
        int fi = self.g.find_node_idx(link.from_node);
        int ti = self.g.find_node_idx(link.to_node);
        if (fi < 0 || ti < 0) continue;
        Node* from_n = self.g.node_at((usz)fi);
        Node* to_n = self.g.node_at((usz)ti);
        rl::RLVector2 a = self.port_pos(from_n, link.from_port, true);
        rl::RLVector2 b = self.port_pos(to_n, link.to_port, false);
        rl::RLColor lc = (link.id == self.selected_link) ? (rl::RLColor){255,210,90,255} : (rl::RLColor){180,180,190,255};
        rl::RLVector2 c1;
        rl::RLVector2 c2;
        wire_ctrl(a, b, &c1, &c2);
        float thick = (link.id == self.selected_link) ? 3.0f : 2.0f;
        rl::RLVector2 prev = a;
        for (int seg = 1; seg <= 20; seg++) {
            float t = (float)seg / 20.0f;
            rl::RLVector2 cur = bezier_at(t, a, c1, c2, b);
            rl::draw_line_ex(prev, cur, thick, lc);
            prev = cur;
        }
    }

    float zoom = self.cam.zoom;
    for (usz i = 0; i < (usz)self.g.nodes.len(); i++) {
        Node* n = self.g.node_at(i);
        rl::RLVector2 p = self.ws(n.x, n.y);
        int nw = (int)(n.w * zoom);
        int nh = (int)(n.h * zoom);
        bool sel = (self.selected == n.id);
        bool is_next = (!self.running) && (self.step_next_node() == n.id);
        rl::RLColor body_bg = sel ? (rl::RLColor){70,70,55,255} : (rl::RLColor){40,40,46,255};
        rl::RLColor header_bg = sel ? (rl::RLColor){94,88,56,255} : (rl::RLColor){58,64,82,255};
        if (is_next && !sel) { header_bg = (rl::RLColor){52,96,68,255}; }
        rl::RLColor border = sel ? (rl::RLColor){220,190,90,255} : (rl::RLColor){120,120,130,255};
        if (validate::missing_inputs(&self.g, n) > 0) border = (rl::RLColor){210,90,90,255};
        if (is_next && !sel) border = (rl::RLColor){120,255,140,255};
        rl::RLRectangle rr = { p.x, p.y, (float)nw, (float)nh };
        float title_h = EDITOR_TITLE_H * zoom;
        if (title_h > (float)nh) title_h = (float)nh;

        // body
        rl::draw_rectangle_rounded(rr, 0.08f, 6, body_bg);
        // title band
        if (title_h > 1.0f) {
            rl::RLRectangle hr = { p.x + 1.0f, p.y + 1.0f, (float)nw - 2.0f, title_h - 1.0f };
            rl::draw_rectangle_rounded(hr, 0.08f, 6, header_bg);
            rl::draw_line((int)p.x + 1, (int)(p.y + title_h), (int)(p.x + nw) - 1, (int)(p.y + title_h), (rl::RLColor){ 110, 116, 130, 255 });
        }
        rl::draw_rectangle_rounded_lines_ex(rr, 0.08f, 6, 2, border);

        // title text + output badge (clipped to the title band)
        float label_fs = 22.0f * zoom;
        float badge_fs = 18.0f * zoom;
        if (self.font_ok) {
            if (label_fs >= 6.0f && title_h > 4.0f) {
                float pad = 8.0f * zoom;
                ZString ovs = is_next ? "NEXT" : self.out_badge(n);
                float badge_w = 0.0f;
                rl::RLVector2 osz = { 0, 0 };
                if (badge_fs >= 6.0f) {
                    osz = rl::measure_text_ex(self.font, ovs, badge_fs, 1);
                    badge_w = osz.x;
                }
                int label_w = (int)((float)nw - badge_w - 3.0f * pad);
                if (label_w < 1) { label_w = 1; }
                rl::begin_scissor_mode((int)p.x + 1, (int)p.y + 1, label_w, (int)title_h - 1);
                rl::draw_text_ex(self.font, (ZString)n.label, (rl::RLVector2){ p.x + pad, p.y + (title_h - label_fs) * 0.5f }, label_fs, 1, rl::RAYWHITE);
                rl::end_scissor_mode();
                if (badge_fs >= 6.0f) {
                    rl::begin_scissor_mode((int)p.x + 1, (int)p.y + 1, nw - 2, (int)title_h - 1);
                    rl::RLColor vc = is_next ? (rl::RLColor){ 160, 255, 175, 255 } : (rl::RLColor){ 170, 235, 180, 255 };
                    rl::draw_text_ex(self.font, ovs, (rl::RLVector2){ p.x + (float)nw - osz.x - pad, p.y + (title_h - badge_fs) * 0.5f }, badge_fs, 1, vc);
                    rl::end_scissor_mode();
                }
            }
        } else {
            rl::draw_text((ZString)n.label, (int)p.x + 8, (int)p.y + 8, 22, rl::RAYWHITE);
        }

        float port_r = 10.0f * zoom;
        if (port_r < 3.5f) port_r = 3.5f;
        if (port_r > 14.0f) port_r = 14.0f;
        float port_fs = 18.0f * zoom;
        bool show_port_vals = self.font_ok && zoom >= 0.6f;

        for (usz j = 0; j < (usz)n.inputs.len(); j++) {
            rl::RLVector2 pp = self.ws(n.x, n.y + EDITOR_PORT_Y0 + (float)j * EDITOR_PORT_STEP);
            graph::PortId pid = n.inputs.get((sz)j);
            rl::RLColor pc = validate::has_link_to(&self.g, pid) ? (rl::RLColor){90,160,255,255} : (rl::RLColor){200,80,80,255};
            rl::draw_circle((int)pp.x, (int)pp.y, port_r, pc);
            if (show_port_vals) {
                ZString ivs = self.input_port_text(n.id, pid);
                rl::RLVector2 isz = rl::measure_text_ex(self.font, ivs, port_fs, 1);
                rl::draw_text_ex(self.font, ivs, (rl::RLVector2){ pp.x + 14.0f * zoom, pp.y - isz.y / 2 }, port_fs, 1, (rl::RLColor){150,190,230,255});
            }
        }
        for (usz j = 0; j < (usz)n.outputs.len(); j++) {
            rl::RLVector2 pp = self.ws(n.x + n.w, n.y + EDITOR_PORT_Y0 + (float)j * EDITOR_PORT_STEP);
            rl::draw_circle((int)pp.x, (int)pp.y, port_r, (rl::RLColor){255,140,90,255});
            if (show_port_vals) {
                ZString ovs = self.node_is_evaluated(n.id) ? self.format_value(n.id, self.node_value(n.id)) : "?";
                rl::RLVector2 osz = rl::measure_text_ex(self.font, ovs, port_fs, 1);
                rl::draw_text_ex(self.font, ovs, (rl::RLVector2){ pp.x - osz.x - 14.0f * zoom, pp.y - osz.y / 2 }, port_fs, 1, (rl::RLColor){160,225,170,255});
            }
        }
    }

    if (self.linking) {
        int fi = self.g.find_node_idx(self.link_from_node);
        if (fi >= 0) {
            Node* from_n = self.g.node_at((usz)fi);
            rl::RLVector2 a = self.port_pos(from_n, self.link_from_port, true);
            rl::RLVector2 m = rl::get_mouse_position();
            rl::draw_line_v(a, m, rl::GRAY);
        }
    }

    // --- UI (raygui) ---
    int sw = rl::get_screen_width();
    int sh = rl::get_screen_height();
    self.draw_elapsed_overlay(sw, sh);
    int tb_h = EDITOR_TOP_H;
    if (self.panel_w < 360) { self.panel_w = 360; }
    if (self.panel_w > sw - 300) { self.panel_w = sw - 300; }
    int panel_w = self.panel_w;

    if (self.picker_open) {
        self.draw_picker(sw, sh);
        return;
    }

    // top bar
    rg::panel((rl::RLRectangle){ 0, 0, (float)sw, (float)tb_h }, null);
    int tx = 8;
    int ty = 10;
    int bw = 72;
    int bh = 40;
    int gap = 4;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, (float)bw, (float)bh }, self.running ? "Pause" : "Run")) {
        self.toggle_run();
    } tx += bw + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, 104, (float)bh }, "Run Once")) { self.run_once(); } tx += 104 + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, (float)bw, (float)bh }, "Step")) { self.running = false; self.vm_step_node(); } tx += bw + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, (float)bw, (float)bh }, "Reset")) {
        self.reset_runtime();
    } tx += bw + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, 88, (float)bh }, "Redraw")) { self.g.auto_layout(); self.center_view(); self.set_status("redrawn"); } tx += 88 + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, 100, (float)bh }, "Compile")) { self.picker_open_for(4); } tx += 100 + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, 64, (float)bh }, "Save")) { self.picker_open_for(2); } tx += 64 + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, 64, (float)bh }, "Load")) { self.picker_open_for(1); } tx += 64 + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, 104, (float)bh }, "Scenario")) { self.picker_open_for(3); } tx += 104 + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, (float)bw, (float)bh }, "Undo")) { self.undo(); } tx += bw + gap;
    if (self.ui_button((rl::RLRectangle){ (float)tx, (float)ty, (float)bw, (float)bh }, "Redo")) { self.redo(); } tx += bw + gap;
    // dt field (right of buttons), microseconds, full u32 range
    if (self.font_ok) {
        rl::draw_text_ex(self.font, "dt_us", (rl::RLVector2){ (float)(tx + 4), (float)(ty + 10) }, 20, 1, (rl::RLColor){ 230, 232, 238, 255 });
    } else {
        rl::draw_text("dt_us", tx + 4, ty + 10, 20, (rl::RLColor){ 230, 232, 238, 255 });
    }
    tx += 64;
    if (!self.dt_edit) { self.set_dt_buf_from_us(); }
    if (rg::text_box((rl::RLRectangle){ (float)tx, (float)ty, 100, (float)bh }, (ZString)&self.dt_buf[0], 15, self.dt_edit)) {
        if (!self.dt_edit && self.param_edit_node == 0) { self.dt_edit = true; }
    }
    tx += 100 + gap;
    rl::begin_scissor_mode(tx, ty, sw - tx - 8, bh);
    self.ui_text((float)tx, (float)(ty + 10), (ZString)&self.status[0], 20, (rl::RLColor){ 235, 238, 242, 255 });
    rl::end_scissor_mode();

    // right sidebar: inspector on top, status under it
    int x0 = sw - panel_w;
    int avail_h = sh - tb_h;
    int status_h = self.calc_status_h(sh);
    int insp_h = avail_h - status_h;
    if (insp_h < 160) { insp_h = 160; }
    int stat_y = tb_h + insp_h;

    // inspector panel (scrollable)
    rg::panel((rl::RLRectangle){ (float)x0, (float)tb_h, (float)panel_w, (float)insp_h }, "Inspector");
    int view_top = tb_h + 34;
    int view_h = insp_h - 34;
    if (view_h < 10) view_h = 10;
    int ix = x0 + 12;
    int iy = tb_h + 40 - self.inspector_scroll;
    rl::begin_scissor_mode(x0, view_top, panel_w, view_h);
    self.ui_clip_active = true;
    self.ui_clip_left = x0;
    self.ui_clip_right = x0 + panel_w;
    self.ui_clip_top = view_top;
    self.ui_clip_bottom = tb_h + insp_h;
    if (self.selected == 0) {
        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 28 }, "No node selected."); iy += 34;
        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 24 }, "RMB: add node"); iy += 28;
        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 24 }, "Drag output->input: connect"); iy += 28;
        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 24 }, "Del: delete selected node/link"); iy += 28;
        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 24 }, "Ctrl+Z/Y: undo/redo  Ctrl+D: duplicate"); iy += 28;
        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 24 }, "R: redraw  Home: center  F: fit selection"); iy += 34;

        rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 24 }, "VM channels:"); iy += 26;
        if (self.vm_ready) {
            void* prog = (void*)self.vm_prog_buf.ptr;
            rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 22 }, string::tformat_zstr("slots=%d state_words=%d", (int)ccvm_program_slot_count(prog), (int)ccvm_program_state_words(prog))); iy += 24;
            for (usz i = 0; i < (usz)self.dbg.input_count; i++) {
                bridge::BuildIoInfo* ii = &self.dbg.inputs[i];
                rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 22 }, string::tformat_zstr("in    '%s'  slot=%d  %s", (ZString)&ii.name[0], (int)ii.slot, vm_type_name(ii.type)));
                iy += 24;
            }
            for (usz i = 0; i < (usz)self.dbg.output_count; i++) {
                bridge::BuildIoInfo* oi = &self.dbg.outputs[i];
                rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 22 }, string::tformat_zstr("out   '%s'  slot=%d  %s", (ZString)&oi.name[0], (int)oi.slot, vm_type_name(oi.type)));
                iy += 24;
            }
            for (usz i = 0; i < (usz)self.dbg.node_count; i++) {
                bridge::BuildNodeInfo* di = &self.dbg.nodes[i];
                if (di.tag == 0) continue;
                int gi = self.g.find_node_idx(di.tag);
                if (gi < 0) continue;
                graph::NodeKind gk = self.g.nodes.get((sz)gi).kind;
                if (gk != graph::NodeKind.NK_CONST && gk != graph::NodeKind.NK_CONST_I32) continue;
                rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 22 }, string::tformat_zstr("const '%s'  slot=%d  %s", (ZString)&di.name[0], (int)di.slot, vm_type_name(di.out_type)));
                iy += 24;
            }
        } else {
            rg::label((rl::RLRectangle){ (float)ix, (float)iy, (float)(panel_w - 24), 22 }, "(VM not compiled)"); iy += 24;
        }
    } else {
        int idx = self.g.find_node_idx(self.selected);
        if (idx >= 0) {
            Node* n = self.g.node_at((usz)idx);
            int cw = panel_w - 24;

            // ---- header (fixed rows) ----
            self.insp_text(ix, iy, cw, (ZString)n.label, rl::RAYWHITE); iy += 30;
            self.insp_text(ix, iy, cw, string::tformat_zstr("kind=%s", iojson::kind_name(n.kind)), (rl::RLColor){ 190, 195, 205, 255 }); iy += 24;
            self.insp_text(ix, iy, cw, self.out_inspector(n), (rl::RLColor){ 170, 235, 180, 255 }); iy += 24;

            NodeVmInfo vmi = self.node_vm_info(n.id);
            if (vmi.found) {
                self.insp_text(ix, iy, cw, string::tformat_zstr("slot=%d  type=%s", vmi.slot, vm_type_name(vmi.type)), (rl::RLColor){ 150, 190, 230, 255 });
                iy += 24;
                if (vmi.state_words > 0) {
                    self.insp_text(ix, iy, cw, string::tformat_zstr("state: base=%d  words=%d", (int)vmi.state_base, (int)vmi.state_words), (rl::RLColor){ 190, 195, 205, 255 });
                } else {
                    self.insp_text(ix, iy, cw, "state: none", (rl::RLColor){ 130, 135, 145, 255 });
                }
                iy += 24;
                if (n.kind == graph::NodeKind.NK_INPUT || n.kind == graph::NodeKind.NK_OUTPUT) {
                    self.insp_text(ix, iy, cw, string::tformat_zstr("channel: '%s'  slot=%d", vmi.name, vmi.slot), (rl::RLColor){ 190, 195, 205, 255 });
                } else if (n.kind == graph::NodeKind.NK_CONST || n.kind == graph::NodeKind.NK_CONST_I32 || n.kind == graph::NodeKind.NK_CONST_U32) {
                    self.insp_text(ix, iy, cw, string::tformat_zstr("const: '%s'  slot=%d", vmi.name, vmi.slot), (rl::RLColor){ 190, 195, 205, 255 });
                } else {
                    self.insp_text(ix, iy, cw, "channel: -", (rl::RLColor){ 130, 135, 145, 255 });
                }
                iy += 24;
            } else {
                self.insp_text(ix, iy, cw, "slot=-  type=-", (rl::RLColor){ 150, 190, 230, 255 }); iy += 24;
                self.insp_text(ix, iy, cw, "state: none", (rl::RLColor){ 130, 135, 145, 255 }); iy += 24;
                self.insp_text(ix, iy, cw, "channel: -", (rl::RLColor){ 130, 135, 145, 255 }); iy += 24;
            }

            self.insp_sep(ix, iy, cw); iy += 8;

            // ---- params (fixed param0/param1/param2 rows) ----
            ZString p0name = "param0";
            ZString p1name = "param1";
            ZString p2name = "param2";
            bool show_p0 = false;
            bool show_p1 = false;
            bool show_p2 = false;
            switch (n.kind) {
                case graph::NodeKind.NK_CONST: p0name = "value"; show_p0 = true;
                case graph::NodeKind.NK_CONST_I32: p0name = "value (i32)"; show_p0 = true;
                case graph::NodeKind.NK_CONST_U32: p0name = "value (u32)"; show_p0 = true;
                case graph::NodeKind.NK_INPUT: p0name = "value"; show_p0 = true;
                case graph::NodeKind.NK_SCALE: p0name = "factor"; show_p0 = true;
                case graph::NodeKind.NK_HYST: p0name = "upper"; p1name = "lower"; show_p0 = true; show_p1 = true;
                case graph::NodeKind.NK_DELAY_ON: p0name = "delay_us"; show_p0 = true;
                case graph::NodeKind.NK_DELAY_OFF: p0name = "delay_us"; show_p0 = true;
                case graph::NodeKind.NK_LPF: p0name = "tau_us"; show_p0 = true;
                case graph::NodeKind.NK_CHANGED: p0name = "threshold"; p1name = "time_on_us"; show_p0 = true; show_p1 = true;
                case graph::NodeKind.NK_FLASH: p0name = "on_us"; p1name = "off_us"; show_p0 = true; show_p1 = true;
                case graph::NodeKind.NK_PULSE: p0name = "on_us"; p1name = "off_us"; p2name = "count"; show_p0 = true; show_p1 = true; show_p2 = true;
                case graph::NodeKind.NK_SLEW: p0name = "up_per_ms"; p1name = "down_per_ms"; show_p0 = true; show_p1 = true;
                default: break;
            }

            int p_gap = 6;
            int p_label_w = 160;
            if (panel_w < 460) { p_label_w = 130; }
            if (show_p0) { self.draw_param_row(n, 0, p0name, ix, iy, p_label_w, cw); }
            else { self.insp_text(ix, iy + 4, cw, "param0: -", (rl::RLColor){ 120, 125, 135, 255 }); }
            iy += 34;

            if (show_p1) { self.draw_param_row(n, 1, p1name, ix, iy, p_label_w, cw); }
            else { self.insp_text(ix, iy + 4, cw, "param1: -", (rl::RLColor){ 120, 125, 135, 255 }); }
            iy += 34;

            if (show_p2) { self.draw_param_row(n, 2, p2name, ix, iy, p_label_w, cw); }
            else { self.insp_text(ix, iy + 4, cw, "param2: -", (rl::RLColor){ 120, 125, 135, 255 }); }
            iy += 34;

            // flags/modes row (fixed)
            if (n.kind == graph::NodeKind.NK_INPUT || n.kind == graph::NodeKind.NK_CONST) {
                ZString tname = vm_type_name(n.vtype);
                ZString lbl = string::tformat_zstr("type: %s (click to cycle)", tname);
                if (self.ui_button((rl::RLRectangle){ (float)ix, (float)iy, (float)cw, 30 }, lbl)) {
                    self.edit_begin();
                    ushort nv = 0;
                    if (n.vtype == VT_FX) { nv = VT_FX8; }
                    else if (n.vtype == VT_FX8) { nv = VT_FX24; }
                    else if (n.vtype == VT_FX24) { nv = VT_I32; }
                    else if (n.vtype == VT_I32) { nv = VT_U32; }
                    else { nv = VT_FX; }
                    n.vtype = nv;
                    self.graph_changed();
                }
            } else if (n.kind == graph::NodeKind.NK_HYST) {
                ZString pl = n.flags != 0 ? "Polarity: High" : "Polarity: Low";
                if (self.ui_button((rl::RLRectangle){ (float)ix, (float)iy, (float)cw, 30 }, pl)) { self.edit_begin(); n.flags = n.flags != 0 ? 0 : 1; self.graph_changed(); }
            } else if (n.kind == graph::NodeKind.NK_PULSE) {
                int hbw = (cw - p_gap) / 2;
                ZString el = ((n.flags & 2) != 0) ? "Edge: Rising" : "Edge: Falling";
                if (self.ui_button((rl::RLRectangle){ (float)ix, (float)iy, (float)hbw, 30 }, el)) { self.edit_begin(); n.flags ^= 2; self.graph_changed(); }
                ZString retrig = ((n.flags & 1) != 0) ? "Retrigger: On" : "Retrigger: Off";
                if (self.ui_button((rl::RLRectangle){ (float)(ix + hbw + p_gap), (float)iy, (float)hbw, 30 }, retrig)) { self.edit_begin(); n.flags ^= 1; self.graph_changed(); }
            } else {
                self.insp_text(ix, iy + 4, cw, "flags: -", (rl::RLColor){ 120, 125, 135, 255 });
            }
            iy += 36;

            // state detail (fixed row)
            if (kind_is_stateful(n.kind) && self.vm_ready) {
                self.insp_text(ix, iy, cw, self.state_text(n).zstr_tcopy(), (rl::RLColor){ 190, 195, 205, 255 });
            } else {
                self.insp_text(ix, iy, cw, "state detail: -", (rl::RLColor){ 120, 125, 135, 255 });
            }
            iy += 26;

            self.insp_sep(ix, iy, cw); iy += 8;

            // Inputs (fixed 4 rows)
            self.insp_text(ix, iy, cw, "Inputs:", (rl::RLColor){ 180, 185, 195, 255 }); iy += 24;
            for (usz j = 0; j < 4; j++) {
                if (j < (usz)n.inputs.len()) {
                    graph::PortId pid = n.inputs.get((sz)j);
                    String pn = validate::port_name(&self.g, pid);
                    ZString ivs = self.input_port_text(n.id, pid);
                    graph::NodeId src = self.input_source(pid);
                    int sslot = src != 0 ? self.node_slot(src) : -1;
                    if (src != 0 && sslot >= 0) {
                        self.insp_text(ix, iy, cw, string::tformat_zstr("%s <- %s (slot %d) = %s", pn, self.node_label_by_id(src), sslot, ivs), (rl::RLColor){ 190, 195, 205, 255 });
                    } else {
                        self.insp_text(ix, iy, cw, string::tformat_zstr("%s <- (unconnected) = %s", pn, ivs), (rl::RLColor){ 190, 195, 205, 255 });
                    }
                } else {
                    self.insp_text(ix, iy, cw, "-", (rl::RLColor){ 90, 95, 105, 255 });
                }
                iy += 24;
            }

            // Outputs (fixed 1 row)
            self.insp_text(ix, iy, cw, "Outputs:", (rl::RLColor){ 180, 185, 195, 255 }); iy += 24;
            if (n.outputs.len() > 0) {
                graph::PortId pid = n.outputs.get(0);
                String pn = validate::port_name(&self.g, pid);
                ZString ovs = self.node_is_evaluated(n.id) ? self.format_value(n.id, self.node_value(n.id)) : "?";
                int oslot = self.node_slot(n.id);
                if (oslot >= 0) {
                    self.insp_text(ix, iy, cw, string::tformat_zstr("%s -> slot %d = %s", pn, oslot, ovs), (rl::RLColor){ 190, 195, 205, 255 });
                } else {
                    self.insp_text(ix, iy, cw, string::tformat_zstr("%s -> ? = %s", pn, ovs), (rl::RLColor){ 190, 195, 205, 255 });
                }
            } else {
                self.insp_text(ix, iy, cw, "-", (rl::RLColor){ 90, 95, 105, 255 });
            }
            iy += 24;

            // Table1D editor (only for table nodes; variable area below fixed sections)
            if (n.kind == graph::NodeKind.NK_TABLE1D) {
                int tc = n.table_count;
                if (tc < 0) { tc = 0; }
                if (tc > 8) { tc = 8; }
                self.insp_sep(ix, iy, cw); iy += 8;
                self.insp_text(ix, iy, cw, string::tformat_zstr("Table points: %d", tc), (rl::RLColor){ 180, 185, 195, 255 }); iy += 26;
                if (self.ui_button((rl::RLRectangle){ (float)ix, (float)iy, 70, 28 }, "pts-")) {
                    if (n.table_count > 2) { self.edit_begin(); n.table_count--; self.graph_changed(); }
                }
                if (self.ui_button((rl::RLRectangle){ (float)(ix + 76), (float)iy, 70, 28 }, "pts+")) {
                    if (n.table_count < 8) {
                        self.edit_begin();
                        int oldc = n.table_count;
                        int lx = oldc > 0 ? n.table_x[oldc - 1] : 0;
                        int ly = oldc > 0 ? n.table_y[oldc - 1] : 0;
                        n.table_x[oldc] = lx + FX_ONE;
                        n.table_y[oldc] = ly;
                        n.table_count++;
                        self.graph_changed();
                    }
                }
                iy += 34;
                int t_gap = 2;
                int t_btn_w = ((panel_w - 24) - 7 * t_gap) / 8;
                if (t_btn_w > 54) { t_btn_w = 54; }
                if (t_btn_w < 22) { t_btn_w = 22; }
                for (int k = 0; k < tc; k++) {
                    self.insp_text(ix, iy, cw, string::tformat_zstr("pt %d: x=%s y=%s", k, fx_to_zstr(n.table_x[k]), fx_to_zstr(n.table_y[k])), (rl::RLColor){ 190, 195, 205, 255 }); iy += 26;
                    int bx = ix;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "x-1")) { self.edit_begin(); n.table_x[k] -= FX_ONE; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "x+1")) { self.edit_begin(); n.table_x[k] += FX_ONE; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "x-.1")) { self.edit_begin(); n.table_x[k] -= FX_ONE / 10; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "x+.1")) { self.edit_begin(); n.table_x[k] += FX_ONE / 10; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "y-1")) { self.edit_begin(); n.table_y[k] -= FX_ONE; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "y+1")) { self.edit_begin(); n.table_y[k] += FX_ONE; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "y-.1")) { self.edit_begin(); n.table_y[k] -= FX_ONE / 10; self.graph_changed(); }
                    bx += t_btn_w + t_gap;
                    if (self.ui_button((rl::RLRectangle){ (float)bx, (float)iy, (float)t_btn_w, 26 }, "y+.1")) { self.edit_begin(); n.table_y[k] += FX_ONE / 10; self.graph_changed(); }
                    iy += 30;
                }
            }
        }
    }
    self.ui_clip_active = false;
    rl::end_scissor_mode();

    int content_h = (iy + self.inspector_scroll) - (tb_h + 40) + 12;
    self.inspector_content_h = content_h;
    int max_scroll = content_h - view_h;
    if (max_scroll < 0) max_scroll = 0;
    if (self.inspector_scroll > max_scroll) self.inspector_scroll = max_scroll;
    if (self.inspector_scroll < 0) self.inspector_scroll = 0;
    if (max_scroll > 0) {
        int sbx = sw - 12;
        int sby = view_top + 4;
        int sbh = view_h - 8;
        rl::RLRectangle track = { (float)sbx, (float)sby, 8.0f, (float)sbh };
        rl::draw_rectangle_rounded(track, 0.5f, 4, (rl::RLColor){ 34, 37, 44, 255 });
        int thumb_h = (int)((float)sbh * (float)view_h / (float)content_h);
        if (thumb_h < 28) thumb_h = 28;
        int travel = sbh - thumb_h;
        int thumb_y = sby + (travel > 0 ? (int)((float)travel * (float)self.inspector_scroll / (float)max_scroll) : 0);
        rl::RLColor thumb_c = (rl::RLColor){ 110, 120, 138, 255 };
        rl::RLVector2 mp = rl::get_mouse_position();
        if (rl::check_collision_point_rec(mp, track)) {
            thumb_c = (rl::RLColor){ 150, 163, 185, 255 };
            if (rl::is_mouse_button_down((rl::RLMouseButton)0)) {
                int rel = (int)mp.y - sby - thumb_h / 2;
                if (rel < 0) rel = 0;
                if (rel > travel) rel = travel;
                self.inspector_scroll = travel > 0 ? (int)((float)rel / (float)travel * (float)max_scroll + 0.5f) : 0;
                thumb_y = sby + rel;
            }
        }
        rl::draw_rectangle_rounded((rl::RLRectangle){ (float)(sbx + 2), (float)thumb_y, 4.0f, (float)thumb_h }, 0.5f, 4, thumb_c);
    }

    // status panel (under inspector, same width, scrollable like inspector)
    rg::panel((rl::RLRectangle){ (float)x0, (float)stat_y, (float)panel_w, (float)status_h }, "Status");
    int s_view_top = stat_y + 34;
    int s_view_h = status_h - 34;
    if (s_view_h < 10) { s_view_h = 10; }
    int sx = x0 + 12;
    int sy = stat_y + 40 - self.status_scroll;
    int scw = panel_w - 24;
    rl::begin_scissor_mode(x0, s_view_top, panel_w, s_view_h);
    self.ui_clip_active = true;
    self.ui_clip_left = x0;
    self.ui_clip_right = x0 + panel_w;
    self.ui_clip_top = s_view_top;
    self.ui_clip_bottom = stat_y + status_h;

    // fixed summary rows
    self.insp_text(sx, sy, scw, string::tformat_zstr("nodes: %d  links: %d  selected: %d", (int)self.g.nodes.len(), (int)self.g.links.len(), (int)self.selected), (rl::RLColor){ 190, 195, 205, 255 });
    sy += 24;
    if (self.vm_ready) {
        void* prog = (void*)self.vm_prog_buf.ptr;
        self.insp_text(sx, sy, scw, string::tformat_zstr("vm: %s  slots: %d  state_words: %d", self.eval_ran ? "ok" : "-", (int)ccvm_program_slot_count(prog), (int)ccvm_program_state_words(prog)), (rl::RLColor){ 170, 235, 180, 255 });
    } else {
        self.insp_text(sx, sy, scw, "vm: -  (not compiled)", (rl::RLColor){ 130, 135, 145, 255 });
    }
    sy += 24;

    if (self.scenario_loaded && self.scenario_row_count > 0) {
        self.insp_text(sx, sy, scw, string::tformat_zstr("scenario: row %d/%d", self.scenario_display_row(), self.scenario_row_count), (rl::RLColor){ 170, 235, 180, 255 });
    } else {
        self.insp_text(sx, sy, scw, "scenario: -", (rl::RLColor){ 120, 125, 135, 255 });
    }
    sy += 24;

    ZString bbstr = self.compile_path.len > 0
        ? string::tformat("bb: %s", self.compile_path).zstr_tcopy()
        : "bb: (not compiled)";
    self.insp_text(sx, sy, scw, bbstr, (rl::RLColor){ 170, 200, 220, 255 });
    sy += 24;

    if (self.last_error.len > 0) {
        self.insp_text(sx, sy, scw, string::tformat_zstr("error: %s", self.last_error), (rl::RLColor){ 255, 130, 130, 255 });
    } else {
        self.insp_text(sx, sy, scw, "error: -", (rl::RLColor){ 120, 125, 135, 255 });
    }
    sy += 24;

    self.insp_sep(sx, sy, scw);
    sy += 8;
    self.insp_text(sx, sy, scw, string::tformat_zstr("issues: %d", (int)self.validation_msgs.len()), (rl::RLColor){ 180, 185, 195, 255 });
    sy += 24;
    if (self.validation_msgs.len() == 0) {
        self.insp_text(sx, sy, scw, "-", (rl::RLColor){ 120, 125, 135, 255 });
        sy += 24;
    } else {
        for (usz i = 0; i < (usz)self.validation_msgs.len(); i++) {
            self.insp_text(sx, sy, scw, string::tformat_zstr("! %s", self.validation_msgs.get((sz)i)), (rl::RLColor){ 240, 190, 110, 255 });
            sy += 24;
        }
    }

    self.ui_clip_active = false;
    rl::end_scissor_mode();

    int status_content_h = (sy + self.status_scroll) - (stat_y + 40) + 8;
    self.status_content_h = status_content_h;
    int s_max_scroll = status_content_h - s_view_h;
    if (s_max_scroll < 0) { s_max_scroll = 0; }
    if (self.status_scroll > s_max_scroll) { self.status_scroll = s_max_scroll; }
    if (self.status_scroll < 0) { self.status_scroll = 0; }
    if (s_max_scroll > 0) {
        int sbx = sw - 12;
        int sby = s_view_top + 4;
        int sbh = s_view_h - 8;
        rl::RLRectangle track = { (float)sbx, (float)sby, 8.0f, (float)sbh };
        rl::draw_rectangle_rounded(track, 0.5f, 4, (rl::RLColor){ 34, 37, 44, 255 });
        int thumb_h = (int)((float)sbh * (float)s_view_h / (float)status_content_h);
        if (thumb_h < 24) { thumb_h = 24; }
        int travel = sbh - thumb_h;
        int thumb_y = sby + (travel > 0 ? (int)((float)travel * (float)self.status_scroll / (float)s_max_scroll) : 0);
        rl::RLColor thumb_c = (rl::RLColor){ 110, 120, 138, 255 };
        rl::RLVector2 mp = rl::get_mouse_position();
        if (rl::check_collision_point_rec(mp, track)) {
            thumb_c = (rl::RLColor){ 150, 163, 185, 255 };
            if (rl::is_mouse_button_down((rl::RLMouseButton)0)) {
                int rel = (int)mp.y - sby - thumb_h / 2;
                if (rel < 0) { rel = 0; }
                if (rel > travel) { rel = travel; }
                self.status_scroll = travel > 0 ? (int)((float)rel / (float)travel * (float)s_max_scroll + 0.5f) : 0;
                thumb_y = sby + rel;
            }
        }
        rl::draw_rectangle_rounded((rl::RLRectangle){ (float)(sbx + 2), (float)thumb_y, 4.0f, (float)thumb_h }, 0.5f, 4, thumb_c);
    }

    // resize dividers: vertical (canvas | sidebar) and horizontal (inspector | status)
    int split_x = sw - panel_w;
    rl::RLVector2 dm = rl::get_mouse_position();
    bool v_hover = dm.y >= (float)tb_h && dm.x >= (float)(split_x - 6) && dm.x <= (float)(split_x + 6);
    bool h_hover = dm.x >= (float)split_x && dm.y >= (float)(stat_y - 6) && dm.y <= (float)(stat_y + 6);
    rl::RLColor v_col = (v_hover || self.resizing_panel) ? (rl::RLColor){ 255, 210, 90, 255 } : (rl::RLColor){ 70, 74, 84, 255 };
    rl::RLColor h_col = (h_hover || self.resizing_status) ? (rl::RLColor){ 255, 210, 90, 255 } : (rl::RLColor){ 70, 74, 84, 255 };
    rl::draw_line(split_x, tb_h, split_x, sh, v_col);
    rl::draw_line(split_x, stat_y, sw, stat_y, h_col);
    if (v_hover || self.resizing_panel) {
        int gy = tb_h + (sh - tb_h) / 2;
        rl::draw_rectangle_rounded((rl::RLRectangle){ (float)(split_x - 2), (float)(gy - 30), 4.0f, 60.0f }, 1.0f, 4, v_col);
    }
    if (h_hover || self.resizing_status) {
        int gx = split_x + (sw - split_x) / 2;
        rl::draw_rectangle_rounded((rl::RLRectangle){ (float)(gx - 30), (float)(stat_y - 2), 60.0f, 4.0f }, 1.0f, 4, h_col);
    }

    // add-node menu
    if (self.menu_open) {
        int mx = (int)self.menu_x;
        int my = (int)self.menu_y;
        int item_h = menu_item_height(sh);
        int title_h = 32;
        int cols = MENU_COLS;
        int rows_per_col = ((int)MENU_ITEMS.len + cols - 1) / cols;
        int col_w = 156;
        int mnu_w = cols * col_w + 16;
        int mh = rows_per_col * item_h + title_h + 12;
        if (mx + mnu_w > sw) mx = sw - mnu_w;
        if (my + mh > sh) my = sh - mh;
        if (mx < 0) mx = 0;
        if (my < tb_h) my = tb_h;
        rg::panel((rl::RLRectangle){ (float)mx, (float)my, (float)mnu_w, (float)mh }, "Add node");
        for (int i = 0; i < (int)MENU_ITEMS.len; i++) {
            int col = i / rows_per_col;
            int row = i % rows_per_col;
            int bx = mx + 8 + col * col_w;
            int by = my + title_h + 6 + row * item_h;
            if (self.ui_button((rl::RLRectangle){ (float)bx, (float)by, (float)(col_w - 8), (float)(item_h - 4) }, (ZString)MENU_ITEMS[i].label)) {
                self.edit_begin();
                graph::NodeId nid = self.g.add_node(MENU_ITEMS[i].kind, MENU_ITEMS[i].node_label, self.menu_wx, self.menu_wy);
                self.selected = nid;
                self.graph_changed();
                self.menu_open = false;
            }
        }
    }

}

fn void Editor.draw_picker(&self, int sw, int sh) {
    // file picker modal (drawn last, on top)
    {
        rl::draw_rectangle(0, 0, sw, sh, (rl::RLColor){ 0, 0, 0, 160 });
        int pw = 860;
        int ph = 600;
        if (pw > sw - 40) pw = sw - 40;
        if (ph > sh - 60) ph = sh - 60;
        int px = (sw - pw) / 2;
        int py = (sh - ph) / 2;
        ZString ptitle = "Open graph";
        if (self.picker_mode == 2) { ptitle = "Save graph"; }
        else if (self.picker_mode == 3) { ptitle = "Open Scenario"; }
        else if (self.picker_mode == 4) { ptitle = "Compile to .bb"; }
        rg::panel((rl::RLRectangle){ (float)px, (float)py, (float)pw, (float)ph }, ptitle);

        // directory path row (editable)
        self.ui_text((float)(px + 12), (float)(py + 40), "dir:", 20, (rl::RLColor){ 230, 232, 238, 255 });
        if (rg::text_box((rl::RLRectangle){ (float)(px + 62), (float)(py + 36), (float)(pw - 62 - 12 - 68), 30 },
            (ZString)&self.picker_dir_buf[0], 511, self.picker_dir_edit)) {
            if (!self.picker_dir_edit) { self.picker_dir_edit = true; self.picker_name_edit = false; }
        }
        if (self.ui_button((rl::RLRectangle){ (float)(px + pw - 74), (float)(py + 36), 62, 30 }, "Go")) {
            self.picker_apply_dir_buf();
        }

        // reserved error line (keeps the list from shifting when an error appears)
        if (self.last_error.len > 0) {
            self.insp_text(px + 12, py + 68, pw - 24, string::tformat("error: %s", self.last_error).zstr_tcopy(), (rl::RLColor){ 255, 130, 130, 255 });
        }

        int list_top = py + 100;
        int list_h = ph - 100 - 108;
        int row_h = 30;
        if (list_h < row_h) list_h = row_h;
        int cols = 2;
        int rows_per_page = list_h / row_h;
        if (rows_per_page < 1) rows_per_page = 1;
        int per_page_items = rows_per_page * cols;
        int sb_w = 18;
        int list_w = pw - 24 - sb_w - 6;
        int col_w = list_w / cols;
        int item_count = (int)self.picker_entries.len();
        int total = item_count + 1; // + virtual ".." parent entry
        int max_start = total - per_page_items;
        if (max_start < 0) max_start = 0;
        if (self.picker_scroll < 0) self.picker_scroll = 0;
        if (self.picker_scroll > max_start) self.picker_scroll = max_start;

        // mouse wheel over list scrolls
        rl::RLVector2 mp = rl::get_mouse_position();
        bool in_list = mp.x >= (float)(px + 12) && mp.x <= (float)(px + 12 + list_w) && mp.y >= (float)list_top && mp.y <= (float)(list_top + list_h);
        if (in_list) {
            float wheel = rl::get_mouse_wheel_move();
            if (wheel != 0) {
                int delta = wheel > 0 ? -3 : 3;
                self.picker_scroll += delta;
                if (self.picker_scroll < 0) self.picker_scroll = 0;
                if (self.picker_scroll > max_start) self.picker_scroll = max_start;
            }
        }
        int start = self.picker_scroll;
        for (int i = 0; i < per_page_items && start + i < total; i++) {
            int vi = start + i;
            int col = i / rows_per_page;
            int row = i % rows_per_page;
            int ex = px + 12 + col * col_w;
            int ey = list_top + row * row_h;
            String nm;
            bool isd;
            if (vi == 0) {
                nm = "..";
                isd = true;
            } else {
                nm = self.picker_entries.get((sz)(vi - 1));
                isd = self.picker_is_dir.get((sz)(vi - 1));
            }
            if (self.ui_list_button((rl::RLRectangle){ (float)ex, (float)ey, (float)(col_w - 4), (float)(row_h - 4) }, nm, isd)) {
                if (vi == 0) {
                    self.picker_up();
                    return;
                } else if (isd) {
                    self.picker_navigate(nm);
                    return;
                } else {
                    self.picker_set_name(nm);
                    if (self.picker_mode != 2) self.picker_confirm();
                }
            }
        }

        // custom scrollbar
        if (max_start > 0) {
            int sbx = px + pw - 12 - sb_w;
            int sby = list_top;
            int sbh = list_h;
            rl::RLRectangle track = { (float)sbx, (float)sby, (float)sb_w, (float)sbh };
            rl::draw_rectangle_rounded(track, 0.5f, 6, (rl::RLColor){ 34, 37, 44, 255 });
            float vis_frac = (float)per_page_items / (float)total;
            int thumb_h = (int)((float)sbh * vis_frac);
            if (thumb_h < 28) thumb_h = 28;
            int travel = sbh - thumb_h;
            float tfrac = (float)self.picker_scroll / (float)max_start;
            int thumb_y = sby + (int)((float)travel * tfrac);
            rl::RLColor thumb_c = (rl::RLColor){ 110, 120, 138, 255 };
            if (rl::check_collision_point_rec(mp, track)) {
                thumb_c = (rl::RLColor){ 150, 163, 185, 255 };
                if (rl::is_mouse_button_down((rl::RLMouseButton)0)) {
                    int rel = (int)mp.y - sby - thumb_h / 2;
                    if (rel < 0) rel = 0;
                    if (rel > travel) rel = travel;
                    int ns = travel > 0 ? (int)((float)rel / (float)travel * (float)max_start + 0.5f) : 0;
                    self.picker_scroll = ns;
                    thumb_y = sby + rel;
                }
            }
            rl::draw_rectangle_rounded((rl::RLRectangle){ (float)(sbx + 3), (float)thumb_y, (float)(sb_w - 6), (float)thumb_h }, 0.5f, 6, thumb_c);
        }

        int fy = py + ph - 104;
        self.ui_text((float)(px + 12), (float)(fy + 6), string::tformat_zstr("%d items", item_count), 20, (rl::RLColor){ 170, 175, 185, 255 });
        rg::label((rl::RLRectangle){ (float)(px + 12), (float)(fy + 40), 80, 32 }, "name:");
        if (rg::text_box((rl::RLRectangle){ (float)(px + 90), (float)(fy + 40), (float)(pw - 290), 32 },
            (ZString)&self.picker_name[0], 255, self.picker_name_edit)) {
            if (!self.picker_name_edit) { self.picker_name_edit = true; self.picker_dir_edit = false; }
        }
        if (self.ui_button((rl::RLRectangle){ (float)(px + pw - 190), (float)(fy + 40), 100, 32 }, self.picker_mode == 2 ? "Save" : (self.picker_mode == 4 ? "Compile" : "Open"))) { self.picker_confirm(); }
        if (self.ui_button((rl::RLRectangle){ (float)(px + pw - 84), (float)(fy + 40), 72, 32 }, "Close")) { self.picker_open = false; }
    }
}

fn int Editor.calc_status_h(&self, int sh) {
    int avail_h = sh - EDITOR_TOP_H;
    int status_h = self.status_h > 0 ? self.status_h : EDITOR_STATUS_DEFAULT_H;
    if (status_h > avail_h - 160) { status_h = avail_h - 160; }
    if (status_h < 90) { status_h = 90; }
    if (status_h < 0) { status_h = 0; }
    return status_h;
}

fn void Editor.update(&self) {
    rl::RLVector2 m = rl::get_mouse_position();
    rl::RLVector2 mw = self.sw(m.x, m.y);
    // Track mouse press origin so button clicks require press+release on the same control.
    if (rl::is_mouse_button_pressed((rl::RLMouseButton)0)) {
        self.mouse_press_active = true;
        self.mouse_press_x = m.x;
        self.mouse_press_y = m.y;
    } else if (!rl::is_mouse_button_released((rl::RLMouseButton)0) && !rl::is_mouse_button_down((rl::RLMouseButton)0)) {
        self.mouse_press_active = false;
    }
    self.tick_dt_us = self.dt_us;

    if (self.picker_open) {
        if (rl::is_key_pressed((rl::RLKeyboardKey)27)) {
            if (self.picker_dir_edit) {
                self.picker_dir_edit = false;
                self.picker_set_dir_buf(self.picker_dir);
            } else if (self.picker_name_edit) {
                self.picker_name_edit = false;
            } else {
                self.picker_open = false;
            }
            return;
        }
        if (rl::is_key_pressed((rl::RLKeyboardKey)257) || rl::is_key_pressed((rl::RLKeyboardKey)335)) {
            if (self.picker_dir_edit) {
                self.picker_apply_dir_buf();
            } else if (self.picker_name_edit) {
                self.picker_name_edit = false;
                self.picker_confirm();
            } else {
                self.picker_confirm();
            }
            return;
        }
        return;
    }
    if (self.dt_edit) {
        if (rl::is_key_pressed((rl::RLKeyboardKey)27)) {
            self.set_dt_buf_from_us();
            self.dt_edit = false;
        } else if (rl::is_key_pressed((rl::RLKeyboardKey)257) || rl::is_key_pressed((rl::RLKeyboardKey)335)) {
            ZString z = (ZString)&self.dt_buf[0];
            String str = z.str_view();
            if (try v = str.to_uint()) { self.dt_us = v; }
            else { self.dt_us = 0; }
            self.set_dt_buf_from_us();
            self.dt_edit = false;
        }
        return;
    }
    if (self.param_edit_node != 0) {
        if (rl::is_key_pressed((rl::RLKeyboardKey)27)) {
            self.param_edit_node = 0;
        } else if (rl::is_key_pressed((rl::RLKeyboardKey)257) || rl::is_key_pressed((rl::RLKeyboardKey)335)) {
            self.commit_param_edit();
        }
        return;
    }

    if (self.running) {
        // Display refresh is independent; run one full VM eval per frame with the dt field.
        self.vm_run_one_eval(true);
    }

    int sw = rl::get_screen_width();
    int sh = rl::get_screen_height();
    int tb_h = EDITOR_TOP_H;
    if (self.panel_w < 360) { self.panel_w = 360; }
    if (self.panel_w > sw - 300) { self.panel_w = sw - 300; }
    int panel_w = self.panel_w;
    bool over_top = m.y < (float)tb_h;
    bool over_inspector = m.x >= (float)(sw - panel_w);
    bool over_ui = over_top || over_inspector;

    int split_x = sw - panel_w;
    int status_h = self.calc_status_h(sh);
    int stat_y = sh - status_h;
    bool over_vdiv = (m.y >= (float)tb_h) && (m.x >= (float)(split_x - 6)) && (m.x <= (float)(split_x + 6));
    bool over_hdiv = (m.x >= (float)split_x) && (m.y >= (float)(stat_y - 6)) && (m.y <= (float)(stat_y + 6));
    if (self.resizing_panel) {
        self.panel_w = sw - (int)m.x;
        if (self.panel_w < 360) { self.panel_w = 360; }
        if (self.panel_w > sw - 300) { self.panel_w = sw - 300; }
        if (rl::is_mouse_button_released((rl::RLMouseButton)0)) { self.resizing_panel = false; }
        return;
    }
    if (self.resizing_status) {
        int nh = sh - (int)m.y;
        int max_h = sh - tb_h - 160;
        if (nh < 90) { nh = 90; }
        if (nh > max_h) { nh = max_h; }
        self.status_h = nh;
        if (rl::is_mouse_button_released((rl::RLMouseButton)0)) { self.resizing_status = false; }
        return;
    }
    if (over_vdiv && rl::is_mouse_button_pressed((rl::RLMouseButton)0)) {
        self.resizing_panel = true;
        return;
    }
    if (over_hdiv && rl::is_mouse_button_pressed((rl::RLMouseButton)0)) {
        self.resizing_status = true;
        return;
    }
    if (over_vdiv) { rl::set_mouse_cursor(rl::RLMouseCursor.RESIZE_EW); }
    else if (over_hdiv) { rl::set_mouse_cursor(rl::RLMouseCursor.RESIZE_NS); }
    else { rl::set_mouse_cursor(rl::RLMouseCursor.DEFAULT); }

    if (over_inspector && m.y < (float)stat_y) {
        float wheel = rl::get_mouse_wheel_move();
        if (wheel != 0) {
            int view_top = tb_h + 34;
            int view_h = stat_y - view_top;
            int max_scroll = self.inspector_content_h - view_h;
            if (max_scroll < 0) max_scroll = 0;
            self.inspector_scroll += wheel > 0 ? -56 : 56;
            if (self.inspector_scroll < 0) self.inspector_scroll = 0;
            if (self.inspector_scroll > max_scroll) self.inspector_scroll = max_scroll;
        }
    } else if (over_inspector) {
        float wheel = rl::get_mouse_wheel_move();
        if (wheel != 0) {
            int view_h = status_h - 34;
            int max_scroll = self.status_content_h - view_h;
            if (max_scroll < 0) max_scroll = 0;
            self.status_scroll += wheel > 0 ? -56 : 56;
            if (self.status_scroll < 0) self.status_scroll = 0;
            if (self.status_scroll > max_scroll) self.status_scroll = max_scroll;
        }
    }

    if (self.menu_open) {
        int mx = (int)self.menu_x; int my = (int)self.menu_y;
        int item_h = menu_item_height(sh);
        int title_h = 32;
        int cols = MENU_COLS;
        int rows_per_col = ((int)MENU_ITEMS.len + cols - 1) / cols;
        int col_w = 156;
        int mnu_w = cols * col_w + 16;
        int mh = rows_per_col * item_h + title_h + 12;
        if (mx + mnu_w > sw) mx = sw - mnu_w;
        if (my + mh > sh) my = sh - mh;
        if (mx < 0) mx = 0;
        if (my < tb_h) my = tb_h;
        bool over_menu = (m.x >= (float)mx && m.x <= (float)(mx+mnu_w) && m.y >= (float)my && m.y <= (float)(my+mh));
        if (rl::is_key_pressed((rl::RLKeyboardKey)27)) { self.menu_open = false; return; }
        if (rl::is_mouse_button_pressed((rl::RLMouseButton)0) && !over_menu) { self.menu_open = false; return; }
    }

    // right-click opens add menu (canvas only); also repositions an open menu
    if (!over_ui && rl::is_mouse_button_pressed((rl::RLMouseButton)1)) {
        self.menu_open = true; self.menu_x = m.x; self.menu_y = m.y; self.menu_wx = mw.x; self.menu_wy = mw.y;
        return;
    }

    if (!over_ui && !self.menu_open) {
        // pan
        if (rl::is_key_down((rl::RLKeyboardKey)32) && rl::is_mouse_button_pressed((rl::RLMouseButton)0)) {
            self.panning = true; self.pan_sx = m.x; self.pan_sy = m.y; self.pan_cam = self.cam;
        }
        if (rl::is_mouse_button_pressed((rl::RLMouseButton)2)) {
            self.panning = true; self.pan_sx = m.x; self.pan_sy = m.y; self.pan_cam = self.cam;
        }
        if (self.panning) {
            self.cam.x = self.pan_cam.x - (m.x - self.pan_sx) / self.cam.zoom;
            self.cam.y = self.pan_cam.y - (m.y - self.pan_sy) / self.cam.zoom;
            if (!rl::is_mouse_button_down((rl::RLMouseButton)2) && !(rl::is_key_down((rl::RLKeyboardKey)32) && rl::is_mouse_button_down((rl::RLMouseButton)0))) {
                self.panning = false;
            }
            return;
        }

        float wheel = rl::get_mouse_wheel_move();
        if (wheel != 0) {
            float wx = m.x / self.cam.zoom + self.cam.x;
            float wy = m.y / self.cam.zoom + self.cam.y;
            self.cam.zoom *= (wheel > 0) ? 1.1f : 0.9f;
            if (self.cam.zoom < 0.2f) self.cam.zoom = 0.2f;
            if (self.cam.zoom > 4.0f) self.cam.zoom = 4.0f;
            self.cam.x = wx - m.x / self.cam.zoom;
            self.cam.y = wy - m.y / self.cam.zoom;
        }

        // start link or select/drag
        if (rl::is_mouse_button_pressed((rl::RLMouseButton)0) && !rl::is_key_down((rl::RLKeyboardKey)32)) {
            float hit_r = EDITOR_PORT_HIT / self.cam.zoom;
            // output port hit (topmost node first)
            bool started_link = false;
            for (usz i = (usz)self.g.nodes.len(); i > 0; i--) {
                Node* n = self.g.node_at(i - 1);
                for (usz j = 0; j < (usz)n.outputs.len(); j++) {
                    float px = n.x + n.w;
                    float py = n.y + EDITOR_PORT_Y0 + (float)j * EDITOR_PORT_STEP;
                    float dx = mw.x - px; float dy = mw.y - py;
                    if (dx*dx + dy*dy < hit_r*hit_r) {
                        self.linking = true;
                        self.link_from_node = n.id;
                        self.link_from_port = n.outputs.get((sz)j);
                        started_link = true;
                        break;
                    }
                }
                if (started_link) break;
            }
            if (started_link) return;

            // node hit (topmost node first)
            for (usz i = (usz)self.g.nodes.len(); i > 0; i--) {
                Node* n = self.g.node_at(i - 1);
                if (mw.x >= n.x && mw.x <= n.x + n.w && mw.y >= n.y && mw.y <= n.y + n.h) {
                    self.selected = n.id;
                    self.inspector_scroll = 0;
                    self.dragging = true;
                    self.drag_moved = false;
                    self.drag_node = n.id;
                    self.drag_offx = mw.x - n.x;
                    self.drag_offy = mw.y - n.y;
                    self.selected_link = 0;
                    return;
                }
            }
            // link hit
            graph::LinkId lid = hit_link(self, m.x, m.y);
            if (lid != 0) {
                self.selected_link = lid;
                self.selected = 0;
                self.inspector_scroll = 0;
                return;
            }
            self.selected = 0;
            self.selected_link = 0;
        }

        if (self.dragging) {
            int idx = self.g.find_node_idx(self.drag_node);
            if (idx >= 0) {
                Node* n = self.g.node_at((usz)idx);
                float nx = mw.x - self.drag_offx;
                float ny = mw.y - self.drag_offy;
                if (nx != n.x || ny != n.y) {
                    if (!self.drag_moved) { self.edit_begin(); self.drag_moved = true; }
                    n.x = nx;
                    n.y = ny;
                }
            }
            if (rl::is_mouse_button_released((rl::RLMouseButton)0)) { self.dragging = false; self.drag_moved = false; }
        }

        if (self.linking && rl::is_mouse_button_released((rl::RLMouseButton)0)) {
            float hit_r = EDITOR_PORT_HIT / self.cam.zoom;
            bool added = false;
            for (usz i = (usz)self.g.nodes.len(); i > 0 && !added; i--) {
                Node* n = self.g.node_at(i - 1);
                if (n.id == self.link_from_node) continue;
                for (usz j = 0; j < (usz)n.inputs.len(); j++) {
                    float px = n.x;
                    float py = n.y + EDITOR_PORT_Y0 + (float)j * EDITOR_PORT_STEP;
                    float dx = mw.x - px; float dy = mw.y - py;
                    if (dx*dx + dy*dy < hit_r*hit_r) {
                        self.edit_begin();
                        graph::LinkId lid = self.g.add_link(self.link_from_node, self.link_from_port, n.id, n.inputs.get((sz)j));
                        if (lid != 0) added = true;
                        break;
                    }
                }
            }
            if (added) self.graph_changed();
            self.linking = false;
        }
    }

    // ---- keyboard shortcuts ----
    bool ctrl = rl::is_key_down((rl::RLKeyboardKey)341) || rl::is_key_down((rl::RLKeyboardKey)345);
    if (ctrl) {
        if (rl::is_key_pressed((rl::RLKeyboardKey)90)) { self.undo(); return; }
        if (rl::is_key_pressed((rl::RLKeyboardKey)89)) { self.redo(); return; }
        if (rl::is_key_pressed((rl::RLKeyboardKey)67)) { self.copy_selected(); return; }
        if (rl::is_key_pressed((rl::RLKeyboardKey)86)) {
            float pwx = mw.x;
            float pwy = mw.y;
            if (over_ui) {
                pwx = ((float)(sw - panel_w) * 0.5f) / self.cam.zoom + self.cam.x;
                pwy = ((float)tb_h + (float)(sh - tb_h) * 0.5f) / self.cam.zoom + self.cam.y;
            }
            self.edit_begin();
            self.paste_at(pwx, pwy);
            return;
        }
        if (rl::is_key_pressed((rl::RLKeyboardKey)68)) {
            if (self.selected != 0) {
                int idx = self.g.find_node_idx(self.selected);
                if (idx >= 0) {
                    Node* n = self.g.node_at((usz)idx);
                    float nx = n.x + 40.0f;
                    float ny = n.y + 40.0f;
                    self.copy_selected();
                    self.edit_begin();
                    self.paste_at(nx, ny);
                }
            }
            return;
        }
    } else {
        if (rl::is_key_pressed((rl::RLKeyboardKey)67)) { // C compile
            self.picker_open_for(4);
        }
        if (rl::is_key_pressed((rl::RLKeyboardKey)86)) { self.run_once(); } // V reset + run one eval
        if (rl::is_key_pressed((rl::RLKeyboardKey)83)) { self.picker_open_for(2); } // S save
        if (rl::is_key_pressed((rl::RLKeyboardKey)76)) { self.picker_open_for(1); } // L load
        if (rl::is_key_pressed((rl::RLKeyboardKey)82)) { self.g.auto_layout(); self.center_view(); } // R redraw
        if (rl::is_key_pressed((rl::RLKeyboardKey)268)) { self.center_view(); } // Home
        if (rl::is_key_pressed((rl::RLKeyboardKey)70)) { self.focus_selected(); } // F focus selected
    }

    if (rl::is_key_pressed((rl::RLKeyboardKey)261) || rl::is_key_pressed((rl::RLKeyboardKey)259)) { // delete/backspace
        if (self.selected != 0) {
            self.edit_begin();
            self.g.remove_node(self.selected);
            self.selected = 0;
            self.graph_changed();
        } else if (self.selected_link != 0) {
            self.edit_begin();
            self.g.remove_link(self.selected_link);
            self.selected_link = 0;
            self.graph_changed();
        }
    }
    if (self.selected != 0) {
        int idx = self.g.find_node_idx(self.selected);
        if (idx >= 0) {
            Node* sn = self.g.node_at((usz)idx);
            int pstep = (param_type(sn, 0) == VT_FX) ? FX_ONE : 1;
            if (rl::is_key_pressed((rl::RLKeyboardKey)61) || rl::is_key_pressed((rl::RLKeyboardKey)334)) { self.adjust_param(sn, 0, pstep); } // =/KP+
            if (rl::is_key_pressed((rl::RLKeyboardKey)45) || rl::is_key_pressed((rl::RLKeyboardKey)333)) { self.adjust_param(sn, 0, -pstep); } // -/KP-
        }
    }
}
