module ccvmtool;
import std::io;
import std::io::file;
import std::encoding::json;
import std::collections::object;
import std::collections::map;
import std::core::mem;
import ccvm_editor::graph;
import ccvm_editor::iojson;
import ccvm_editor::bridge;

fn void test_op_name() @test {
    assert(op_name(0) == "END");
    assert(op_name(4) == "ADD");
    assert(op_name(6) == "MUL");
    assert(op_name(23) == "NOT");
}

fn void test_type_name() @test {
    assert(type_name(0) == "fx");
    assert(type_name(1) == "i32");
    assert(type_name(3) == "bool");
}

fn void test_type_from_name() @test {
    assert(type_from_name("fx") == 0);
    assert(type_from_name("bool") == 3);
    assert(op_from_name("ADD") == 4);
}

fn void test_compile_and_decompile_roundtrip() @test {
    // Build via C builder
    void* b = ccvm_build_new();
    assert(b != null);
    uint in_a = ccvm_build_input(b, 10, 0);
    uint in_b = ccvm_build_input(b, 11, 0);
    uint sum = ccvm_build_op2(b, 4, in_a, in_b); // ADD
    ccvm_build_output(b, 20, 0, sum);
    bool ok = ccvm_build_emit_file(b, (ZString)"/tmp/ccvm_roundtrip.bb");
    assert(ok);
    ccvm_build_free(b);

    // Read back
    char[] data = file::load_temp("/tmp/ccvm_roundtrip.bb")!!;
    Header h = read_header(data);
    assert(h.magic == MAGIC);
    assert(h.version == VERSION);
    assert(h.input_count == 2);
    assert(h.output_count == 1);
    assert(h.slot_count == 3);
}

fn void test_compile_json_graph() @test {
    String json_graph = "{\"inputs\":[{\"id\":1,\"name\":\"a\",\"type\":\"fx\"}],\"nodes\":[{\"id\":\"c\",\"op\":\"CONST\",\"value\":2.0},{\"id\":\"m\",\"op\":\"MUL\",\"a\":\"a\",\"b\":\"c\"}],\"outputs\":[{\"id\":2,\"name\":\"y\",\"type\":\"fx\",\"src\":\"m\"}]}";
    // write temp json
    {
        File f = file::open("/tmp/ccvm_graph.json", "wb")!!;
        f.write(json_graph)!!;
        f.close()!!;
    }

    // compile via CLI path logic by calling run_compile-like flow manually
    void* b = ccvm_build_new();
    assert(b != null);
    Object* root = json::tparse(json_graph)!!;

    HashMap{String, uint} refs;
    refs.init(mem);
    defer refs.free();

    Object* inputs = root.get("inputs")!!;
    foreach (item : inputs.array) {
        Object* obj = item;
        uint id = (uint)(obj.get_int("id") ?? 0);
        String type_s = obj.get_string("type") ?? "fx";
        String name = obj.get_string("name") ?? "";
        uint node = ccvm_build_input(b, id, type_from_name(type_s));
        if (name.len > 0) refs.set(name, node);
    }
    Object* nodes = root.get("nodes")!!;
    foreach (item : nodes.array) {
        Object* obj = item;
        String op_s = obj.get_string("op") ?? "";
        String name = obj.get_string("id") ?? "";
        uint r;
        if (op_s == "CONST") {
            double v = obj.get_float("value") ?? 0.0;
            r = ccvm_build_const_fx(b, (int)(v * 65536.0));
        } else {
            ushort op = op_from_name(op_s);
            uint a = lookup_ref(&refs, obj.get_string("a") ?? "");
            String bname = obj.get_string("b") ?? "";
            if (bname.len == 0) {
                r = ccvm_build_op1(b, op, a);
            } else {
                r = ccvm_build_op2(b, op, a, lookup_ref(&refs, bname));
            }
        }
        if (name.len > 0) refs.set(name, r);
    }
    Object* outs = root.get("outputs")!!;
    foreach (item : outs.array) {
        Object* obj = item;
        uint id = (uint)(obj.get_int("id") ?? 0);
        String type_s = obj.get_string("type") ?? "fx";
        String src = obj.get_string("src") ?? "";
        ccvm_build_output(b, id, type_from_name(type_s), lookup_ref(&refs, src));
    }
    assert(ccvm_build_emit_file(b, (ZString)"/tmp/ccvm_graph.bb"));
    ccvm_build_free(b);

    char[] data = file::load_temp("/tmp/ccvm_graph.bb")!!;
    Header h = read_header(data);
    assert(h.magic == MAGIC);
    assert(h.input_count == 1);
    assert(h.output_count == 1);
}

fn void test_decompile_dot() @test {
    void* b = ccvm_build_new();
    assert(b != null);
    uint in_a = ccvm_build_input(b, 10, 0);
    uint in_b = ccvm_build_input(b, 11, 0);
    uint sum = ccvm_build_op2(b, 4, in_a, in_b);
    ccvm_build_output(b, 20, 0, sum);
    assert(ccvm_build_emit_file(b, (ZString)"/tmp/ccvm_dot.bb"));
    ccvm_build_free(b);

    char[] data = file::load_temp("/tmp/ccvm_dot.bb")!!;
    Header h = read_header(data);
    usz off = 24;
    Instr[] instrs = mem::new_array(Instr, h.instr_count);
    for (usz i = 0; i < h.instr_count; i++) instrs[i] = read_instr(data, off + i * 12);
    off = align4((uint)(off + (usz)h.instr_count * 12));
    uint[] consts_arr = mem::new_array(uint, h.const_count);
    for (usz i = 0; i < h.const_count; i++) consts_arr[i] = read_bits(data, off + i * 4);
    off = off + (usz)h.const_count * 4;
    IoDesc[] inputs = mem::new_array(IoDesc, h.input_count);
    for (usz i = 0; i < h.input_count; i++) inputs[i] = read_io(data, off + i * 8);
    off = align4((uint)(off + (usz)h.input_count * 8));
    IoDesc[] outputs = mem::new_array(IoDesc, h.output_count);
    for (usz i = 0; i < h.output_count; i++) outputs[i] = read_io(data, off + i * 8);

    String dot = build_dot(h, instrs, consts_arr, inputs, outputs, data);
    assert(dot.contains("digraph ccvm"));
    assert(dot.contains("IN id=10"));
    assert(dot.contains("OUT id=20"));
    assert(dot.contains("ADD"));
    assert(dot.contains("->"));

    mem::free(instrs);
    mem::free(consts_arr);
    mem::free(inputs);
    mem::free(outputs);
}

fn void test_compile_editor_graph_matches_bridge() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId in_n = g.add_node(graph::NodeKind.NK_INPUT, "a", 0, 0);
    graph::NodeId c_n = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    Node* na = g.node_at((usz)g.find_node_idx(in_n));
    Node* nc = g.node_at((usz)g.find_node_idx(c_n));
    Node* nd = g.node_at((usz)g.find_node_idx(add));
    Node* no = g.node_at((usz)g.find_node_idx(out));
    g.add_link(in_n, na.outputs.get(0), add, nd.inputs.get(0));
    g.add_link(c_n, nc.outputs.get(0), add, nd.inputs.get(1));
    g.add_link(add, nd.outputs.get(0), out, no.inputs.get(0));

    // expected .bb via the editor bridge directly
    void* exp_blob = null;
    usz exp_size = 0;
    assert(bridge::compile_graph_blob(&g, &exp_blob, &exp_size));

    // editor JSON -> ccvmtool compiler path
    String json = iojson::graph_to_json(&g);
    assert(compile_editor_graph_text(json, "/tmp/ccvm_tool_editor_check.bb"));
    char[] written = file::load_temp("/tmp/ccvm_tool_editor_check.bb")!!;
    assert((usz)written.len == exp_size);
    for (usz i = 0; i < exp_size; i++) {
        if (written[i] != ((char*)exp_blob)[i]) { assert(false); }
    }
    mem::free(json.ptr);
    mem::free(exp_blob);
    g.free();
}
