module ccvm_editor;
import raylib6::rl;
import ccvm_editor::editor;

fn void main(String[] args) {
    rl::set_config_flags(rl::RLConfigFlag.WINDOW_RESIZABLE);
    const int W = 1280;
    const int H = 720;
    rl::init_window(W, H, "editor");
    rl::set_window_min_size(1120, 600);
    rl::set_exit_key((rl::RLKeyboardKey)0); // ESC is used by picker/menu UI
    rl::set_target_fps(60);

    editor::Editor ed;
    ed.init(mem);

    if (args.len > 1) {
        if (ccvm_editor::iojson::load_graph(&ed.g, args[1])) {
            ed.selected = 0;
            ed.graph_changed();
            ed.g.auto_layout();
            ed.center_view();
            ed.set_status("loaded graph");
        } else {
            ed.set_status("load failed");
        }
    }
    if (args.len > 2) {
        if (ed.load_scenario(args[2])) {
            ed.set_status("loaded graph+scenario");
        } else {
            ed.set_status("graph loaded, scenario failed");
        }
    }

    while (!rl::window_should_close()) {
        @pool() {
            ed.update();
            rl::begin_drawing();
            rl::clear_background((rl::RLColor){24,24,28,255});
            ed.draw();
            rl::end_drawing();
        };
    }

    ed.free();
    rl::close_window();
}
