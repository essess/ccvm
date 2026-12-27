module ccvmtool;
import std::io;
import std::io::file;
import std::encoding::json;
import std::collections::object;
import std::collections::map;
import std::core::mem;

extern fn void* ccvm_build_new();
extern fn void  ccvm_build_free(void* b);
extern fn uint  ccvm_build_input(void* b, uint io_id, ushort type);
extern fn uint  ccvm_build_const_f32(void* b, float value);
extern fn uint  ccvm_build_op1(void* b, ushort op, uint a);
extern fn uint  ccvm_build_op2(void* b, ushort op, uint a, uint b_node);
extern fn uint  ccvm_build_scale(void* b, uint a, float factor, float offset);
extern fn void  ccvm_build_output(void* b, uint io_id, ushort type, uint src);
extern fn bool  ccvm_build_emit_file(void* b, ZString path);
extern fn ZString ccvm_build_error(void* b);
extern fn void ccvm_build_set_opt(void* b, int level);

struct CcvmEstimate { uint instr_count; float total_units; }
extern fn CcvmEstimate ccvm_build_estimate(char* blob, usz size);

fn ushort op_from_name(String name) {
    switch (name) {
        case "CONST": return 1;
        case "ADD": return 4;
        case "SUB": return 5;
        case "MUL": return 6;
        case "DIV": return 7;
        case "NEG": return 8;
        case "ABS": return 9;
        case "MIN": return 10;
        case "MAX": return 11;
        case "CLAMP": return 12;
        case "SCALE": return 13;
        case "CMP_EQ": return 14;
        case "CMP_NE": return 15;
        case "CMP_LT": return 16;
        case "CMP_LE": return 17;
        case "CMP_GT": return 18;
        case "CMP_GE": return 19;
        case "AND": return 20;
        case "OR": return 21;
        case "XOR": return 22;
        case "NOT": return 23;
        case "MUX": return 24;
        default: return 0;
    }
}

fn ushort type_from_name(String name) {
    switch (name) {
        case "f32": return 0;
        case "i32": return 1;
        case "u32": return 2;
        case "bool": return 3;
        default: return 0;
    }
}

fn uint lookup_ref(HashMap{String, uint}* m, String name) {
    uint? v = m.get(name);
    if (catch v) return ~(uint)0;
    return v;
}

fn void run_compile(String[] args) {
    if (args.len < 3) {
        io::eprintfn("compile: missing input json");
        return;
    }
    String in_path = args[2];
    String out_path = "out.bb";
    bool opt_set = false;
    int opt_level = 2;
    for (usz i = 3; i < args.len; i++) {
        if (args[i] == "-o" && i + 1 < args.len) {
            out_path = args[i + 1];
            i++;
        } else if (args[i] == "--opt" && i + 1 < args.len) {
            opt_level = args[i + 1].to_int() ?? 2;
            opt_set = true;
            i++;
        } else if (args[i] == "-O0") { opt_level = 0; opt_set = true; }
        else if (args[i] == "-O1") { opt_level = 1; opt_set = true; }
        else if (args[i] == "-O2") { opt_level = 2; opt_set = true; }
    }

    char[]? data_opt = file::load_temp(in_path);
    if (catch err = data_opt) {
        io::eprintfn("failed to read %s: %s", in_path, err);
        return;
    }
    char[] data = data_opt;

    Object*? root_opt = json::tparse((String)data);
    if (catch err = root_opt) {
        io::eprintfn("failed to parse json: %s", err);
        return;
    }
    Object* root = root_opt;

    /* JSON opt (overridden by cmdline) */
    int json_opt = -1;
    if (try v = root.get_int("opt")) {
        json_opt = (int)v;
    }
    if (json_opt >= 0 && opt_set && json_opt != opt_level) {
        io::eprintfn("warning: cmdline --opt/O%d overrides json opt=%d", opt_level, json_opt);
    }
    if (!opt_set && json_opt >= 0) {
        opt_level = json_opt;
    }

    void* b = ccvm_build_new();
    if (b == null) {
        io::eprintfn("failed to create builder");
        return;
    }
    ccvm_build_set_opt(b, opt_level);

    HashMap{String, uint} refs;
    refs.init(mem);
    defer refs.free();

    Object*? inputs_opt = root.get("inputs");
    if (try inputs = inputs_opt) {
        if (inputs.is_array()) {
            foreach (item : inputs.array) {
                Object* obj = item;
                uint id = (uint)(obj.get_int("id") ?? 0);
                String type_s = obj.get_string("type") ?? "f32";
                String name = obj.get_string("name") ?? "";
                uint node = ccvm_build_input(b, id, type_from_name(type_s));
                if (name.len > 0) refs.set(name, node);
            }
        }
    }

    Object*? nodes_opt = root.get("nodes");
    if (try nodes = nodes_opt) {
        if (nodes.is_array()) {
            foreach (item : nodes.array) {
                Object* obj = item;
                String op_s = obj.get_string("op") ?? "";
                String name = obj.get_string("id") ?? "";
                uint r;
                if (op_s == "CONST") {
                    double v = obj.get_float("value") ?? 0.0;
                    r = ccvm_build_const_f32(b, (float)v);
                } else if (op_s == "SCALE") {
                    /* out = a * factor + offset; both are constants, not node names */
                    String a_name = obj.get_string("a") ?? "";
                    double factor = obj.get_float("factor") ?? 1.0;
                    double offset = obj.get_float("offset") ?? 0.0;
                    r = ccvm_build_scale(b, lookup_ref(&refs, a_name), (float)factor, (float)offset);
                } else {
                    ushort op = op_from_name(op_s);
                    String a_name = obj.get_string("a") ?? "";
                    String b_name = obj.get_string("b") ?? "";
                    uint a = lookup_ref(&refs, a_name);
                    if (b_name.len == 0) {
                        r = ccvm_build_op1(b, op, a);
                    } else {
                        uint bb = lookup_ref(&refs, b_name);
                        r = ccvm_build_op2(b, op, a, bb);
                    }
                }
                if (name.len > 0) refs.set(name, r);
            }
        }
    }

    Object*? outs_opt = root.get("outputs");
    if (try outs = outs_opt) {
        if (outs.is_array()) {
            foreach (item : outs.array) {
                Object* obj = item;
                uint id = (uint)(obj.get_int("id") ?? 0);
                String type_s = obj.get_string("type") ?? "f32";
                String src = obj.get_string("src") ?? "";
                uint r = lookup_ref(&refs, src);
                ccvm_build_output(b, id, type_from_name(type_s), r);
            }
        }
    }

    if (!ccvm_build_emit_file(b, (ZString)out_path)) {
        ZString err = ccvm_build_error(b);
        io::eprintfn("emit failed: %s", err.str_view());
        ccvm_build_free(b);
        return;
    }
    ccvm_build_free(b);
    char[]? blob_opt = file::load_temp(out_path);
    if (try blob = blob_opt) {
        CcvmEstimate est = ccvm_build_estimate(&blob[0], blob.len);
        io::printfn("wrote %s (estimate: %d instrs, %.2f units)", out_path, est.instr_count, est.total_units);
    } else {
        io::printfn("wrote %s", out_path);
    }
}
