module ccvmtool;
import std::io;
import std::io::file;
import std::collections::list;
import std::core::dstring;

enum NodeKind : char {
    KIND_INPUT,
    KIND_CONST,
    KIND_OP,
    KIND_OUTPUT
}

struct GNode {
    NodeKind kind;
    String label;
    String detail;
    ushort slot;
    int rank;
}

struct GEdge {
    usz from;
    usz to;
}

fn bool is_slot_op(ushort op, int arg) {
    switch (op) {
        case 1: return false; // CONST a=const
        case 4:
        case 5:
        case 6:
        case 7:
        case 10:
        case 11:
        case 14:
        case 15:
        case 16:
        case 17:
        case 18:
        case 19:
        case 20:
        case 21:
        case 22:
            return arg == 0 || arg == 1;
        case 8:
        case 9:
        case 23:
            return arg == 0;
        case 12:
        case 24:
            return arg == 0 || arg == 1 || arg == 2;
        case 13:
            return arg == 0;
        default:
            return arg == 0 || arg == 1 || arg == 2;
    }
}

fn void run_dot(String[] args) {
    if (args.len < 3) {
        io::eprintfn("decompile --dot: missing file");
        return;
    }
    String path = args[2];
    String out_path = "";
    for (usz i = 3; i < args.len; i++) {
        if (args[i] == "-o" && i + 1 < args.len) out_path = args[i + 1];
    }

    char[]? data_opt = file::load_temp(path);
    if (catch err = data_opt) {
        io::eprintfn("failed to read %s: %s", path, err);
        return;
    }
    char[] data = data_opt;
    if (data.len < 24) {
        io::eprintfn("file too small");
        return;
    }
    Header h = read_header(data);
    if (h.magic != MAGIC || h.version != VERSION) {
        io::eprintfn("bad blob header");
        return;
    }

    usz off = 24;
    Instr[] instrs = mem::new_array(Instr, h.instr_count);
    for (usz i = 0; i < h.instr_count; i++) {
        instrs[i] = read_instr(data, off + i * 12);
    }
    off = align4((uint)(off + (usz)h.instr_count * 12));

    uint[] consts = mem::new_array(uint, h.const_count);
    for (usz i = 0; i < h.const_count; i++) {
        consts[i] = read_bits(data, off + i * 4);
    }
    off = off + (usz)h.const_count * 4;

    IoDesc[] inputs = mem::new_array(IoDesc, h.input_count);
    for (usz i = 0; i < h.input_count; i++) {
        inputs[i] = read_io(data, off + i * 8);
    }
    off = align4((uint)(off + (usz)h.input_count * 8));

    IoDesc[] outputs = mem::new_array(IoDesc, h.output_count);
    for (usz i = 0; i < h.output_count; i++) {
        outputs[i] = read_io(data, off + i * 8);
    }

    String dot = build_dot(h, instrs, consts, inputs, outputs, data);
    if (out_path.len > 0) {
        File f = file::open(out_path, "wb")!!;
        f.write(dot)!!;
        f.close()!!;
    } else {
        io::print(dot);
    }

    mem::free(instrs);
    mem::free(consts);
    mem::free(inputs);
    mem::free(outputs);
}

fn String build_dot(Header h, Instr[] instrs, uint[] consts, IoDesc[] inputs, IoDesc[] outputs, char[] raw) {
    List{GNode} nodes;
    nodes.init(mem);
    List{GEdge} edges;
    edges.init(mem);

    iptr[] slot_prod = mem::new_array(iptr, h.slot_count);
    for (usz i = 0; i < slot_prod.len; i++) slot_prod[i] = -1;

    foreach (i, inp : inputs) {
        GNode n;
        n.kind = KIND_INPUT;
        n.label = string::tformat("IN id=%d", inp.id);
        n.detail = string::tformat("slot %d %s", inp.slot, type_name(inp.type));
        n.slot = inp.slot;
        n.rank = 0;
        nodes.push(n);
        if ((usz)inp.slot < slot_prod.len) slot_prod[inp.slot] = (iptr)(nodes.len() - 1);
    }

    foreach (i, ins : instrs) {
        if (ins.op == 0) break;
        GNode n;
        n.kind = ins.op == 1 ? KIND_CONST : KIND_OP;
        if (ins.op == 1) {
            uint v = (ins.a < consts.len) ? consts[ins.a] : 0u;
            n.label = string::tformat("CONST 0x%08x", v);
            n.detail = string::tformat("slot %d", ins.dst);
        } else {
            n.label = op_name(ins.op);
            ushort sw = state_words_for_op(ins.op);
            if (sw > 0) {
                n.detail = string::tformat("dst=%d a=%d b=%d c=%d\nstate=%d words @%d", ins.dst, ins.a, ins.b, ins.c, sw, ins.a);
            } else {
                n.detail = string::tformat("dst=%d a=%d b=%d c=%d", ins.dst, ins.a, ins.b, ins.c);
            }
        }
        n.slot = ins.dst;
        n.rank = 1;
        nodes.push(n);
        usz my_idx = (usz)(nodes.len() - 1);

        if (is_slot_op(ins.op, 0) && ins.op != 1 && (usz)ins.a < slot_prod.len && slot_prod[ins.a] >= 0) {
            GEdge e; e.from = (usz)slot_prod[ins.a]; e.to = my_idx; edges.push(e);
        }
        if (is_slot_op(ins.op, 1) && ins.op != 1 && (usz)ins.b < slot_prod.len && slot_prod[ins.b] >= 0) {
            GEdge e; e.from = (usz)slot_prod[ins.b]; e.to = my_idx; edges.push(e);
        }
        if (is_slot_op(ins.op, 2) && ins.op != 1 && (usz)ins.c < slot_prod.len && slot_prod[ins.c] >= 0) {
            GEdge e; e.from = (usz)slot_prod[ins.c]; e.to = my_idx; edges.push(e);
        }
        if ((usz)ins.dst < slot_prod.len) slot_prod[ins.dst] = (iptr)my_idx;
    }

    foreach (i, out : outputs) {
        GNode n;
        n.kind = KIND_OUTPUT;
        n.label = string::tformat("OUT id=%d", out.id);
        n.detail = string::tformat("slot %d %s", out.slot, type_name(out.type));
        n.slot = out.slot;
        n.rank = 1;
        nodes.push(n);
        usz my_idx = (usz)(nodes.len() - 1);
        if ((usz)out.slot < slot_prod.len && slot_prod[out.slot] >= 0) {
            GEdge e; e.from = (usz)slot_prod[out.slot]; e.to = my_idx; edges.push(e);
        }
    }

    DString ds;
    ds.tinit();
    ds.appendf("digraph ccvm {\n");
    ds.appendf("  rankdir=LR;\n");
    CcvmEstimate est = ccvm_build_estimate(&raw[0], raw.len);
    ds.appendf("  graph [bgcolor=\"white\", fontname=\"monospace\", labelloc=\"t\", label=\"CCVM program (format v%d, %d slot words, %d state words, %d in / %d out mapped)\\nestimate: %d instrs, %d.%02d units\", splines=spline, nodesep=0.4, ranksep=0.8];\n", h.version, h.slot_count, h.state_words, h.input_count, h.output_count, est.instr_count, est.total_units / 100, est.total_units % 100);
    ds.appendf("  node [shape=box, style=\"rounded,filled\", fontname=\"monospace\", fontsize=11, color=\"#444444\", penwidth=1.0];\n");
    ds.appendf("  edge [color=\"#555555\", penwidth=1.0, arrowsize=0.8];\n");

    for (usz i = 0; i < (usz)nodes.len(); i++) {
        GNode n = nodes.get((sz)i);
        String fill = "#e5e7eb";
        if (n.kind == KIND_INPUT) fill = "#dbeafe";
        if (n.kind == KIND_OUTPUT) fill = "#dcfce7";
        if (n.kind == KIND_CONST) fill = "#fef9c3";
        ds.appendf("  n%d [label=\"%s\\n%s\", fillcolor=\"%s\"];\n", i, n.label, n.detail, fill);
    }

    foreach (e : edges.array_view()) {
        ds.appendf("  n%d -> n%d;\n", e.from, e.to);
    }

    ds.appendf("}\n");

    mem::free(slot_prod);
    nodes.free();
    edges.free();
    return ds.str_view();
}
