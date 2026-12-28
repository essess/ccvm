module editor_test;
import ccvm_editor::graph;
import ccvm_editor::iojson;
import ccvm_editor::bridge;
import ccvm_editor::validate;
import std::collections::list;
import std::core::string;
import std::io::path;

extern fn bool ccvm_program_load(void* blob, uint size, void* out);
extern fn uint ccvm_program_slot_count(void* p);
extern fn uint ccvm_program_state_words(void* p);
extern fn uint ccvm_program_output_count(void* p);
extern fn int ccvm_find_input(void* p, uint id);
extern fn void ccvm_init(void* vm, void* program, void* slots, uint* state);
extern fn void ccvm_set_input(void* vm, uint idx, uint v);
extern fn uint ccvm_get_output(void* vm, uint idx);
extern fn uint ccvm_get_slot_bits(void* vm, uint slot);
extern fn uint ccvm_get_state_bits(void* vm, uint index);
extern fn void ccvm_eval(void* vm, uint dt_us);
extern fn bool ccvm_eval_begin(void* vm, uint dt_us);
extern fn int ccvm_eval_step(void* vm);

const int FX1 = 65536;
fn int fxi(int v) { return v * FX1; }
fn int fxm(int milli) { return (int)(((long)milli * FX1) / 1000); }

struct TestVm {
    void* prog;
    char[] prog_buf;
    char[] slot_buf;
    uint[] state_buf;
    char[] vm_buf;
}

fn bool testvm_load(TestVm* tv, void* blob, usz size) {
    tv.prog_buf = mem::new_array(char, 256);
    if (!ccvm_program_load(blob, (uint)size, (void*)tv.prog_buf.ptr)) return false;
    tv.prog = (void*)tv.prog_buf.ptr;
    uint sc = ccvm_program_slot_count(tv.prog);
    uint sw = ccvm_program_state_words(tv.prog);
    tv.slot_buf = mem::new_array(char, (sz)(sc * 4));
    tv.state_buf = mem::new_array(uint, (sz)sw);
    tv.vm_buf = mem::new_array(char, 128);
    ccvm_init((void*)tv.vm_buf.ptr, tv.prog, (void*)tv.slot_buf.ptr, tv.state_buf.ptr);
    return true;
}

fn void* testvm_vm(TestVm* tv) { return (void*)tv.vm_buf.ptr; }

fn void testvm_free(TestVm* tv) {
    if (tv.vm_buf.ptr != null) mem::free(tv.vm_buf);
    if (tv.state_buf.ptr != null) mem::free(tv.state_buf);
    if (tv.slot_buf.ptr != null) mem::free(tv.slot_buf);
    if (tv.prog_buf.ptr != null) mem::free(tv.prog_buf);
}

fn void link_in(graph::Graph* g, graph::NodeId src, graph::NodeId dst, int dst_in) {
    Node* ns = g.node_at((usz)g.find_node_idx(src));
    Node* nd = g.node_at((usz)g.find_node_idx(dst));
    g.add_link(src, ns.outputs.get(0), dst, nd.inputs.get((sz)dst_in));
}

fn void add_out(graph::Graph* g, graph::NodeId src, graph::NodeId[] outs, usz* oc) {
    graph::NodeId o = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    link_in(g, src, o, 0);
    outs[*oc] = o;
    *oc += 1;
}

fn void test_graph_add_and_link() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId b = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    assert(g.nodes.len() == 4);

    Node* na = g.node_at((usz)g.find_node_idx(a));
    Node* nb = g.node_at((usz)g.find_node_idx(b));
    Node* nadd = g.node_at((usz)g.find_node_idx(add));
    Node* nout = g.node_at((usz)g.find_node_idx(out));
    g.add_link(a, na.outputs.get(0), add, nadd.inputs.get(0));
    g.add_link(b, nb.outputs.get(0), add, nadd.inputs.get(1));
    g.add_link(add, nadd.outputs.get(0), out, nout.inputs.get(0));
    assert(g.links.len() == 3);
    g.free();
}

fn void test_add_link_rejects_self() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_ADD, "a", 0, 0);
    Node* na = g.node_at((usz)g.find_node_idx(a));
    assert(g.add_link(a, na.outputs.get(0), a, na.inputs.get(0)) == 0);
    assert(g.links.len() == 0);
    g.free();
}

fn void test_json_roundtrip() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_INPUT, "in", 10, 20);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 30, 40);
    Node* na = g.node_at((usz)g.find_node_idx(a));
    Node* no = g.node_at((usz)g.find_node_idx(out));
    g.add_link(a, na.outputs.get(0), out, no.inputs.get(0));

    bool ok = iojson::save_graph(&g, "/tmp/ccvm_editor_test.json");
    assert(ok);

    graph::Graph g2;
    g2.init(mem);
    ok = iojson::load_graph(&g2, "/tmp/ccvm_editor_test.json");
    assert(ok);
    assert(g2.nodes.len() == 2);
    assert(g2.links.len() == 1);
    g.free();
    g2.free();
}

fn void test_json_label_escaping() @test {
    graph::Graph g;
    g.init(mem);
    String weird = "a\"b\\c\tlabel";
    g.add_node(graph::NodeKind.NK_CONST, weird, 1, 2);

    String json = iojson::graph_to_json(&g);
    graph::Graph g2;
    g2.init(mem);
    assert(iojson::load_graph_from_json(&g2, json));
    assert(g2.nodes.len() == 1);
    assert(g2.nodes.get(0).label == weird);
    mem::free(json.ptr);
    g.free();
    g2.free();
}

fn void test_json_remaps_ports_with_sparse_ids() @test {
    String json = "{\"nodes\":[{\"id\":10,\"kind\":\"input\",\"label\":\"in\",\"x\":0,\"y\":0,\"p0\":1,\"p1\":0,\"flags\":0},{\"id\":20,\"kind\":\"output\",\"label\":\"out\",\"x\":0,\"y\":0,\"p0\":0,\"p1\":0,\"flags\":0}],\"links\":[{\"from_node\":10,\"from_out\":0,\"to_node\":20,\"to_in\":0}]}";
    graph::Graph g;
    g.init(mem);
    assert(iojson::load_graph_from_json(&g, json));
    assert(g.nodes.len() == 2);
    assert(g.ports.len() == 2);
    assert(g.links.len() == 1);
    g.remove_node(10);
    assert(g.nodes.len() == 1);
    assert(g.nodes.get(0).id == 20);
    assert(g.ports.len() == 1);
    assert(g.ports.get(0).node == 20);
    assert(g.links.len() == 0);
    g.free();
}

fn void test_json_rejects_malformed() @test {
    graph::Graph g;
    g.init(mem);
    g.add_node(graph::NodeKind.NK_CONST, "keep", 0, 0);
    assert(!iojson::load_graph_from_json(&g, "[1,2,3]"));
    assert(g.nodes.len() == 1);
    assert(iojson::load_graph_from_json(&g, "{\"nodes\":[1,2,{\"id\":7,\"kind\":\"const\",\"label\":\"ok\",\"x\":0,\"y\":0,\"p0\":1,\"p1\":0,\"flags\":0}],\"links\":[3]}"));
    assert(g.nodes.len() == 1);
    assert(g.nodes.get(0).id == 7);
    assert(g.nodes.get(0).label == "ok");
    g.free();
}

fn void test_graph_label_is_copied() @test {
    graph::Graph g;
    g.init(mem);
    @pool() {
        String tmp = string::tformat("lbl_%d", 7);
        g.add_node(graph::NodeKind.NK_CONST, tmp, 0, 0);
    };
    assert(g.nodes.len() == 1);
    assert(g.nodes.get(0).label == "lbl_7");
    g.free();
}

fn void test_validate_missing_inputs() @test {
    graph::Graph g;
    g.init(mem);
    g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    List{String} msgs;
    msgs.init(mem);
    validate::validate_graph(&g, &msgs);
    assert(msgs.len() == 2);
    validate::clear_messages(&msgs);
    msgs.free();
    g.free();
}

fn void test_validate_detects_cycle_and_frees() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_ADD, "a", 0, 0);
    graph::NodeId b = g.add_node(graph::NodeKind.NK_ADD, "b", 0, 0);
    Node* na = g.node_at((usz)g.find_node_idx(a));
    Node* nb = g.node_at((usz)g.find_node_idx(b));
    g.add_link(a, na.outputs.get(0), b, nb.inputs.get(0));
    g.add_link(b, nb.outputs.get(0), a, na.inputs.get(0));

    List{String} msgs;
    msgs.init(mem);
    validate::validate_graph(&g, &msgs);
    assert(msgs.len() == 3); // 2 unconnected inputs + cycle
    bool has_cycle = false;
    for (usz i = 0; i < (usz)msgs.len(); i++) {
        if (msgs.get((sz)i) == "cycle detected in graph") has_cycle = true;
    }
    assert(has_cycle);
    validate::validate_graph(&g, &msgs); // frees previous messages
    validate::clear_messages(&msgs);
    msgs.free();
    g.free();
}

fn void test_compile_bridge() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    g.node_at((usz)g.find_node_idx(c)).param0 = fxi(2);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    link_in(&g, a, add, 0);
    link_in(&g, c, add, 1);
    link_in(&g, add, out, 0);
    bool ok = bridge::compile_graph(&g, "/tmp/ccvm_editor_test.bb");
    assert(ok);
    g.free();
}

fn void test_compile_cycle_fails() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_ADD, "a", 0, 0);
    graph::NodeId b = g.add_node(graph::NodeKind.NK_ADD, "b", 0, 0);
    Node* na = g.node_at((usz)g.find_node_idx(a));
    Node* nb = g.node_at((usz)g.find_node_idx(b));
    g.add_link(a, na.outputs.get(0), b, nb.inputs.get(0));
    g.add_link(b, nb.outputs.get(0), a, na.inputs.get(0));

    void* blob = null;
    usz size = 0;
    assert(!bridge::compile_graph_blob(&g, &blob, &size));
    ZString err = bridge::compile_error();
    assert(err[0] != 0);
    bridge::clear_compile_error();
    g.free();
}

fn void test_save_graph_error_returns_false() @test {
    graph::Graph g;
    g.init(mem);
    g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    bool ok = iojson::save_graph(&g, "/nonexistent_ccvm_dir_xyz/graph.json");
    assert(!ok);
    g.free();
}

fn void test_input_to_output_passthrough() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId a = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    g.node_at((usz)g.find_node_idx(a)).param0 = fxm(4500);
    link_in(&g, a, out, 0);

    void* blob = null;
    usz size = 0;
    assert(bridge::compile_graph_blob(&g, &blob, &size));
    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    ccvm_set_input(testvm_vm(&tv), 0, (uint)fxm(4500));
    ccvm_eval(testvm_vm(&tv), 10000);
    assert(ccvm_get_output(testvm_vm(&tv), 0) == (uint)fxm(4500));
    testvm_free(&tv);
    mem::free(blob);
    g.free();
}

fn void test_scale_node_vm() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId sc = g.add_node(graph::NodeKind.NK_SCALE, "scale", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    g.node_at((usz)g.find_node_idx(c)).param0 = fxi(3);
    g.node_at((usz)g.find_node_idx(sc)).param0 = fxi(4);
    link_in(&g, c, sc, 0);
    link_in(&g, sc, out, 0);

    void* blob = null;
    usz size = 0;
    assert(bridge::compile_graph_blob(&g, &blob, &size));
    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    ccvm_eval(testvm_vm(&tv), 10000);
    assert(ccvm_get_output(testvm_vm(&tv), 0) == (uint)fxi(12));
    testvm_free(&tv);
    mem::free(blob);
    g.free();
}

fn void test_min_hold_vm() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId x = g.add_node(graph::NodeKind.NK_INPUT, "x", 0, 0);
    graph::NodeId rst = g.add_node(graph::NodeKind.NK_INPUT, "rst", 0, 0);
    graph::NodeId mh = g.add_node(graph::NodeKind.NK_MIN_HOLD, "mh", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    link_in(&g, x, mh, 0);
    link_in(&g, rst, mh, 1);
    link_in(&g, mh, out, 0);

    void* blob = null;
    usz size = 0;
    assert(bridge::compile_graph_blob(&g, &blob, &size));
    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    void* vm = testvm_vm(&tv);

    ccvm_set_input(vm, 0, (uint)fxi(5));
    ccvm_set_input(vm, 1, 0);
    ccvm_eval(vm, 10000);
    assert(ccvm_get_output(vm, 0) == (uint)fxi(5));

    ccvm_set_input(vm, 0, (uint)fxi(3));
    ccvm_eval(vm, 10000);
    assert(ccvm_get_output(vm, 0) == (uint)fxi(3));

    ccvm_set_input(vm, 0, (uint)fxi(8));
    ccvm_eval(vm, 10000);
    assert(ccvm_get_output(vm, 0) == (uint)fxi(3));

    testvm_free(&tv);
    mem::free(blob);
    g.free();
}

fn void test_builder_debug_info() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId in_n = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId edge = g.add_node(graph::NodeKind.NK_EDGE_RISE, "edge", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    link_in(&g, in_n, add, 0);
    link_in(&g, c, add, 1);
    link_in(&g, add, edge, 0);
    link_in(&g, edge, out, 0);

    void* blob = null;
    usz size = 0;
    bridge::BuildDebug dbg;
    assert(bridge::compile_graph_blob_debug(&g, &blob, &size, &dbg));
    assert(dbg.node_count == 3);
    // node creation order: c, add, edge -> pc 0,1,2
    assert(dbg.nodes[0].tag == c && dbg.nodes[0].pc == 0);
    assert(dbg.nodes[1].tag == add && dbg.nodes[1].pc == 1);
    assert(dbg.nodes[2].tag == edge && dbg.nodes[2].pc == 2);
    assert(dbg.input_count == 1);
    assert(dbg.inputs[0].tag == in_n);
    assert(((ZString)&dbg.inputs[0].name[0]).str_view() == "in");
    assert(dbg.output_count == 1);
    assert(dbg.outputs[0].tag == out);
    assert(dbg.outputs[0].slot == dbg.nodes[2].slot);
    assert(((ZString)&dbg.nodes[0].name[0]).str_view() == "c");
    assert(((ZString)&dbg.nodes[1].name[0]).str_view() == "add");
    assert(((ZString)&dbg.nodes[2].name[0]).str_view() == "edge");
    assert(((ZString)&dbg.outputs[0].name[0]).str_view() == "out");
    bridge::compile_debug_free(&dbg);
    mem::free(blob);
    g.free();
}

fn void test_vm_step_api_matches_eval() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId x = g.add_node(graph::NodeKind.NK_INPUT, "x", 0, 0);
    graph::NodeId c2 = g.add_node(graph::NodeKind.NK_CONST, "c2", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId hy = g.add_node(graph::NodeKind.NK_HYST, "hyst", 0, 0);
    graph::NodeId d_on = g.add_node(graph::NodeKind.NK_DELAY_ON, "delay_on", 0, 0);
    graph::NodeId lp = g.add_node(graph::NodeKind.NK_LPF, "lpf", 0, 0);
    graph::NodeId out_add = g.add_node(graph::NodeKind.NK_OUTPUT, "out_add", 0, 0);
    graph::NodeId out_hy = g.add_node(graph::NodeKind.NK_OUTPUT, "out_hy", 0, 0);
    graph::NodeId out_d = g.add_node(graph::NodeKind.NK_OUTPUT, "out_d", 0, 0);
    graph::NodeId out_lp = g.add_node(graph::NodeKind.NK_OUTPUT, "out_lp", 0, 0);

    g.node_at((usz)g.find_node_idx(c2)).param0 = fxi(2);
    g.node_at((usz)g.find_node_idx(x)).param0 = fxi(5);
    {
        Node* n = g.node_at((usz)g.find_node_idx(hy));
        n.param0 = fxi(6); n.param1 = fxi(3); n.flags = 1;
    }
    g.node_at((usz)g.find_node_idx(d_on)).param0 = 20000; // 20 ms
    g.node_at((usz)g.find_node_idx(lp)).param0 = 100000; // 100 ms

    link_in(&g, x, add, 0);
    link_in(&g, c2, add, 1);
    link_in(&g, add, hy, 0);
    link_in(&g, add, d_on, 0);
    link_in(&g, add, lp, 0);
    link_in(&g, add, out_add, 0);
    link_in(&g, hy, out_hy, 0);
    link_in(&g, d_on, out_d, 0);
    link_in(&g, lp, out_lp, 0);

    void* blob = null;
    usz size = 0;
    assert(bridge::compile_graph_blob(&g, &blob, &size));
    TestVm a;
    TestVm b;
    assert(testvm_load(&a, blob, size));
    assert(testvm_load(&b, blob, size));
    void* vma = testvm_vm(&a);
    void* vmb = testvm_vm(&b);
    uint sc = ccvm_program_slot_count(a.prog);
    uint sw = ccvm_program_state_words(a.prog);

    for (int ev = 0; ev < 4; ev++) {
        ccvm_set_input(vma, 0, (uint)fxi(5));
        ccvm_eval(vma, 10000);

        ccvm_set_input(vmb, 0, (uint)fxi(5));
        assert(ccvm_eval_begin(vmb, 10000));
        int r = 0;
        int steps = 0;
        while (true) {
            r = ccvm_eval_step(vmb);
            steps++;
            if (r != 0) break;
        }
        assert(r == 1);
        assert(steps > 1);

        for (uint i = 0; i < sc; i++) {
            assert(ccvm_get_slot_bits(vma, i) == ccvm_get_slot_bits(vmb, i));
        }
        for (uint i = 0; i < sw; i++) {
            assert(ccvm_get_state_bits(vma, i) == ccvm_get_state_bits(vmb, i));
        }
    }
    // after 2+ evals: add=7, hyst=1, delay_on=1, lpf approaches 7
    assert(ccvm_get_output(vmb, 0) == (uint)fxi(7));
    assert(ccvm_get_output(vmb, 1) == (uint)FX1);
    assert(ccvm_get_output(vmb, 2) == (uint)FX1);
    assert(ccvm_get_output(vmb, 3) > 0u && ccvm_get_output(vmb, 3) < (uint)fxi(7));

    testvm_free(&a);
    testvm_free(&b);
    mem::free(blob);
    g.free();
}

fn void test_i32_bit_table_pulse_vm() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId k7 = g.add_node(graph::NodeKind.NK_CONST_I32, "k7", 0, 0);
    graph::NodeId k3 = g.add_node(graph::NodeKind.NK_CONST_I32, "k3", 0, 0);
    graph::NodeId k0 = g.add_node(graph::NodeKind.NK_CONST_I32, "k0", 0, 0);
    graph::NodeId k5 = g.add_node(graph::NodeKind.NK_CONST_I32, "k5", 0, 0);
    graph::NodeId kf25 = g.add_node(graph::NodeKind.NK_CONST, "kf25", 0, 0);
    graph::NodeId kf15 = g.add_node(graph::NodeKind.NK_CONST, "kf15", 0, 0);
    graph::NodeId kone = g.add_node(graph::NodeKind.NK_CONST, "kone", 0, 0);
    g.node_at((usz)g.find_node_idx(k7)).param0 = 7;
    g.node_at((usz)g.find_node_idx(k3)).param0 = 3;
    g.node_at((usz)g.find_node_idx(k0)).param0 = 0;
    g.node_at((usz)g.find_node_idx(k5)).param0 = 5;
    g.node_at((usz)g.find_node_idx(kf25)).param0 = fxm(2500);
    g.node_at((usz)g.find_node_idx(kf15)).param0 = fxi(15);
    g.node_at((usz)g.find_node_idx(kone)).param0 = fxi(1);

    graph::NodeId[] outs = mem::new_array(graph::NodeId, 64);
    usz oc = 0;

    graph::NodeId add_i = g.add_node(graph::NodeKind.NK_ADD_I32, "add_i32", 0, 0);
    link_in(&g, k7, add_i, 0); link_in(&g, k3, add_i, 1); add_out(&g, add_i, outs, &oc);
    graph::NodeId sub_i = g.add_node(graph::NodeKind.NK_SUB_I32, "sub_i32", 0, 0);
    link_in(&g, k7, sub_i, 0); link_in(&g, k3, sub_i, 1); add_out(&g, sub_i, outs, &oc);
    graph::NodeId mul_i = g.add_node(graph::NodeKind.NK_MUL_I32, "mul_i32", 0, 0);
    link_in(&g, k7, mul_i, 0); link_in(&g, k3, mul_i, 1); add_out(&g, mul_i, outs, &oc);
    graph::NodeId div_i = g.add_node(graph::NodeKind.NK_DIV_I32, "div_i32", 0, 0);
    link_in(&g, k7, div_i, 0); link_in(&g, k3, div_i, 1); add_out(&g, div_i, outs, &oc);
    graph::NodeId mod_i = g.add_node(graph::NodeKind.NK_MOD_I32, "mod_i32", 0, 0);
    link_in(&g, k7, mod_i, 0); link_in(&g, k3, mod_i, 1); add_out(&g, mod_i, outs, &oc);
    graph::NodeId shl_n = g.add_node(graph::NodeKind.NK_SHL, "shl", 0, 0);
    link_in(&g, k7, shl_n, 0); link_in(&g, k3, shl_n, 1); add_out(&g, shl_n, outs, &oc);
    graph::NodeId shr_n = g.add_node(graph::NodeKind.NK_SHR, "shr", 0, 0);
    link_in(&g, k7, shr_n, 0); link_in(&g, k3, shr_n, 1); add_out(&g, shr_n, outs, &oc);
    graph::NodeId band = g.add_node(graph::NodeKind.NK_BIT_AND, "band", 0, 0);
    link_in(&g, k7, band, 0); link_in(&g, k3, band, 1); add_out(&g, band, outs, &oc);
    graph::NodeId bor = g.add_node(graph::NodeKind.NK_BIT_OR, "bor", 0, 0);
    link_in(&g, k7, bor, 0); link_in(&g, k3, bor, 1); add_out(&g, bor, outs, &oc);
    graph::NodeId bxor = g.add_node(graph::NodeKind.NK_BIT_XOR, "bxor", 0, 0);
    link_in(&g, k7, bxor, 0); link_in(&g, k3, bxor, 1); add_out(&g, bxor, outs, &oc);
    graph::NodeId bnot = g.add_node(graph::NodeKind.NK_BIT_NOT, "bnot", 0, 0);
    link_in(&g, k7, bnot, 0); add_out(&g, bnot, outs, &oc);
    graph::NodeId cl = g.add_node(graph::NodeKind.NK_CLAMP_I32, "clamp_i32", 0, 0);
    link_in(&g, k7, cl, 0); link_in(&g, k0, cl, 1); link_in(&g, k5, cl, 2); add_out(&g, cl, outs, &oc);
    graph::NodeId i2f = g.add_node(graph::NodeKind.NK_I32_TO_FX, "i2f", 0, 0);
    link_in(&g, k7, i2f, 0); add_out(&g, i2f, outs, &oc);
    graph::NodeId f2i = g.add_node(graph::NodeKind.NK_FX_TO_I32, "f2i", 0, 0);
    link_in(&g, kf25, f2i, 0); add_out(&g, f2i, outs, &oc);
    graph::NodeId clt = g.add_node(graph::NodeKind.NK_CMP_LT_I32, "clt_i32", 0, 0);
    link_in(&g, k3, clt, 0); link_in(&g, k7, clt, 1); add_out(&g, clt, outs, &oc);
    graph::NodeId ceq = g.add_node(graph::NodeKind.NK_CMP_EQ_I32, "ceq_i32", 0, 0);
    link_in(&g, k7, ceq, 0); link_in(&g, k7, ceq, 1); add_out(&g, ceq, outs, &oc);

    graph::NodeId feq = g.add_node(graph::NodeKind.NK_CMP_EQ, "feq", 0, 0);
    link_in(&g, k7, feq, 0); link_in(&g, kf25, feq, 1); add_out(&g, feq, outs, &oc);
    graph::NodeId fne = g.add_node(graph::NodeKind.NK_CMP_NE, "fne", 0, 0);
    link_in(&g, k7, fne, 0); link_in(&g, kf25, fne, 1); add_out(&g, fne, outs, &oc);
    graph::NodeId flt = g.add_node(graph::NodeKind.NK_CMP_LT, "flt", 0, 0);
    link_in(&g, kf25, flt, 0); link_in(&g, k7, flt, 1); add_out(&g, flt, outs, &oc);
    graph::NodeId fle = g.add_node(graph::NodeKind.NK_CMP_LE, "fle", 0, 0);
    link_in(&g, k7, fle, 0); link_in(&g, k7, fle, 1); add_out(&g, fle, outs, &oc);
    graph::NodeId fge = g.add_node(graph::NodeKind.NK_CMP_GE, "fge", 0, 0);
    link_in(&g, k7, fge, 0); link_in(&g, k7, fge, 1); add_out(&g, fge, outs, &oc);
    graph::NodeId fxor = g.add_node(graph::NodeKind.NK_XOR, "xor", 0, 0);
    link_in(&g, k7, fxor, 0); link_in(&g, kf25, fxor, 1); add_out(&g, fxor, outs, &oc);

    graph::NodeId tbl = g.add_node(graph::NodeKind.NK_TABLE1D, "table1d", 0, 0);
    {
        Node* nt = g.node_at((usz)g.find_node_idx(tbl));
        nt.table_count = 3;
        nt.table_x[0] = fxi(0);  nt.table_y[0] = fxi(0);
        nt.table_x[1] = fxi(10); nt.table_y[1] = fxi(100);
        nt.table_x[2] = fxi(20); nt.table_y[2] = fxi(150);
    }
    link_in(&g, kf15, tbl, 0); add_out(&g, tbl, outs, &oc);

    graph::NodeId pu = g.add_node(graph::NodeKind.NK_PULSE, "pulse", 0, 0);
    {
        Node* np = g.node_at((usz)g.find_node_idx(pu));
        np.param0 = 10000; np.param1 = 10000; np.param2 = 2; np.flags = 2;
    }
    link_in(&g, kone, pu, 0); add_out(&g, pu, outs, &oc);

    void* blob = null;
    usz size = 0;
    assert(bridge::compile_graph_blob(&g, &blob, &size));
    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    void* vm = testvm_vm(&tv);
    uint oc_vm = ccvm_program_output_count(tv.prog);
    assert(oc_vm == oc);

    for (int step = 0; step < 4; step++) {
        ccvm_eval(vm, 10000);
        if (step == 0) {
            assert(bitcast(ccvm_get_output(vm, 0), int) == 10);
            assert(bitcast(ccvm_get_output(vm, 1), int) == 4);
            assert(bitcast(ccvm_get_output(vm, 2), int) == 21);
            assert(bitcast(ccvm_get_output(vm, 3), int) == 2);
            assert(bitcast(ccvm_get_output(vm, 4), int) == 1);
            assert(bitcast(ccvm_get_output(vm, 5), int) == 56);
            assert(bitcast(ccvm_get_output(vm, 6), int) == 0);
            assert(bitcast(ccvm_get_output(vm, 7), int) == 3);
            assert(bitcast(ccvm_get_output(vm, 8), int) == 7);
            assert(bitcast(ccvm_get_output(vm, 9), int) == 4);
            assert(bitcast(ccvm_get_output(vm, 10), int) == -8);
            assert(bitcast(ccvm_get_output(vm, 11), int) == 5);
            assert(bitcast(ccvm_get_output(vm, 12), int) == fxi(7));
            assert(bitcast(ccvm_get_output(vm, 13), int) == 2);
            assert(bitcast(ccvm_get_output(vm, 14), int) == FX1);
            assert(bitcast(ccvm_get_output(vm, 15), int) == FX1);
            assert(bitcast(ccvm_get_output(vm, 16), int) == 0);
            assert(bitcast(ccvm_get_output(vm, 17), int) == FX1);
            assert(bitcast(ccvm_get_output(vm, 18), int) == FX1);
            assert(bitcast(ccvm_get_output(vm, 19), int) == FX1);
            assert(bitcast(ccvm_get_output(vm, 20), int) == FX1);
            assert(bitcast(ccvm_get_output(vm, 21), int) == 0);
            assert(bitcast(ccvm_get_output(vm, 22), int) == fxi(125));
        }
        if (step == 1) {
            assert(bitcast(ccvm_get_output(vm, 23), int) == FX1);
        }
        if (step == 3) {
            assert(bitcast(ccvm_get_output(vm, 23), int) == 0);
        }
    }

    testvm_free(&tv);
    mem::free(blob);
    mem::free(outs);
    g.free();
}

fn void test_json_table_and_p2_roundtrip() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId t = g.add_node(graph::NodeKind.NK_TABLE1D, "tbl", 0, 0);
    graph::NodeId pu = g.add_node(graph::NodeKind.NK_PULSE, "pulse", 0, 0);
    {
        Node* nt = g.node_at((usz)g.find_node_idx(t));
        nt.table_count = 3;
        nt.table_x[0] = fxi(-1); nt.table_y[0] = fxi(10);
        nt.table_x[1] = fxm(500); nt.table_y[1] = fxi(20);
        nt.table_x[2] = fxi(2);  nt.table_y[2] = fxi(30);
    }
    {
        Node* np = g.node_at((usz)g.find_node_idx(pu));
        np.param0 = 50000; np.param1 = 25000; np.param2 = 4; np.flags = 3;
    }
    String json = iojson::graph_to_json(&g);
    graph::Graph g2;
    g2.init(mem);
    assert(iojson::load_graph_from_json(&g2, json));
    int ti = g2.find_node_idx(t);
    int pi = g2.find_node_idx(pu);
    assert(ti >= 0 && pi >= 0);
    Node* t2 = g2.node_at((usz)ti);
    Node* p2 = g2.node_at((usz)pi);
    assert(t2.table_count == 3);
    assert(t2.table_x[0] == fxi(-1) && t2.table_y[0] == fxi(10));
    assert(t2.table_x[1] == fxm(500) && t2.table_y[1] == fxi(20));
    assert(t2.table_x[2] == fxi(2) && t2.table_y[2] == fxi(30));
    assert(p2.param0 == 50000 && p2.param1 == 25000 && p2.param2 == 4 && p2.flags == 3);
    mem::free(json.ptr);
    g.free();
    g2.free();
}

fn void test_examples_all_kinds() @test {
    path::PathList? list_opt = path::ls(mem, (path::Path)"examples", true, false, "*.json", false, true);
    if (catch err = list_opt) { assert(false); }
    path::PathList list = list_opt;
    assert((usz)list.len() == 49);

    for (usz i = 0; i < (usz)list.len(); i++) {
        String fname = list.get((sz)i);
        usz dot = fname.len;
        for (usz k = 0; k < fname.len; k++) {
            if (fname[k] == '.') { dot = k; break; }
        }
        String base = fname[:dot];

        graph::Graph g;
        g.init(mem);
        String full = string::tformat("examples/%s", fname);
        if (!iojson::load_graph(&g, full)) {
            io::printfn("example %s failed to load", fname);
            assert(false);
        }

        List{String} msgs;
        msgs.init(mem);
        validate::validate_graph(&g, &msgs);
        if (msgs.len() != 0) {
            io::printfn("example %s has validation issue: %s", fname, msgs.get(0));
            assert(false);
        }
        validate::clear_messages(&msgs);
        msgs.free();

        bool focus_found = false;
        for (usz j = 0; j < (usz)g.nodes.len(); j++) {
            Node* n = g.node_at(j);
            if (iojson::kind_name(n.kind) == base) focus_found = true;
        }
        if (!focus_found) {
            io::printfn("example %s does not contain its focus node", fname);
            assert(false);
        }

        void* blob = null;
        usz size = 0;
        bridge::BuildDebug dbg;
        if (!bridge::compile_graph_blob_debug(&g, &blob, &size, &dbg)) {
            io::printfn("example %s failed to compile", fname);
            assert(false);
        }
        assert(dbg.node_count > 0);

        TestVm tv;
        assert(testvm_load(&tv, blob, size));
        for (usz j = 0; j < (usz)g.nodes.len(); j++) {
            Node* n = g.node_at(j);
            if (n.kind != graph::NodeKind.NK_INPUT) continue;
            int ii = ccvm_find_input(tv.prog, (uint)n.id);
            assert(ii >= 0);
            ccvm_set_input(testvm_vm(&tv), (uint)ii, (uint)n.param0);
        }
        ccvm_eval(testvm_vm(&tv), 10000);
        uint oc = ccvm_program_output_count(tv.prog);
        assert(oc >= 1);
        for (uint k = 0; k < oc; k++) {
            (void)ccvm_get_output(testvm_vm(&tv), k);
        }

        bridge::compile_debug_free(&dbg);
        testvm_free(&tv);
        mem::free(blob);
        g.free();
    }

    for (usz i = 0; i < (usz)list.len(); i++) mem::free(list.get((sz)i).ptr);
    list.free();
}

fn void test_u32_nodes_vm() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId k40000 = g.add_node(graph::NodeKind.NK_CONST_U32, "k40000", 0, 0);
    graph::NodeId k10 = g.add_node(graph::NodeKind.NK_CONST_U32, "k10", 0, 0);
    graph::NodeId k720 = g.add_node(graph::NodeKind.NK_CONST_U32, "k720", 0, 0);
    graph::NodeId k65535 = g.add_node(graph::NodeKind.NK_CONST_U32, "k65535", 0, 0);
    graph::NodeId k0 = g.add_node(graph::NodeKind.NK_CONST_U32, "k0", 0, 0);
    graph::NodeId k4 = g.add_node(graph::NodeKind.NK_CONST_U32, "k4", 0, 0);
    graph::NodeId k30000 = g.add_node(graph::NodeKind.NK_CONST_U32, "k30000", 0, 0);
    graph::NodeId kf129 = g.add_node(graph::NodeKind.NK_CONST, "kf129", 0, 0);
    g.node_at((usz)g.find_node_idx(k40000)).param0 = 40000;
    g.node_at((usz)g.find_node_idx(k10)).param0 = 10;
    g.node_at((usz)g.find_node_idx(k720)).param0 = 720;
    g.node_at((usz)g.find_node_idx(k65535)).param0 = 65535;
    g.node_at((usz)g.find_node_idx(k0)).param0 = 0;
    g.node_at((usz)g.find_node_idx(k4)).param0 = 4;
    g.node_at((usz)g.find_node_idx(k30000)).param0 = 30000;
    g.node_at((usz)g.find_node_idx(kf129)).param0 = fxm(12900);

    graph::NodeId divn = g.add_node(graph::NodeKind.NK_DIV_U32, "div_u32", 0, 0);
    link_in(&g, k40000, divn, 0); link_in(&g, k10, divn, 1);
    graph::NodeId modn = g.add_node(graph::NodeKind.NK_MOD_U32, "mod_u32", 0, 0);
    link_in(&g, k40000, modn, 0); link_in(&g, k720, modn, 1);
    graph::NodeId shrn = g.add_node(graph::NodeKind.NK_SHR_U32, "shr_u32", 0, 0);
    link_in(&g, k65535, shrn, 0); link_in(&g, k4, shrn, 1);
    graph::NodeId bnot = g.add_node(graph::NodeKind.NK_BIT_NOT_U32, "bit_not_u32", 0, 0);
    link_in(&g, k0, bnot, 0);
    graph::NodeId clmp = g.add_node(graph::NodeKind.NK_CLAMP_U32, "clamp_u32", 0, 0);
    link_in(&g, k40000, clmp, 0); link_in(&g, k0, clmp, 1); link_in(&g, k30000, clmp, 2);
    graph::NodeId clt = g.add_node(graph::NodeKind.NK_CMP_LT_U32, "cmp_lt_u32", 0, 0);
    link_in(&g, k10, clt, 0); link_in(&g, k40000, clt, 1);
    graph::NodeId u2f = g.add_node(graph::NodeKind.NK_U32_TO_FX, "u32_to_fx", 0, 0);
    link_in(&g, k30000, u2f, 0);
    graph::NodeId f2u = g.add_node(graph::NodeKind.NK_FX_TO_U32, "fx_to_u32", 0, 0);
    link_in(&g, kf129, f2u, 0);

    graph::NodeId[] outs = mem::new_array(graph::NodeId, 16);
    usz oc = 0;
    add_out(&g, divn, outs, &oc);
    add_out(&g, modn, outs, &oc);
    add_out(&g, shrn, outs, &oc);
    add_out(&g, bnot, outs, &oc);
    add_out(&g, clmp, outs, &oc);
    add_out(&g, clt, outs, &oc);
    add_out(&g, u2f, outs, &oc);
    add_out(&g, f2u, outs, &oc);

    void* blob = null;
    usz size = 0;
    bridge::BuildDebug dbg;
    assert(bridge::compile_graph_blob_debug(&g, &blob, &size, &dbg));
    assert(dbg.output_count == 8);
    assert(dbg.outputs[0].type == 2); // u32
    assert(dbg.outputs[5].type == 3); // bool
    assert(dbg.outputs[6].type == 0); // f32
    bridge::compile_debug_free(&dbg);

    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    ccvm_eval(testvm_vm(&tv), 10000);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 0), uint) == 4000u);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 1), uint) == 400u);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 2), uint) == 4095u);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 3), uint) == 0xFFFFFFFFu);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 4), uint) == 30000u);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 5), int) == FX1);
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 6), int) == fxi(30000));
    assert(bitcast(ccvm_get_output(testvm_vm(&tv), 7), uint) == 12u);

    testvm_free(&tv);
    mem::free(outs);
    mem::free(blob);
    g.free();
}

fn void test_typeless_inference() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId i_i32 = g.add_node(graph::NodeKind.NK_INPUT, "i_i32", 0, 0);
    graph::NodeId i_u32 = g.add_node(graph::NodeKind.NK_INPUT, "i_u32", 0, 0);
    graph::NodeId k_i32 = g.add_node(graph::NodeKind.NK_CONST, "k_i32", 0, 0);
    graph::NodeId k_u32 = g.add_node(graph::NodeKind.NK_CONST, "k_u32", 0, 0);
    graph::NodeId k_u32b = g.add_node(graph::NodeKind.NK_CONST, "k_u32b", 0, 0);
    graph::NodeId k_zero = g.add_node(graph::NodeKind.NK_CONST, "k_zero", 0, 0);
    graph::NodeId k_five = g.add_node(graph::NodeKind.NK_CONST, "k_five", 0, 0);
    g.node_at((usz)g.find_node_idx(i_i32)).vtype = 1;
    g.node_at((usz)g.find_node_idx(i_i32)).param0 = 7;
    g.node_at((usz)g.find_node_idx(i_u32)).vtype = 2;
    g.node_at((usz)g.find_node_idx(i_u32)).param0 = 255;
    g.node_at((usz)g.find_node_idx(k_i32)).vtype = 1;
    g.node_at((usz)g.find_node_idx(k_i32)).param0 = 2;
    g.node_at((usz)g.find_node_idx(k_u32)).vtype = 2;
    g.node_at((usz)g.find_node_idx(k_u32)).param0 = 15;
    g.node_at((usz)g.find_node_idx(k_u32b)).vtype = 2;
    g.node_at((usz)g.find_node_idx(k_u32b)).param0 = 4;
    g.node_at((usz)g.find_node_idx(k_zero)).vtype = 1;
    g.node_at((usz)g.find_node_idx(k_zero)).param0 = 0;
    g.node_at((usz)g.find_node_idx(k_five)).vtype = 1;
    g.node_at((usz)g.find_node_idx(k_five)).param0 = 5;

    graph::NodeId add_mixed = g.add_node(graph::NodeKind.NK_ADD, "add_mixed", 0, 0);
    link_in(&g, i_i32, add_mixed, 0); link_in(&g, i_u32, add_mixed, 1);
    graph::NodeId div_i = g.add_node(graph::NodeKind.NK_DIV, "div_i32", 0, 0);
    link_in(&g, i_i32, div_i, 0); link_in(&g, k_i32, div_i, 1);
    graph::NodeId shr_u = g.add_node(graph::NodeKind.NK_SHR, "shr_u32", 0, 0);
    link_in(&g, i_u32, shr_u, 0); link_in(&g, k_u32b, shr_u, 1);
    graph::NodeId band_u = g.add_node(graph::NodeKind.NK_BIT_AND, "bit_and_u32", 0, 0);
    link_in(&g, i_u32, band_u, 0); link_in(&g, k_u32, band_u, 1);
    graph::NodeId clamp_i = g.add_node(graph::NodeKind.NK_CLAMP, "clamp_i32", 0, 0);
    link_in(&g, i_i32, clamp_i, 0); link_in(&g, k_zero, clamp_i, 1); link_in(&g, k_five, clamp_i, 2);
    graph::NodeId cmp_u = g.add_node(graph::NodeKind.NK_CMP_LT, "cmp_u32", 0, 0);
    link_in(&g, i_u32, cmp_u, 0); link_in(&g, k_u32, cmp_u, 1);
    graph::NodeId neg_i = g.add_node(graph::NodeKind.NK_NEG, "neg_i32", 0, 0);
    link_in(&g, i_i32, neg_i, 0);
    graph::NodeId abs_i = g.add_node(graph::NodeKind.NK_ABS, "abs_i32", 0, 0);
    link_in(&g, neg_i, abs_i, 0);
    graph::NodeId min_i = g.add_node(graph::NodeKind.NK_MIN, "min_i32", 0, 0);
    link_in(&g, i_i32, min_i, 0); link_in(&g, k_five, min_i, 1);
    graph::NodeId max_u = g.add_node(graph::NodeKind.NK_MAX, "max_u32", 0, 0);
    link_in(&g, i_u32, max_u, 0); link_in(&g, k_u32, max_u, 1);

    graph::NodeId[] outs = mem::new_array(graph::NodeId, 16);
    usz oc = 0;
    add_out(&g, add_mixed, outs, &oc);
    add_out(&g, div_i, outs, &oc);
    add_out(&g, shr_u, outs, &oc);
    add_out(&g, band_u, outs, &oc);
    add_out(&g, clamp_i, outs, &oc);
    add_out(&g, cmp_u, outs, &oc);
    add_out(&g, neg_i, outs, &oc);
    add_out(&g, abs_i, outs, &oc);
    add_out(&g, min_i, outs, &oc);
    add_out(&g, max_u, outs, &oc);

    void* blob = null;
    usz size = 0;
    bridge::BuildDebug dbg;
    assert(bridge::compile_graph_blob_debug(&g, &blob, &size, &dbg));
    assert(dbg.input_count == 2);
    assert(dbg.inputs[0].type == 1); // i32
    assert(dbg.inputs[1].type == 2); // u32
    assert(dbg.output_count == 10);
    assert(dbg.outputs[0].type == 0); // f32 (mixed)
    assert(dbg.outputs[1].type == 1); // i32
    assert(dbg.outputs[2].type == 2); // u32
    assert(dbg.outputs[3].type == 2); // u32
    assert(dbg.outputs[4].type == 1); // i32
    assert(dbg.outputs[5].type == 3); // bool
    assert(dbg.outputs[6].type == 1); // i32
    assert(dbg.outputs[7].type == 1); // i32
    assert(dbg.outputs[8].type == 1); // i32
    assert(dbg.outputs[9].type == 2); // u32
    bridge::compile_debug_free(&dbg);

    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    void* vm = testvm_vm(&tv);
    ccvm_set_input(vm, 0, bitcast((int)7, uint));
    ccvm_set_input(vm, 1, bitcast((int)255, uint));
    ccvm_eval(vm, 10000);

    assert(bitcast(ccvm_get_output(vm, 0), int) == fxi(262));
    assert(bitcast(ccvm_get_output(vm, 1), int) == 3);
    assert(bitcast(ccvm_get_output(vm, 2), uint) == 15u);
    assert(bitcast(ccvm_get_output(vm, 3), uint) == 15u);
    assert(bitcast(ccvm_get_output(vm, 4), int) == 5);
    assert(bitcast(ccvm_get_output(vm, 5), float) == 0.0f);
    assert(bitcast(ccvm_get_output(vm, 6), int) == -7);
    assert(bitcast(ccvm_get_output(vm, 7), int) == 7);
    assert(bitcast(ccvm_get_output(vm, 8), int) == 5);
    assert(bitcast(ccvm_get_output(vm, 9), uint) == 255u);

    testvm_free(&tv);
    mem::free(outs);
    mem::free(blob);
    g.free();
}

fn void test_editor_json_recompiles_identical() @test {
    graph::Graph g;
    g.init(mem);
    graph::NodeId in_n = g.add_node(graph::NodeKind.NK_INPUT, "pressure", 0, 0);
    graph::NodeId c_n = g.add_node(graph::NodeKind.NK_CONST, "gain", 0, 0);
    graph::NodeId mul = g.add_node(graph::NodeKind.NK_MUL, "scaled", 0, 0);
    graph::NodeId clamp_n = g.add_node(graph::NodeKind.NK_CLAMP, "clamped", 0, 0);
    graph::NodeId lo = g.add_node(graph::NodeKind.NK_CONST, "lo", 0, 0);
    graph::NodeId hi = g.add_node(graph::NodeKind.NK_CONST, "hi", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    g.node_at((usz)g.find_node_idx(in_n)).vtype = 5; g.node_at((usz)g.find_node_idx(in_n)).param0 = 30198989; // 1.8 FX24
    g.node_at((usz)g.find_node_idx(c_n)).vtype = 4; g.node_at((usz)g.find_node_idx(c_n)).param0 = 640;       // 2.5 FX8
    g.node_at((usz)g.find_node_idx(lo)).vtype = 0; g.node_at((usz)g.find_node_idx(lo)).param0 = fxi(0);
    g.node_at((usz)g.find_node_idx(hi)).vtype = 0; g.node_at((usz)g.find_node_idx(hi)).param0 = fxi(10);
    link_in(&g, in_n, mul, 0);
    link_in(&g, c_n, mul, 1);
    link_in(&g, mul, clamp_n, 0);
    link_in(&g, lo, clamp_n, 1);
    link_in(&g, hi, clamp_n, 2);
    link_in(&g, clamp_n, out, 0);

    void* blob1 = null;
    usz size1 = 0;
    assert(bridge::compile_graph_blob(&g, &blob1, &size1));
    String json = iojson::graph_to_json(&g);
    graph::Graph g2;
    g2.init(mem);
    assert(iojson::load_graph_from_json(&g2, json));
    void* blob2 = null;
    usz size2 = 0;
    assert(bridge::compile_graph_blob(&g2, &blob2, &size2));
    assert(size1 == size2);
    char* b1 = (char*)blob1;
    char* b2 = (char*)blob2;
    for (usz i = 0; i < size1; i++) {
        if (b1[i] != b2[i]) { assert(false); }
    }
    mem::free(json.ptr);
    mem::free(blob1);
    mem::free(blob2);
    g.free();
    g2.free();
}

fn void test_json_pretty_format() @test {
    graph::Graph g;
    g.init(mem);
    g.add_node(graph::NodeKind.NK_INPUT, "in", 10, 20);
    String json = iojson::graph_to_json(&g);
    String expected = "{\n    \"nodes\": [\n        {\n            \"id\": 1,\n            \"kind\": \"input\",\n            \"label\": \"in\",\n            \"x\": 10.000000,\n            \"y\": 20.000000,\n            \"p0\": 0,\n            \"p1\": 0,\n            \"p2\": 0,\n            \"flags\": 0,\n            \"vt\": 0\n        }\n    ],\n    \"links\": []\n}";
    assert(json == expected);
    graph::Graph g2;
    g2.init(mem);
    assert(iojson::load_graph_from_json(&g2, json));
    assert(g2.nodes.len() == 1);
    mem::free(json.ptr);
    g.free();
    g2.free();
}

fn void test_load_compiler_json() @test {
    String json = "{\"inputs\":[{\"id\":1,\"name\":\"throttle\",\"type\":\"fx\"}],\"nodes\":[{\"id\":\"c\",\"op\":\"CONST\",\"value\":2.0},{\"id\":\"add\",\"op\":\"ADD\",\"a\":\"throttle\",\"b\":\"c\"}],\"outputs\":[{\"id\":10,\"name\":\"torque_out\",\"type\":\"fx\",\"src\":\"add\"}]}";
    graph::Graph g;
    g.init(mem);
    assert(iojson::load_graph_from_json(&g, json));
    assert(g.nodes.len() == 4);
    assert(g.links.len() == 3);
    int iidx = g.find_node_idx(1);
    assert(iidx >= 0);
    assert(g.nodes.get((sz)iidx).label == "throttle");
    int oidx = g.find_node_idx(10);
    assert(oidx >= 0);
    assert(g.nodes.get((sz)oidx).label == "torque_out");
    bool found_const = false;
    for (usz i = 0; i < (usz)g.nodes.len(); i++) {
        Node* n = g.node_at(i);
        if (n.kind == graph::NodeKind.NK_CONST && n.label == "c") {
            assert(n.param0 == fxi(2));
            found_const = true;
        }
    }
    assert(found_const);

    void* blob = null;
    usz size = 0;
    assert(bridge::compile_graph_blob(&g, &blob, &size));
    TestVm tv;
    assert(testvm_load(&tv, blob, size));
    ccvm_set_input(testvm_vm(&tv), 0, (uint)fxi(3));
    ccvm_eval(testvm_vm(&tv), 10000);
    assert(ccvm_get_output(testvm_vm(&tv), 0) == (uint)fxi(5));
    testvm_free(&tv);
    mem::free(blob);
    g.free();
}
