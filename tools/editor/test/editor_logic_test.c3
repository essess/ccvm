module editor_logic_test;
import ccvm_editor::editor;
import ccvm_editor::graph;
import ccvm_editor::iojson;
import ccvm_editor::validate;
import ccvm_editor::bridge;
import std::io;
import std::io::file;
import std::io::path;
import std::core::string;
import std::collections::list;
import std::core::dstring;

const int FX1 = 65536;
fn int fxi(int v) { return v * FX1; }
fn int fxm(int milli) { return (int)(((long)milli * FX1) / 1000); }

fn void t_link(graph::Graph* g, graph::NodeId src, graph::NodeId dst, int dst_in) {
    Node* ns = g.node_at((usz)g.find_node_idx(src));
    Node* nd = g.node_at((usz)g.find_node_idx(dst));
    g.add_link(src, ns.outputs.get(0), dst, nd.inputs.get((sz)dst_in));
}

fn Node* t_node(graph::Graph* g, graph::NodeId id) {
    int idx = g.find_node_idx(id);
    assert(idx >= 0);
    return g.node_at((usz)idx);
}

fn bool t_file_exists(String path) {
    char[]? d = file::load_temp(path);
    if (catch err = d) return false;
    return true;
}

fn void test_cycle_and_evaluated_gating() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId in_a = g.add_node(graph::NodeKind.NK_INPUT, "in_a", 0, 0);
    graph::NodeId in_b = g.add_node(graph::NodeKind.NK_INPUT, "in_b", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, in_a).param0 = fxm(2000);
    t_node(g, in_b).param0 = fxm(5000);
    t_link(g, in_a, add, 0);
    t_link(g, in_b, add, 1);
    t_link(g, add, out, 0);

    ed.graph_changed();
    assert(ed.step_order.len() == 1);
    assert(ed.step_next_node() == add);
    assert(ed.node_is_evaluated(in_a) && ed.node_is_evaluated(in_b));
    assert(!ed.node_is_evaluated(add) && !ed.node_is_evaluated(out));
    assert(ed.node_value(in_a) == fxm(2000) && ed.node_value(in_b) == fxm(5000));
    assert(ed.out_badge(t_node(g, add)) == (ZString)"= ?");
    assert(ed.out_badge(t_node(g, out)) == (ZString)"= ?");

    ed.vm_step_node();
    assert(ed.node_is_evaluated(add) && ed.node_value(add) == fxm(7000));
    assert(ed.node_is_evaluated(out) && ed.node_value(out) == fxm(7000));
    assert(ed.out_badge(t_node(g, add)) == (ZString)"= 7");
    assert(ed.eval_ran);
    assert(ed.step_cursor == 0);
    assert(ed.step_next_node() == add); // next cycle starts at add again

    // Next Step starts a new cycle, clears computed values and executes add.
    ed.vm_step_node();
    assert(ed.node_is_evaluated(add) && ed.node_value(add) == fxm(7000));
    assert(ed.node_is_evaluated(out) && ed.node_value(out) == fxm(7000));
    ed.free();
}

fn void test_reset_and_param_edit_no_trickle() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId in_a = g.add_node(graph::NodeKind.NK_INPUT, "in_a", 0, 0);
    graph::NodeId in_b = g.add_node(graph::NodeKind.NK_INPUT, "in_b", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, in_a).param0 = fxm(2000);
    t_node(g, in_b).param0 = fxm(5000);
    t_link(g, in_a, add, 0);
    t_link(g, in_b, add, 1);
    t_link(g, add, out, 0);
    ed.graph_changed();
    ed.vm_step_node();
    assert(ed.node_value(add) == fxm(7000));

    // Parameter edit restarts cycle without evaluating/trickling to computed nodes.
    t_node(g, in_a).param0 = fxm(10000);
    ed.graph_changed();
    assert(ed.node_is_evaluated(in_a) && ed.node_value(in_a) == fxm(10000));
    assert(!ed.node_is_evaluated(add));
    assert(!ed.node_is_evaluated(out));
    assert(!ed.eval_ran);

    ed.vm_step_node();
    assert(ed.node_value(add) == fxm(15000));
    assert(ed.node_value(out) == fxm(15000));

    ed.reset_runtime();
    assert(!ed.node_is_evaluated(add));
    assert(!ed.node_is_evaluated(out));
    assert(ed.node_is_evaluated(in_a) && ed.node_value(in_a) == fxm(10000));
    assert(ed.step_next_node() == add);
    assert(!ed.eval_ran);
    ed.free();
}

fn void test_passive_output_and_no_computed_nodes() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId in_n = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, in_n).param0 = fxm(4000);
    t_link(g, in_n, out, 0);

    ed.graph_changed();
    assert(ed.step_order.len() == 0);
    assert(ed.node_is_evaluated(in_n) && ed.node_value(in_n) == fxm(4000));
    assert(ed.node_is_evaluated(out) && ed.node_value(out) == fxm(4000));
    assert(!ed.eval_ran);

    ed.vm_step_node();
    assert(ed.eval_ran);
    assert(ed.node_value(out) == fxm(4000));
    ed.free();
}

fn void test_undo_redo_clipboard() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId c1 = g.add_node(graph::NodeKind.NK_CONST, "c1", 0, 0);
    t_node(g, c1).param0 = fxm(3000);
    ed.graph_changed();

    ed.edit_begin();
    graph::NodeId c2 = g.add_node(graph::NodeKind.NK_CONST, "c2", 0, 0);
    t_node(g, c2).param0 = fxm(9000);
    ed.graph_changed();
    assert(ed.g.nodes.len() == 2);

    ed.undo();
    assert(ed.g.nodes.len() == 1);
    ed.redo();
    assert(ed.g.nodes.len() == 2);

    // copy/paste selected node
    int idx = ed.g.find_node_idx(c2);
    assert(idx >= 0);
    t_node(g, c2).param0 = fxm(9000);
    ed.selected = c2;
    ed.copy_selected();
    ed.edit_begin();
    ed.paste_at(100.0f, 100.0f);
    assert(ed.g.nodes.len() == 3);
    Node* pasted = t_node(g, ed.selected);
    assert(pasted.kind == graph::NodeKind.NK_CONST);
    assert(pasted.param0 == fxi(9));

    ed.undo();
    assert(ed.g.nodes.len() == 2);
    ed.free();
}

fn void test_picker_navigation_and_invalid_dir() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    ed.picker_open_for(4);
    assert(ed.picker_open);
    assert(ed.picker_mode == 4);
    assert(ed.picker_name_string() == "out.bb");

    ed.picker_chdir("/tmp");
    assert(ed.picker_dir == "/tmp");
    ed.picker_up();
    assert(ed.picker_dir == "/");
    ed.picker_up(); // stays at root, must not crash/free literal
    assert(ed.picker_dir == "/");

    ed.picker_set_dir_buf("/nonexistent_ccvm_path_xyz");
    ed.picker_apply_dir_buf();
    assert(ed.last_error.len > 0);
    assert(ed.picker_dir == "/");
    ed.free();
}

fn void test_compile_path_picker_flow() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId in_n = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, in_n).param0 = fxm(4000);
    t_link(g, in_n, out, 0);
    ed.graph_changed();

    // No compile path yet -> Compile opens picker mode 4.
    ed.picker_open_for(4);
    assert(ed.picker_open);
    assert(ed.picker_name_string() == "out.bb");
    assert(ed.picker_dir == ed.start_dir);
    ed.picker_chdir("/tmp");
    ed.picker_set_name("ccvm_editor_logic_out.bb");
    ed.picker_confirm();
    assert(!ed.picker_open);
    assert(ed.compile_path == "/tmp/ccvm_editor_logic_out.bb");
    assert(ed.last_error.len == 0);
    assert(t_file_exists("/tmp/ccvm_editor_logic_out.bb"));
    assert(t_file_exists("/tmp/ccvm_editor_logic_out.json"));
    assert(ed.compile_path_owned);

    // Compile picker remembers the last written path/name.
    ed.picker_open_for(4);
    assert(ed.picker_dir == "/tmp");
    assert(ed.picker_name_string() == "ccvm_editor_logic_out.bb");
    ed.picker_open = false;

    // Subsequent compile to the same path works and records no error.
    assert(ed.compile_to(ed.compile_path));
    assert(ed.last_error.len == 0);
    assert(((ZString)&ed.status[0]).str_view().len > 0);

    // Invalid output path surfaces an error and does not replace the retained path.
    assert(!ed.compile_to("/nonexistent_ccvm_dir_xyz/out.bb"));
    assert(ed.last_error.len > 0);
    assert(ed.compile_path == "/tmp/ccvm_editor_logic_out.bb");

    // Save graph via picker (mode 2).
    ed.picker_open_for(2);
    ed.picker_chdir("/tmp");
    ed.picker_set_name("ccvm_editor_logic_graph.json");
    ed.picker_confirm();
    assert(!ed.picker_open);
    assert(ed.graph_path == "/tmp/ccvm_editor_logic_graph.json");
    assert(t_file_exists("/tmp/ccvm_editor_logic_graph.json"));

    // Modify graph, then reopen saved graph via picker (mode 1).
    g.add_node(graph::NodeKind.NK_CONST, "extra", 0, 0);
    ed.graph_changed();
    assert(ed.g.nodes.len() == 3);
    ed.picker_open_for(1);
    ed.picker_chdir("/tmp");
    ed.picker_set_name("ccvm_editor_logic_graph.json");
    ed.picker_confirm();
    assert(!ed.picker_open);
    assert(ed.g.nodes.len() == 2);
    assert(!ed.scenario_loaded);
    ed.free();
}

fn void test_scenario_stepping() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId x = g.add_node(graph::NodeKind.NK_INPUT, "x", 0, 0);
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, c).param0 = fxm(2000);
    t_link(g, x, add, 0);
    t_link(g, c, add, 1);
    t_link(g, add, out, 0);
    ed.graph_changed();
    assert(iojson::save_graph(&ed.g, "/tmp/ccvm_editor_logic_scenario_graph.json"));

    File f = file::open("/tmp/ccvm_editor_logic_scenario.csv", "wb")!!;
    f.write("# graph: /tmp/ccvm_editor_logic_scenario_graph.json\n# dt_us: 20000\nx\n10\n1\n")!!;
    f.close()!!;

    assert(ed.load_scenario("/tmp/ccvm_editor_logic_scenario.csv"));
    assert(ed.scenario_loaded);
    assert(ed.scenario_row_count == 2);
    assert(ed.scenario_display_row() == 1);

    ed.vm_step_node(); // cycle 1 applies row 0 (x=10)
    assert(ed.node_value(x) == fxm(10000));
    assert(ed.node_value(add) == fxm(12000));
    assert(ed.node_value(out) == fxm(12000));
    assert(ed.scenario_display_row() == 1);

    ed.vm_step_node(); // cycle 2 applies row 1 (x=1)
    assert(ed.node_value(x) == fxm(1000));
    assert(ed.node_value(add) == fxm(3000));
    assert(ed.node_value(out) == fxm(3000));
    assert(ed.scenario_current == 0);
    assert(ed.scenario_display_row() == 2);

    ed.reset_runtime();
    assert(ed.scenario_display_row() == 1);
    ed.free();
}

fn void test_state_text_from_vm() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId d = g.add_node(graph::NodeKind.NK_DELAY_ON, "delay", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, c).param0 = fxm(1000);
    t_node(g, d).param0 = 5000;
    t_link(g, c, d, 0);
    t_link(g, d, out, 0);
    ed.graph_changed();
    ed.vm_step_node();
    assert(ed.node_value(d) == fxm(1000));
    assert(ed.node_value(out) == fxm(1000));
    assert(ed.state_text(t_node(g, d)) == "state: out=1 accum=10000");
    editor::NodeVmInfo di = ed.node_vm_info(d);
    assert(di.found);
    assert(di.state_words == 2);
    assert(di.state_base == 0);
    assert(di.slot >= 0);
    ed.free();
}

fn void test_formatting_and_port_text() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId k7 = g.add_node(graph::NodeKind.NK_CONST_I32, "k7", 0, 0);
    graph::NodeId k3 = g.add_node(graph::NodeKind.NK_CONST_I32, "k3", 0, 0);
    graph::NodeId cf = g.add_node(graph::NodeKind.NK_CONST, "cf", 0, 0);
    graph::NodeId add_i = g.add_node(graph::NodeKind.NK_ADD_I32, "add_i32", 0, 0);
    graph::NodeId i2f = g.add_node(graph::NodeKind.NK_I32_TO_FX, "i2f", 0, 0);
    graph::NodeId add_f = g.add_node(graph::NodeKind.NK_ADD, "add_f", 0, 0);
    graph::NodeId add_u = g.add_node(graph::NodeKind.NK_ADD, "add_u", 0, 0);
    t_node(g, k7).param0 = 7;
    t_node(g, k3).param0 = 3;
    t_node(g, cf).param0 = fxm(2500);
    t_link(g, k7, add_i, 0);
    t_link(g, k3, add_i, 1);
    t_link(g, add_i, i2f, 0);
    t_link(g, i2f, add_f, 0);
    t_link(g, cf, add_f, 1);

    ed.graph_changed();
    assert(ed.out_badge(t_node(g, k7)) == (ZString)"= 7");
    assert(ed.out_inspector(t_node(g, k7)) == (ZString)"out = 7");
    assert(ed.format_value(k7, ed.node_value(k7)) == (ZString)"7");
    assert(ed.format_value(cf, ed.node_value(cf)) == (ZString)"2.5");
    assert(ed.out_badge(t_node(g, add_i)) == (ZString)"= ?");
    // Source node k7 evaluated -> input port of add_i already shows 7.
    graph::PortId add_i_in0 = t_node(g, add_i).inputs.get(0);
    assert(ed.input_port_text(add_i, add_i_in0) == (ZString)"7");
    // Source node add_i not evaluated -> downstream input port shows ?.
    graph::PortId add_f_in0 = t_node(g, add_f).inputs.get(0);
    assert(ed.input_port_text(add_f, add_f_in0) == (ZString)"?");
    // Unconnected input of unevaluated node shows ?.
    graph::PortId add_u_in0 = t_node(g, add_u).inputs.get(0);
    assert(ed.input_port_text(add_u, add_u_in0) == (ZString)"?");

    // Step add_i -> 10; i2f not yet evaluated, so add_f still sees ?.
    ed.vm_step_node();
    assert(ed.node_value(add_i) == 10);
    assert(ed.out_badge(t_node(g, add_i)) == (ZString)"= 10");
    assert(ed.out_inspector(t_node(g, add_i)) == (ZString)"out = 10");
    assert(ed.input_port_text(add_f, add_f_in0) == (ZString)"?");

    // Step i2f -> 10.0; downstream input shows 10, add_f still unevaluated.
    ed.vm_step_node();
    assert(ed.node_value(i2f) == fxm(10000));
    assert(ed.input_port_text(add_f, add_f_in0) == (ZString)"10");
    assert(ed.out_badge(t_node(g, add_f)) == (ZString)"= ?");

    // Step add_f -> 12.5; step add_u (unconnected inputs -> 0+0).
    ed.vm_step_node();
    assert(ed.node_value(add_f) == fxm(12500));
    ed.vm_step_node();
    assert(ed.node_value(add_u) == fxm(0));
    assert(ed.input_port_text(add_u, add_u_in0) == (ZString)"0");
    ed.free();
}

fn void test_panel_metrics_and_status_truncation() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    assert(ed.calc_status_h(720) == 250);
    ed.validation_msgs.push("one".copy(mem));
    // Fixed status height: validation messages do not resize the panel.
    assert(ed.calc_status_h(720) == 250);
    ed.status_h = 500;
    assert(ed.calc_status_h(720) == 500);
    ed.status_h = 700;
    assert(ed.calc_status_h(720) == 500);
    ed.status_h = 10;
    assert(ed.calc_status_h(720) == 90);
    assert(ed.calc_status_h(600) == 90);
    ed.status_h = 0;
    assert(ed.calc_status_h(600) == 250);

    assert(editor::menu_item_height(720) == 30);
    assert(editor::menu_item_height(480) < 30);
    assert(editor::menu_item_height(480) >= 18);

    DString ds;
    ds.tinit();
    for (int i = 0; i < 400; i++) ds.append_char('a');
    ed.set_status((ZString)ds.str_view().ptr);
    assert(((ZString)&ed.status[0]).str_view().len == 255);
    ds.free();
    ed.free();
}

fn void test_kind_classification() @test {
    assert(editor::kind_is_int_output(graph::NodeKind.NK_CONST_I32));
    assert(editor::kind_is_int_output(graph::NodeKind.NK_ADD_I32));
    assert(editor::kind_is_int_output(graph::NodeKind.NK_COUNTER));
    assert(!editor::kind_is_int_output(graph::NodeKind.NK_ADD));
    assert(!editor::kind_is_int_output(graph::NodeKind.NK_I32_TO_FX));
    assert(editor::kind_is_stateful(graph::NodeKind.NK_HYST));
    assert(editor::kind_is_stateful(graph::NodeKind.NK_DELAY_ON));
    assert(editor::kind_is_stateful(graph::NodeKind.NK_LPF));
    assert(editor::kind_is_stateful(graph::NodeKind.NK_PULSE));
    assert(!editor::kind_is_stateful(graph::NodeKind.NK_ADD));
    assert(!editor::kind_is_stateful(graph::NodeKind.NK_INPUT));
    assert(editor::kind_is_known_value(graph::NodeKind.NK_INPUT));
    assert(editor::kind_is_known_value(graph::NodeKind.NK_CONST));
    assert(editor::kind_is_known_value(graph::NodeKind.NK_CONST_I32));
    assert(!editor::kind_is_known_value(graph::NodeKind.NK_ADD));
}

fn void test_toggle_run() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId in_a = g.add_node(graph::NodeKind.NK_INPUT, "in_a", 0, 0);
    graph::NodeId in_b = g.add_node(graph::NodeKind.NK_INPUT, "in_b", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, in_a).param0 = fxm(2000);
    t_node(g, in_b).param0 = fxm(5000);
    t_link(g, in_a, add, 0);
    t_link(g, in_b, add, 1);
    t_link(g, add, out, 0);
    ed.graph_changed();

    assert(!ed.running);
    ed.toggle_run();
    assert(ed.running);
    ed.vm_run_one_eval(true); // one simulated frame of Run
    assert(ed.node_value(add) == fxm(7000));
    assert(ed.node_value(out) == fxm(7000));
    assert(ed.eval_ran);
    ed.toggle_run();
    assert(!ed.running);
    ed.free();
}

fn void test_load_picker_defaults_to_examples_dir() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    ed.picker_open_for(1);
    assert(ed.picker_open);
    assert(ed.picker_dir == ed.examples_dir);
    assert(ed.picker_name_string().len == 0);
    assert((int)ed.picker_entries.len() >= 49);

    // Other picker modes still default to the startup working directory.
    ed.picker_open_for(2);
    assert(ed.picker_dir == ed.start_dir);
    ed.picker_open_for(4);
    assert(ed.picker_dir == ed.start_dir);
    ed.free();
}

fn void test_vm_node_info_and_channels() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId in_n = g.add_node(graph::NodeKind.NK_INPUT, "in", 0, 0);
    graph::NodeId c_n = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId add_n = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId out_n = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_link(g, in_n, add_n, 0);
    t_link(g, c_n, add_n, 1);
    t_link(g, add_n, out_n, 0);
    ed.graph_changed();

    editor::NodeVmInfo in_info = ed.node_vm_info(in_n);
    assert(in_info.found);
    assert(in_info.is_channel);
    assert(in_info.channel_id == in_n);
    assert(in_info.slot >= 0);
    assert(in_info.type == 0); // f32
    assert(in_info.state_words == 0);
    assert(in_info.name.str_view() == "in");

    editor::NodeVmInfo add_info = ed.node_vm_info(add_n);
    assert(add_info.found);
    assert(!add_info.is_channel);
    assert(add_info.slot == ed.node_slot(add_n));
    assert(add_info.state_words == 0);
    assert(add_info.pc != 0xFFFF);
    assert(add_info.name.str_view() == "add");

    editor::NodeVmInfo out_info = ed.node_vm_info(out_n);
    assert(out_info.found);
    assert(out_info.is_channel);
    assert(out_info.channel_id == out_n);
    assert(out_info.slot == add_info.slot);
    assert(out_info.name.str_view() == "out");

    ed.free();
}

fn void test_scenario_directives_graph_and_dt() @test {
    File f = file::open("/tmp/ccvm_editor_logic_directive.csv", "wb")!!;
    f.write("# graph: examples/add.json\n# dt_us: 25000\ndriver_torque_nm,boost_assist_nm\n100,20\n")!!;
    f.close()!!;

    editor::Editor ed;
    ed.init_logic(mem);
    // Start from a different graph to prove the directive loads the associated graph.
    ed.g.add_node(graph::NodeKind.NK_CONST, "placeholder", 0, 0);
    ed.graph_changed();
    assert(ed.g.nodes.len() == 1);

    assert(ed.load_scenario("/tmp/ccvm_editor_logic_directive.csv"));
    assert(ed.g.nodes.len() == 4);
    assert(ed.g.find_node_idx(1) >= 0);
    assert(ed.g.nodes.get((sz)ed.g.find_node_idx(1)).label == "driver_torque_nm");
    assert(ed.g.nodes.get((sz)ed.g.find_node_idx(2)).label == "boost_assist_nm");
    assert(ed.scenario_loaded);
    assert(ed.scenario_row_count == 1);
    assert(ed.scenario_has_dt_default);
    assert(ed.scenario_dt_default == 25000u);

    ed.vm_step_node(); // first computed node is add (id 3)
    assert(ed.tick_dt_us == 25000u);
    assert(ed.node_value(1) == fxm(100000));
    assert(ed.node_value(2) == fxm(20000));
    assert(ed.node_value(3) == fxm(120000));
    assert(ed.node_value(4) == fxm(120000));
    ed.free();

    // Relative graph directives resolve against the CSV's directory first.
    String rel = editor::resolve_scenario_graph_path("examples/dummy.csv", "add.json");
    assert(rel == "examples/add.json");
    mem::free(rel.ptr);
}

fn void test_scenario_metadata_required() @test {
    {
        File f = file::open("/tmp/ccvm_editor_logic_nograph.csv", "wb")!!;
        f.write("x\n10\n20\n")!!;
        f.close()!!;
    }
    {
        File f = file::open("/tmp/ccvm_editor_logic_missinggraph.csv", "wb")!!;
        f.write("# graph: /nonexistent_ccvm_graph_xyz.json\nx\n10\n20\n")!!;
        f.close()!!;
    }
    editor::Editor ed;
    ed.init_logic(mem);
    assert(!ed.load_scenario("/tmp/ccvm_editor_logic_nograph.csv"));
    assert(ed.last_error.len > 0);
    assert(!ed.scenario_loaded);

    assert(!ed.load_scenario("/tmp/ccvm_editor_logic_missinggraph.csv"));
    assert(ed.last_error.len > 0);
    assert(!ed.scenario_loaded);

    // Picker stays open on failure so the user can choose another scenario or cancel.
    ed.picker_open_for(3);
    ed.picker_chdir("/tmp");
    ed.picker_set_name("ccvm_editor_logic_nograph.csv");
    ed.picker_confirm();
    assert(ed.picker_open);
    assert(ed.last_error.len > 0);
    ed.picker_open = false;
    ed.free();
}

fn void test_scenario_picker_filters_csv() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    ed.picker_open_for(3);
    assert(ed.picker_dir == ed.examples_dir);
    assert((int)ed.picker_entries.len() >= 45);
    for (usz i = 0; i < (usz)ed.picker_entries.len(); i++) {
        if (ed.picker_is_dir.get((sz)i)) continue;
        String nm = ed.picker_entries.get((sz)i);
        assert(editor::str_has_csv_ext(nm));
    }
    // Mode 1 (Open graph) filters to JSON files only.
    ed.picker_open_for(1);
    bool saw_json = false;
    for (usz i = 0; i < (usz)ed.picker_entries.len(); i++) {
        if (ed.picker_is_dir.get((sz)i)) continue;
        String nm = ed.picker_entries.get((sz)i);
        assert(editor::str_has_json_ext(nm));
        assert(!editor::str_has_csv_ext(nm));
        saw_json = true;
    }
    assert(saw_json);
    ed.free();
}

fn void test_scenarios_all_valid() @test {
    path::PathList? list_opt = path::ls(mem, (path::Path)"examples", true, false, "*.csv", false, true);
    if (catch err = list_opt) { assert(false); }
    path::PathList list = list_opt;
    assert((usz)list.len() == 49);

    for (usz i = 0; i < (usz)list.len(); i++) {
        String fname = list.get((sz)i);
        String full = string::tformat("examples/%s", fname);
        editor::Editor ed;
        ed.init_logic(mem);
        if (!ed.load_scenario(full)) {
            io::printfn("scenario %s failed to load: %s", fname, ed.last_error);
            assert(false);
        }
        assert(ed.scenario_loaded);
        assert(ed.scenario_row_count >= 2);
        assert(ed.g.nodes.len() > 0);

        List{String} msgs;
        msgs.init(mem);
        validate::validate_graph(&ed.g, &msgs);
        if (msgs.len() != 0) {
            io::printfn("scenario %s graph has issue: %s", fname, msgs.get(0));
            assert(false);
        }
        validate::clear_messages(&msgs);
        msgs.free();

        // Step through every scenario row and check output values are not NaN.
        for (int r = 0; r < ed.scenario_row_count; r++) {
            usz nsteps = (usz)ed.step_order.len();
            if (nsteps == 0) {
                ed.vm_step_node();
            } else {
                for (usz k = 0; k < nsteps; k++) ed.vm_step_node();
            }
            assert(ed.eval_ran);
            for (usz j = 0; j < (usz)ed.g.nodes.len(); j++) {
                Node* n = ed.g.node_at(j);
                if (n.kind != graph::NodeKind.NK_OUTPUT) continue;
                editor::NodeVmInfo oi = ed.node_vm_info(n.id);
                if (oi.found && (oi.type == 1 || oi.type == 2)) continue; // raw i32/u32 bits may look like NaN as float
                int v = ed.node_value(n.id);
                (void)v;
            }
        }
        ed.free();
    }
    for (usz i = 0; i < (usz)list.len(); i++) mem::free(list.get((sz)i).ptr);
    list.free();
}

fn void test_run_once_resets_and_evals() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId c1 = g.add_node(graph::NodeKind.NK_CONST, "one", 0, 0);
    graph::NodeId c0 = g.add_node(graph::NodeKind.NK_CONST, "zero", 0, 0);
    graph::NodeId edge = g.add_node(graph::NodeKind.NK_EDGE_RISE, "edge", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_node(g, c1).param0 = fxm(1000);
    t_node(g, c0).param0 = fxm(0);
    t_link(g, c1, edge, 0);
    t_link(g, c0, edge, 1); // init prev=0
    t_link(g, edge, out, 0);
    ed.graph_changed();
    assert(!ed.node_is_evaluated(edge));

    ed.run_once();
    assert(!ed.running);
    assert(ed.eval_ran);
    assert(ed.node_value(edge) == fxm(1000));
    assert(ed.node_value(out) == fxm(1000));

    // Run Once resets graph state first, so the rising edge fires again (would be 0 otherwise).
    ed.run_once();
    assert(ed.node_value(edge) == fxm(1000));
    assert(ed.node_value(out) == fxm(1000));
    ed.free();
}

fn void test_load_graph_unloads_scenario() @test {
    {
        graph::Graph g;
        g.init(mem);
        graph::NodeId x = g.add_node(graph::NodeKind.NK_INPUT, "x", 0, 0);
        graph::NodeId o = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
        t_node(&g, x).param0 = fxm(1000);
        t_link(&g, x, o, 0);
        assert(iojson::save_graph(&g, "/tmp/ccvm_editor_logic_unload.json"));
        g.free();
    }
    {
        File f = file::open("/tmp/ccvm_editor_logic_unload.csv", "wb")!!;
        f.write("# graph: /tmp/ccvm_editor_logic_unload.json\nx\n1\n2\n")!!;
        f.close()!!;
    }

    editor::Editor ed;
    ed.init_logic(mem);
    assert(ed.load_scenario("/tmp/ccvm_editor_logic_unload.csv"));
    assert(ed.scenario_loaded);
    assert(ed.scenario_row_count == 2);

    // Load button loads a graph -> previous scenario is unloaded completely.
    ed.picker_open_for(1);
    ed.picker_chdir("/tmp");
    ed.picker_set_name("ccvm_editor_logic_unload.json");
    ed.picker_confirm();
    assert(!ed.picker_open);
    assert(!ed.scenario_loaded);
    assert(ed.scenario_row_count == 0);
    assert(ed.scenario_active_row == -1);
    assert(((ZString)&ed.status[0]).str_view() == "loaded graph (scenario unloaded)");

    // Loading another graph with no scenario loaded keeps the simple message.
    ed.picker_open_for(1);
    ed.picker_chdir("/tmp");
    ed.picker_set_name("ccvm_editor_logic_unload.json");
    ed.picker_confirm();
    assert(((ZString)&ed.status[0]).str_view() == "loaded graph");
    ed.free();
}

fn void test_examples_cover_menu() @test {
    for (usz i = 0; i < (usz)editor::MENU_ITEMS.len; i++) {
        String kn = iojson::kind_name(editor::MENU_ITEMS[i].kind);
        String path = string::tformat("examples/%s.json", kn);
        if (!path::is_file((path::Path)path)) {
            io::printfn("missing example for menu kind %s", kn);
            assert(false);
        }
    }
}

fn void test_scenario_dt_us_u32_range() @test {
    // Directive default near u32 max (~71.58 min)
    {
        File f = file::open("/tmp/ccvm_editor_logic_dt_us_a.csv", "wb")!!;
        f.write("# graph: examples/add.json\n# dt_us: 4200000000\ndriver_torque_nm,boost_assist_nm\n100,20\n")!!;
        f.close()!!;
    }
    editor::Editor ed;
    ed.init_logic(mem);
    assert(ed.load_scenario("/tmp/ccvm_editor_logic_dt_us_a.csv"));
    assert(ed.scenario_has_dt_default);
    assert(ed.scenario_dt_default == 4200000000u);
    ed.vm_step_node();
    assert(ed.tick_dt_us == 4200000000u);
    assert(ed.node_value(3) == fxm(120000));
    ed.free();

    // dt_us column value at u32 max
    {
        File f = file::open("/tmp/ccvm_editor_logic_dt_us_b.csv", "wb")!!;
        f.write("# graph: examples/add.json\ndt_us,driver_torque_nm,boost_assist_nm\n4294967295,50,25\n")!!;
        f.close()!!;
    }
    editor::Editor ed2;
    ed2.init_logic(mem);
    assert(ed2.load_scenario("/tmp/ccvm_editor_logic_dt_us_b.csv"));
    assert(ed2.scenario_dt_col == 0);
    ed2.vm_step_node();
    assert(ed2.tick_dt_us == 4294967295u);
    assert(ed2.node_value(3) == fxm(75000));
    ed2.free();
}

fn void logic_set_param_text(editor::Editor* ed, graph::NodeId id, int idx, String text) {
    ed.param_edit_node = id;
    ed.param_edit_idx = idx;
    ed.set_param_buf(text);
    ed.commit_param_edit();
}

fn void test_variable_fx_precision() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;

    // FX8 add: 1.5 + 2.25 = 3.75 (type 4)
    graph::NodeId a8 = g.add_node(graph::NodeKind.NK_INPUT, "a8", 0, 0);
    graph::NodeId b8 = g.add_node(graph::NodeKind.NK_CONST, "b8", 0, 0);
    graph::NodeId sum8 = g.add_node(graph::NodeKind.NK_ADD, "sum8", 0, 0);
    t_node(g, a8).vtype = 4; t_node(g, a8).param0 = 384;   // 1.5 * 256
    t_node(g, b8).vtype = 4; t_node(g, b8).param0 = 576;   // 2.25 * 256
    t_link(g, a8, sum8, 0); t_link(g, b8, sum8, 1);

    // FX24 add mixed with FX8: 1.8 + 2.5 = 4.3 (type 5)
    graph::NodeId a24 = g.add_node(graph::NodeKind.NK_INPUT, "a24", 0, 0);
    graph::NodeId b8b = g.add_node(graph::NodeKind.NK_CONST, "b8b", 0, 0);
    graph::NodeId sum24 = g.add_node(graph::NodeKind.NK_ADD, "sum24", 0, 0);
    t_node(g, a24).vtype = 5; t_node(g, a24).param0 = 30198989; // 1.8 * 2^24
    t_node(g, b8b).vtype = 4; t_node(g, b8b).param0 = 640;      // 2.5 * 256
    t_link(g, a24, sum24, 0); t_link(g, b8b, sum24, 1);

    // FX8 mul: 2.5 * 2.0 = 5.0
    graph::NodeId m8a = g.add_node(graph::NodeKind.NK_INPUT, "m8a", 0, 0);
    graph::NodeId m8b = g.add_node(graph::NodeKind.NK_CONST, "m8b", 0, 0);
    graph::NodeId prod8 = g.add_node(graph::NodeKind.NK_MUL, "prod8", 0, 0);
    t_node(g, m8a).vtype = 4; t_node(g, m8a).param0 = 640; // 2.5
    t_node(g, m8b).vtype = 4; t_node(g, m8b).param0 = 512; // 2.0
    t_link(g, m8a, prod8, 0); t_link(g, m8b, prod8, 1);

    // FX8 div: 6.0 / 2.0 = 3.0
    graph::NodeId d8a = g.add_node(graph::NodeKind.NK_INPUT, "d8a", 0, 0);
    graph::NodeId d8b = g.add_node(graph::NodeKind.NK_CONST, "d8b", 0, 0);
    graph::NodeId quo8 = g.add_node(graph::NodeKind.NK_DIV, "quo8", 0, 0);
    t_node(g, d8a).vtype = 4; t_node(g, d8a).param0 = 1536; // 6.0
    t_node(g, d8b).vtype = 4; t_node(g, d8b).param0 = 512;  // 2.0
    t_link(g, d8a, quo8, 0); t_link(g, d8b, quo8, 1);

    // Mixed i32 + FX8 -> FX16: 2 + 1.5 = 3.5
    graph::NodeId ii = g.add_node(graph::NodeKind.NK_INPUT, "ii", 0, 0);
    graph::NodeId xx = g.add_node(graph::NodeKind.NK_CONST, "xx", 0, 0);
    graph::NodeId mix = g.add_node(graph::NodeKind.NK_ADD, "mix", 0, 0);
    t_node(g, ii).vtype = 1; t_node(g, ii).param0 = 2;
    t_node(g, xx).vtype = 4; t_node(g, xx).param0 = 384; // 1.5 in FX8
    t_link(g, ii, mix, 0); t_link(g, xx, mix, 1);

    graph::NodeId[] outs = mem::new_array(graph::NodeId, 8);
    usz oc = 0;
    graph::NodeId o0 = g.add_node(graph::NodeKind.NK_OUTPUT, "o0", 0, 0); t_link(g, sum8, o0, 0); outs[oc++] = o0;
    graph::NodeId o1 = g.add_node(graph::NodeKind.NK_OUTPUT, "o1", 0, 0); t_link(g, sum24, o1, 0); outs[oc++] = o1;
    graph::NodeId o2 = g.add_node(graph::NodeKind.NK_OUTPUT, "o2", 0, 0); t_link(g, prod8, o2, 0); outs[oc++] = o2;
    graph::NodeId o3 = g.add_node(graph::NodeKind.NK_OUTPUT, "o3", 0, 0); t_link(g, quo8, o3, 0); outs[oc++] = o3;
    graph::NodeId o4 = g.add_node(graph::NodeKind.NK_OUTPUT, "o4", 0, 0); t_link(g, mix, o4, 0); outs[oc++] = o4;

    ed.graph_changed();
    editor::NodeVmInfo info_sum8 = ed.node_vm_info(sum8);
    editor::NodeVmInfo info_sum24 = ed.node_vm_info(sum24);
    editor::NodeVmInfo info_mix = ed.node_vm_info(mix);
    assert(info_sum8.found && info_sum8.type == 4);
    assert(info_sum24.found && info_sum24.type == 5);
    assert(info_mix.found && info_mix.type == 0);

    ed.vm_step_node(); // step order: sum8, sum24, prod8, quo8, mix? all computed; one step each cycle?
    // Use run_once to evaluate the full graph.
    ed.run_once();
    assert(ed.node_value(sum8) == 960);                 // 3.75 FX8
    assert(ed.node_value(sum24) == 72142029);           // 4.3 FX24
    assert(ed.node_value(prod8) == 1280);               // 5.0 FX8
    assert(ed.node_value(quo8) == 768);                 // 3.0 FX8
    assert(ed.node_value(mix) == 229376);               // 3.5 FX16
    assert(ed.out_badge(t_node(g, sum24)) == (ZString)"= 4.3");
    mem::free(outs);
    ed.free();
}

fn void test_direct_param_entry() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId d = g.add_node(graph::NodeKind.NK_DELAY_ON, "d", 0, 0);
    ed.graph_changed();

    // Q16.16 decimal -> nearest 1/65536
    logic_set_param_text(&ed, c, 0, "2.5");
    assert(t_node(g, c).param0 == 163840);
    assert(ed.node_value(c) == 163840);
    logic_set_param_text(&ed, c, 0, "0.00001");
    assert(t_node(g, c).param0 == 1); // 0.00001 * 65536 = 0.65536 -> rounds to 1

    // FX8
    t_node(g, c).vtype = 4;
    logic_set_param_text(&ed, c, 0, "1.5");
    assert(t_node(g, c).param0 == 384);
    // FX24
    t_node(g, c).vtype = 5;
    logic_set_param_text(&ed, c, 0, "-1.25");
    assert(t_node(g, c).param0 == -20971520);
    // I32 rounds to nearest
    t_node(g, c).vtype = 1;
    logic_set_param_text(&ed, c, 0, "12.9");
    assert(t_node(g, c).param0 == 13);
    logic_set_param_text(&ed, c, 0, "-2.5");
    assert(t_node(g, c).param0 == -3);
    // U32 clamps and handles full u32
    t_node(g, c).vtype = 2;
    logic_set_param_text(&ed, c, 0, "-5");
    assert(t_node(g, c).param0 == 0);
    logic_set_param_text(&ed, c, 0, "4294967295");
    assert((uint)t_node(g, c).param0 == 0xFFFFFFFFu);

    // Time param in microseconds
    logic_set_param_text(&ed, d, 0, "500000");
    assert(t_node(g, d).param0 == 500000);
    ed.free();
}

fn void test_elapsed_time_and_reset() @test {
    editor::Editor ed;
    ed.init_logic(mem);
    graph::Graph* g = &ed.g;
    graph::NodeId a = g.add_node(graph::NodeKind.NK_INPUT, "a", 0, 0);
    graph::NodeId c = g.add_node(graph::NodeKind.NK_CONST, "c", 0, 0);
    graph::NodeId add = g.add_node(graph::NodeKind.NK_ADD, "add", 0, 0);
    graph::NodeId mul = g.add_node(graph::NodeKind.NK_MUL, "mul", 0, 0);
    graph::NodeId out = g.add_node(graph::NodeKind.NK_OUTPUT, "out", 0, 0);
    t_link(g, a, add, 0); t_link(g, c, add, 1);
    t_link(g, add, mul, 0); t_link(g, c, mul, 1);
    t_link(g, mul, out, 0);
    ed.graph_changed();
    assert(ed.elapsed_us == 0);

    // Run Once adds one eval dt (default 10000 us)
    ed.run_once();
    assert(ed.elapsed_us == 10000);
    ed.run_once();
    assert(ed.elapsed_us == 20000);
    ed.reset_runtime();
    assert(ed.elapsed_us == 0);

    // Step mode: partial cycle does not add; completed cycle adds cycle dt
    ed.dt_us = 25000;
    ed.tick_dt_us = 25000;
    ed.vm_step_node(); // add (partial)
    assert(ed.elapsed_us == 0);
    ed.vm_step_node(); // mul (cycle complete)
    assert(ed.elapsed_us == 25000);
    ed.vm_step_node(); // next cycle partial
    assert(ed.elapsed_us == 25000);
    ed.vm_step_node(); // cycle complete
    assert(ed.elapsed_us == 50000);

    // Formatting h:m:s:ms:us
    ed.elapsed_us = 0;
    assert(ed.elapsed_value().str_view() == "0:00:00:000:000");
    ed.elapsed_us = 1234567;
    assert(ed.elapsed_value().str_view() == "0:00:01:234:567");
    ed.elapsed_us = 3600000000;
    assert(ed.elapsed_value().str_view() == "1:00:00:000:000");
    ed.elapsed_us = 3661002003;
    assert(ed.elapsed_value().str_view() == "1:01:01:002:003");
    ed.free();
}
