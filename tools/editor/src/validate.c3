module ccvm_editor::validate;
import std::core::mem;
import std::core::string;
import std::collections::list;
import ccvm_editor::graph;

fn String port_name(graph::Graph* g, graph::PortId pid) {
    for (usz i = 0; i < (usz)g.ports.len(); i++) {
        graph::Port p = g.ports.get((sz)i);
        if (p.id == pid) return p.name;
    }
    return "?";
}

fn bool has_link_to(graph::Graph* g, graph::PortId pid) {
    for (usz i = 0; i < (usz)g.links.len(); i++) {
        graph::Link l = g.links.get((sz)i);
        if (l.to_port == pid) return true;
    }
    return false;
}

fn int missing_inputs(graph::Graph* g, graph::Node* n) {
    int miss = 0;
    for (usz j = 0; j < (usz)n.inputs.len(); j++) {
        if (!has_link_to(g, n.inputs.get((sz)j))) miss++;
    }
    return miss;
}

fn bool graph_has_cycle(graph::Graph* g) {
    usz count = (usz)g.nodes.len();
    if (count == 0) return false;
    bool[] placed = mem::new_array(bool, (sz)count);
    for (usz i = 0; i < count; i++) placed[i] = false;
    usz placed_count = 0;
    bool progress = true;
    while (progress) {
        progress = false;
        for (usz i = 0; i < count; i++) {
            if (placed[i]) continue;
            graph::Node n = g.nodes.get((sz)i);
            bool ready = true;
            for (usz j = 0; j < (usz)n.inputs.len(); j++) {
                graph::PortId pid = n.inputs.get((sz)j);
                for (usz li = 0; li < (usz)g.links.len(); li++) {
                    graph::Link l = g.links.get((sz)li);
                    if (l.to_port != pid) continue;
                    for (usz k = 0; k < count; k++) {
                        if (g.nodes.get((sz)k).id == l.from_node && !placed[k]) { ready = false; break; }
                    }
                }
            }
            if (ready) { placed[i] = true; placed_count++; progress = true; }
        }
    }
    mem::free(placed);
    return placed_count < count;
}

fn void clear_messages(List{String}* out) {
    for (usz i = 0; i < (usz)out.len(); i++) {
        String s = out.get((sz)i);
        if (s.len > 0) { mem::free(s.ptr); }
    }
    out.clear();
}

fn void push_issue(List{String}* out, String msg) {
    out.push(msg.copy(mem));
}

fn void validate_graph(graph::Graph* g, List{String}* out) {
    clear_messages(out);

    for (usz i = 0; i < (usz)g.nodes.len(); i++) {
        graph::Node* n = g.node_at(i);
        for (usz j = 0; j < (usz)n.inputs.len(); j++) {
            graph::PortId pid = n.inputs.get((sz)j);
            if (!has_link_to(g, pid)) {
                String pn = port_name(g, pid);
                push_issue(out, string::tformat("node %d '%s': input '%s' unconnected", (int)n.id, n.label, pn));
            }
        }
    }

    for (usz i = 0; i < (usz)g.links.len(); i++) {
        graph::Link l = g.links.get((sz)i);
        if (g.find_node_idx(l.from_node) < 0 || g.find_node_idx(l.to_node) < 0) {
            push_issue(out, string::tformat("link %d references missing node", (int)l.id));
        }
        if (l.from_node == l.to_node) {
            push_issue(out, string::tformat("node %d: self-link", (int)l.from_node));
        }
    }

    for (usz i = 0; i < (usz)g.links.len(); i++) {
        graph::Link a = g.links.get((sz)i);
        for (usz j = i + 1; j < (usz)g.links.len(); j++) {
            graph::Link b = g.links.get((sz)j);
            if (a.to_port == b.to_port) {
                push_issue(out, string::tformat("input port %d has multiple drivers", (int)a.to_port));
                break;
            }
        }
    }

    if (graph_has_cycle(g)) {
        push_issue(out, "cycle detected in graph");
    }
}
