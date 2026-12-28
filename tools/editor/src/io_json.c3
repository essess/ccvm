module ccvm_editor::iojson;
import std::io;
import std::io::file;
import std::core::dstring;
import std::encoding::json;
import std::collections::object;
import std::core::mem;
import std::core::string;
import ccvm_editor::graph;

fn int port_index(graph::Graph* g, graph::NodeId node_id, graph::PortId port_id, bool output) {
    int ni = g.find_node_idx(node_id);
    if (ni < 0) return 0;
    graph::Node n = g.nodes.get((sz)ni);
    if (output) {
        for (usz i = 0; i < (usz)n.outputs.len(); i++) if (n.outputs.get((sz)i) == port_id) return (int)i;
    } else {
        for (usz i = 0; i < (usz)n.inputs.len(); i++) if (n.inputs.get((sz)i) == port_id) return (int)i;
    }
    return 0;
}

fn void append_json_string(DString* ds, String s) {
    ds.append("\"");
    for (usz i = 0; i < s.len; i++) {
        char c = s[i];
        switch (c) {
            case '\"': ds.append("\\\""); 
            case '\\': ds.append("\\\\");
            case '\n': ds.append("\\n");
            case '\r': ds.append("\\r");
            case '\t': ds.append("\\t");
            default: ds.append_char(c);
        }
    }
    ds.append("\"");
}

fn String graph_to_json(graph::Graph* g) {
    DString ds;
    ds.tinit();
    ds.append("{\n");
    ds.append("    \"nodes\": [");
    if ((usz)g.nodes.len() > 0) {
        ds.append("\n");
        for (usz i = 0; i < (usz)g.nodes.len(); i++) {
            graph::Node n = g.nodes.get((sz)i);
            ds.append("        {\n");
            ds.appendf("            \"id\": %d,\n", (int)n.id);
            ds.appendf("            \"kind\": \"%s\",\n", kind_name(n.kind));
            ds.append("            \"label\": ");
            append_json_string(&ds, n.label);
            ds.append(",\n");
            ds.appendf("            \"x\": %f,\n", (double)n.x);
            ds.appendf("            \"y\": %f,\n", (double)n.y);
            ds.appendf("            \"p0\": %d,\n", (int)n.param0);
            ds.appendf("            \"p1\": %d,\n", (int)n.param1);
            ds.appendf("            \"p2\": %d,\n", (int)n.param2);
            ds.appendf("            \"flags\": %d,\n", (int)n.flags);
            if (n.table_count > 0) {
                int tc = n.table_count;
                if (tc > 8) tc = 8;
                ds.appendf("            \"vt\": %d,\n", (int)n.vtype);
                ds.appendf("            \"tc\": %d,\n", tc);
                ds.append("            \"tx\": [");
                for (int k = 0; k < tc; k++) {
                    if (k == 0) ds.append("\n");
                    ds.appendf("                %d", (int)n.table_x[k]);
                    if (k + 1 < tc) ds.append(",");
                    ds.append("\n");
                }
                ds.append("            ],\n");
                ds.append("            \"ty\": [");
                for (int k = 0; k < tc; k++) {
                    if (k == 0) ds.append("\n");
                    ds.appendf("                %d", (int)n.table_y[k]);
                    if (k + 1 < tc) ds.append(",");
                    ds.append("\n");
                }
                ds.append("            ]\n");
            } else {
                ds.appendf("            \"vt\": %d\n", (int)n.vtype);
            }
            ds.append("        }");
            if (i + 1 < (usz)g.nodes.len()) ds.append(",");
            ds.append("\n");
        }
        ds.append("    ]");
    } else {
        ds.append("]");
    }
    ds.append(",\n");
    ds.append("    \"links\": [");
    if ((usz)g.links.len() > 0) {
        ds.append("\n");
        for (usz i = 0; i < (usz)g.links.len(); i++) {
            graph::Link l = g.links.get((sz)i);
            int from_idx = port_index(g, l.from_node, l.from_port, true);
            int to_idx = port_index(g, l.to_node, l.to_port, false);
            ds.append("        {\n");
            ds.appendf("            \"from_node\": %d,\n", (int)l.from_node);
            ds.appendf("            \"from_out\": %d,\n", from_idx);
            ds.appendf("            \"to_node\": %d,\n", (int)l.to_node);
            ds.appendf("            \"to_in\": %d\n", to_idx);
            ds.append("        }");
            if (i + 1 < (usz)g.links.len()) ds.append(",");
            ds.append("\n");
        }
        ds.append("    ]");
    } else {
        ds.append("]");
    }
    ds.append("\n}");
    String out = ds.str_view().copy(mem);
    ds.free();
    return out;
}

fn bool save_graph(graph::Graph* g, String path) {
    String json = graph_to_json(g);
    File? f_opt = file::open(path, "wb");
    if (catch err = f_opt) { mem::free(json.ptr); return false; }
    File f = f_opt;
    bool ok = true;
    if (catch err = f.write(json)) ok = false;
    if (catch err = f.close()) ok = false;
    mem::free(json.ptr);
    return ok;
}

fn String kind_name(graph::NodeKind k) {
    switch (k) {
        case graph::NodeKind.NK_INPUT: return "input";
        case graph::NodeKind.NK_OUTPUT: return "output";
        case graph::NodeKind.NK_CONST: return "const";
        case graph::NodeKind.NK_CONST_I32: return "const_i32";
        case graph::NodeKind.NK_ADD: return "add";
        case graph::NodeKind.NK_SUB: return "sub";
        case graph::NodeKind.NK_MUL: return "mul";
        case graph::NodeKind.NK_DIV: return "div";
        case graph::NodeKind.NK_NEG: return "neg";
        case graph::NodeKind.NK_ABS: return "abs";
        case graph::NodeKind.NK_MOD: return "mod";
        case graph::NodeKind.NK_IN_RANGE: return "in_range";
        case graph::NodeKind.NK_SCALE: return "scale";
        case graph::NodeKind.NK_MIN: return "min";
        case graph::NodeKind.NK_MAX: return "max";
        case graph::NodeKind.NK_CLAMP: return "clamp";
        case graph::NodeKind.NK_CMP_EQ: return "cmp_eq";
        case graph::NodeKind.NK_CMP_NE: return "cmp_ne";
        case graph::NodeKind.NK_CMP_LT: return "cmp_lt";
        case graph::NodeKind.NK_CMP_LE: return "cmp_le";
        case graph::NodeKind.NK_CMP_GT: return "cmp_gt";
        case graph::NodeKind.NK_CMP_GE: return "cmp_ge";
        case graph::NodeKind.NK_XOR: return "xor";
        case graph::NodeKind.NK_AND: return "and";
        case graph::NodeKind.NK_OR: return "or";
        case graph::NodeKind.NK_NOT: return "not";
        case graph::NodeKind.NK_MUX: return "mux";
        case graph::NodeKind.NK_HYST: return "hyst";
        case graph::NodeKind.NK_EDGE_RISE: return "edge_rise";
        case graph::NodeKind.NK_EDGE_FALL: return "edge_fall";
        case graph::NodeKind.NK_DELAY_ON: return "delay_on";
        case graph::NodeKind.NK_DELAY_OFF: return "delay_off";
        case graph::NodeKind.NK_SR_LATCH: return "sr_latch";
        case graph::NodeKind.NK_LPF: return "lpf";
        case graph::NodeKind.NK_CHANGED: return "changed";
        case graph::NodeKind.NK_FLASH: return "flash";
        case graph::NodeKind.NK_PULSE: return "pulse";
        case graph::NodeKind.NK_SLEW: return "slew";
        case graph::NodeKind.NK_MIN_HOLD: return "min_hold";
        case graph::NodeKind.NK_MAX_HOLD: return "max_hold";
        case graph::NodeKind.NK_COUNTER: return "counter";
        case graph::NodeKind.NK_TIMER_US: return "timer_us";
        case graph::NodeKind.NK_TOGGLE: return "toggle";
        case graph::NodeKind.NK_ADD_I32: return "add_i32";
        case graph::NodeKind.NK_SUB_I32: return "sub_i32";
        case graph::NodeKind.NK_MUL_I32: return "mul_i32";
        case graph::NodeKind.NK_DIV_I32: return "div_i32";
        case graph::NodeKind.NK_MOD_I32: return "mod_i32";
        case graph::NodeKind.NK_SHL: return "shl";
        case graph::NodeKind.NK_SHR: return "shr";
        case graph::NodeKind.NK_BIT_AND: return "bit_and";
        case graph::NodeKind.NK_BIT_OR: return "bit_or";
        case graph::NodeKind.NK_BIT_XOR: return "bit_xor";
        case graph::NodeKind.NK_BIT_NOT: return "bit_not";
        case graph::NodeKind.NK_CLAMP_I32: return "clamp_i32";
        case graph::NodeKind.NK_I32_TO_FX: return "i32_to_fx";
        case graph::NodeKind.NK_FX_TO_I32: return "fx_to_i32";
        case graph::NodeKind.NK_CMP_LT_I32: return "cmp_lt_i32";
        case graph::NodeKind.NK_CMP_EQ_I32: return "cmp_eq_i32";
        case graph::NodeKind.NK_TABLE1D: return "table1d";
        case graph::NodeKind.NK_CONST_U32: return "const_u32";
        case graph::NodeKind.NK_ADD_U32: return "add_u32";
        case graph::NodeKind.NK_SUB_U32: return "sub_u32";
        case graph::NodeKind.NK_MUL_U32: return "mul_u32";
        case graph::NodeKind.NK_DIV_U32: return "div_u32";
        case graph::NodeKind.NK_MOD_U32: return "mod_u32";
        case graph::NodeKind.NK_SHL_U32: return "shl_u32";
        case graph::NodeKind.NK_SHR_U32: return "shr_u32";
        case graph::NodeKind.NK_BIT_AND_U32: return "bit_and_u32";
        case graph::NodeKind.NK_BIT_OR_U32: return "bit_or_u32";
        case graph::NodeKind.NK_BIT_XOR_U32: return "bit_xor_u32";
        case graph::NodeKind.NK_BIT_NOT_U32: return "bit_not_u32";
        case graph::NodeKind.NK_CLAMP_U32: return "clamp_u32";
        case graph::NodeKind.NK_U32_TO_FX: return "u32_to_fx";
        case graph::NodeKind.NK_FX_TO_U32: return "fx_to_u32";
        case graph::NodeKind.NK_CMP_LT_U32: return "cmp_lt_u32";
        case graph::NodeKind.NK_CMP_EQ_U32: return "cmp_eq_u32";
        default: return "unknown";
    }
}

fn bool load_graph(graph::Graph* g, String path) {
    char[]? data_opt = file::load_temp(path);
    if (catch err = data_opt) return false;
    char[] data = data_opt;
    return load_graph_from_json(g, (String)data);
}

fn ushort vtype_from_name(String name) {
    if (name == "i32") return 1;
    if (name == "u32") return 2;
    if (name == "bool") return 3;
    if (name == "fx8") return 4;
    if (name == "fx24") return 5;
    return 0; // fx / fx16
}

fn graph::NodeId add_node_with_id(graph::Graph* g, graph::NodeKind kind, String label, uint wanted_id) {
    graph::NodeId nid = g.add_node(kind, label, 0, 0);
    if (wanted_id != 0 && g.find_node_idx(wanted_id) < 0) {
        int idx = g.find_node_idx(nid);
        if (idx >= 0) {
            Node* nn = g.node_at((usz)idx);
            nn.id = wanted_id;
            for (usz pi = 0; pi < (usz)g.ports.len(); pi++) {
                graph::Port* pp = g.port_at(pi);
                if (pp.node == nid) pp.node = wanted_id;
            }
        }
        if (wanted_id >= g.next_node) g.next_node = wanted_id + 1;
        return wanted_id;
    }
    return nid;
}

fn bool looks_like_compiler_graph(Object* root) {
    if (root.has_key("inputs") || root.has_key("outputs")) return true;
    Object*? nodes_opt = root.get("nodes");
    if (try nodes = nodes_opt) {
        if (nodes.is_array() && (sz)nodes.len() > 0) {
            foreach (item : nodes.array) {
                Object* obj = item;
                if (obj.is_map() && obj.has_key("op")) return true;
                break;
            }
        }
    }
    return false;
}

fn graph::NodeKind kind_from_op_name(String op) {
    if (op == "CONST") return graph::NodeKind.NK_CONST;
    if (op == "ADD") return graph::NodeKind.NK_ADD;
    if (op == "SUB") return graph::NodeKind.NK_SUB;
    if (op == "MUL") return graph::NodeKind.NK_MUL;
    if (op == "DIV") return graph::NodeKind.NK_DIV;
    if (op == "NEG") return graph::NodeKind.NK_NEG;
    if (op == "ABS") return graph::NodeKind.NK_ABS;
    if (op == "MIN") return graph::NodeKind.NK_MIN;
    if (op == "MAX") return graph::NodeKind.NK_MAX;
    if (op == "CLAMP") return graph::NodeKind.NK_CLAMP;
    if (op == "SCALE") return graph::NodeKind.NK_SCALE;
    if (op == "CMP_EQ") return graph::NodeKind.NK_CMP_EQ;
    if (op == "CMP_NE") return graph::NodeKind.NK_CMP_NE;
    if (op == "CMP_LT") return graph::NodeKind.NK_CMP_LT;
    if (op == "CMP_LE") return graph::NodeKind.NK_CMP_LE;
    if (op == "CMP_GT") return graph::NodeKind.NK_CMP_GT;
    if (op == "CMP_GE") return graph::NodeKind.NK_CMP_GE;
    if (op == "AND") return graph::NodeKind.NK_AND;
    if (op == "OR") return graph::NodeKind.NK_OR;
    if (op == "XOR") return graph::NodeKind.NK_XOR;
    if (op == "NOT") return graph::NodeKind.NK_NOT;
    if (op == "MUX") return graph::NodeKind.NK_MUX;
    return graph::NodeKind.NK_CONST;
}

fn int ref_find(String[] names, graph::NodeId[] ids, int count, String name) {
    for (int i = 0; i < count; i++) {
        if (names[i] == name) return i;
    }
    return -1;
}

fn bool load_compiler_graph_object(graph::Graph* g, Object* root) {
    String[] ref_names = mem::new_array(String, 128);
    graph::NodeId[] ref_ids = mem::new_array(graph::NodeId, 128);
    int ref_count = 0;

    // Reserve input/output numeric ids first by scanning them.
    uint max_io_id = 0;
    Object*? inputs_opt = root.get("inputs");
    if (try inputs = inputs_opt) {
        if (inputs.is_array()) {
            foreach (item : inputs.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                uint iid = (uint)(obj.get_int("id") ?? 0);
                if (iid > max_io_id) max_io_id = iid;
            }
        }
    }
    Object*? outputs_opt = root.get("outputs");
    if (try outputs = outputs_opt) {
        if (outputs.is_array()) {
            foreach (item : outputs.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                uint oid = (uint)(obj.get_int("id") ?? 0);
                if (oid > max_io_id) max_io_id = oid;
            }
        }
    }
    if (max_io_id >= g.next_node) g.next_node = max_io_id + 1;

    // Inputs
    if (try inputs = inputs_opt) {
        if (inputs.is_array()) {
            foreach (item : inputs.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                uint iid = (uint)(obj.get_int("id") ?? 0);
                String name = obj.get_string("name") ?? string::tformat("in_%d", (int)iid);
                String ts = obj.get_string("type") ?? "fx";
                graph::NodeId nid = add_node_with_id(g, graph::NodeKind.NK_INPUT, name, iid);
                int idx = g.find_node_idx(nid);
                if (idx >= 0) g.node_at((usz)idx).vtype = vtype_from_name(ts);
                if (ref_count < 128) { ref_names[ref_count] = name; ref_ids[ref_count] = nid; ref_count++; }
            }
        }
    }

    // Nodes (computed + constants)
    Object*? nodes_opt = root.get("nodes");
    if (try nodes = nodes_opt) {
        if (nodes.is_array()) {
            foreach (item : nodes.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                String name = obj.get_string("id") ?? "";
                String op = obj.get_string("op") ?? "CONST";
                graph::NodeKind kind = kind_from_op_name(op);
                String label = name.len > 0 ? name : op;
                graph::NodeId nid = g.add_node(kind, label, 0, 0);
                int idx = g.find_node_idx(nid);
                if (idx >= 0) {
                    Node* nn = g.node_at((usz)idx);
                    if (kind == graph::NodeKind.NK_CONST) {
                        double val = obj.get_float("value") ?? 0.0;
                        nn.vtype = 0; // FX16
                        nn.param0 = (int)(val * 65536.0);
                    } else {
                        String an = obj.get_string("a") ?? "";
                        String bn = obj.get_string("b") ?? "";
                        String cn = obj.get_string("c") ?? "";
                        String[3] in_names = { an, bn, cn };
                        for (int k = 0; k < 3; k++) {
                            if (in_names[k].len == 0) continue;
                            int ri = ref_find(ref_names, ref_ids, ref_count, in_names[k]);
                            if (ri < 0) continue;
                            if ((usz)k >= (usz)nn.inputs.len()) continue;
                            graph::NodeId from_id = ref_ids[ri];
                            int fi = g.find_node_idx(from_id);
                            if (fi < 0) continue;
                            graph::Node* from_n = g.node_at((usz)fi);
                            g.add_link(from_id, from_n.outputs.get(0), nid, nn.inputs.get((sz)k));
                        }
                    }
                }
                if (ref_count < 128) { ref_names[ref_count] = name; ref_ids[ref_count] = nid; ref_count++; }
            }
        }
    }

    // Outputs
    if (try outputs = outputs_opt) {
        if (outputs.is_array()) {
            foreach (item : outputs.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                uint oid = (uint)(obj.get_int("id") ?? 0);
                String name = obj.get_string("name") ?? string::tformat("out_%d", (int)oid);
                String src = obj.get_string("src") ?? "";
                graph::NodeId nid = add_node_with_id(g, graph::NodeKind.NK_OUTPUT, name, oid);
                int ri = ref_find(ref_names, ref_ids, ref_count, src);
                if (ri >= 0) {
                    int fi = g.find_node_idx(ref_ids[ri]);
                    int ti = g.find_node_idx(nid);
                    if (fi >= 0 && ti >= 0) {
                        graph::Node* from_n = g.node_at((usz)fi);
                        Node* to_n = g.node_at((usz)ti);
                        g.add_link(ref_ids[ri], from_n.outputs.get(0), nid, to_n.inputs.get(0));
                    }
                }
            }
        }
    }

    mem::free(ref_names.ptr);
    mem::free(ref_ids.ptr);
    return true;
}

fn bool load_editor_graph_object(graph::Graph* g, Object* root) {
    Object*? nodes_opt = root.get("nodes");
    if (try nodes = nodes_opt) {
        if (nodes.is_array()) {
            foreach (item : nodes.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                uint id = (uint)(obj.get_int("id") ?? 0);
                String kind = obj.get_string("kind") ?? "const";
                String label = obj.get_string("label") ?? kind;
                double x = obj.get_float("x") ?? 0.0;
                double y = obj.get_float("y") ?? 0.0;
                int p0 = (int)(obj.get_int("p0") ?? 0);
                int p1 = (int)(obj.get_int("p1") ?? 0);
                int p2 = (int)(obj.get_int("p2") ?? 0);
                int fl = (int)(obj.get_int("flags") ?? 0);
                int vt = (int)(obj.get_int("vt") ?? 0);
                int tc = (int)(obj.get_int("tc") ?? 0);
                graph::NodeKind nk = kind_from_name(kind);
                uint nid = g.add_node(nk, label, (float)x, (float)y);
                int idx = g.find_node_idx(nid);
                if (idx >= 0) {
                    Node* nn = g.node_at((usz)idx);
                    nn.param0 = p0;
                    nn.param1 = p1;
                    nn.param2 = p2;
                    nn.flags = fl;
                    nn.vtype = (ushort)vt;
                    if (tc > 0) {
                        if (tc > 8) tc = 8;
                        nn.table_count = tc;
                        Object*? tx_opt = obj.get("tx");
                        if (try tx = tx_opt) {
                            for (int k = 0; k < tc && k < (int)tx.len(); k++) {
                                nn.table_x[k] = (int)(tx.get_int_at((sz)k) ?? 0);
                            }
                        }
                        Object*? ty_opt = obj.get("ty");
                        if (try ty = ty_opt) {
                            for (int k = 0; k < tc && k < (int)ty.len(); k++) {
                                nn.table_y[k] = (int)(ty.get_int_at((sz)k) ?? 0);
                            }
                        }
                    }
                    if (id != 0) {
                        nn.id = id;
                        for (usz pi = 0; pi < (usz)g.ports.len(); pi++) {
                            graph::Port* pp = g.port_at(pi);
                            if (pp.node == nid) pp.node = id;
                        }
                    }
                }
                if (id >= g.next_node) g.next_node = id + 1;
            }
        }
    }

    Object*? links_opt = root.get("links");
    if (try links = links_opt) {
        if (links.is_array()) {
            foreach (item : links.array) {
                Object* obj = item;
                if (!obj.is_map()) continue;
                uint from_node = (uint)(obj.get_int("from_node") ?? 0);
                uint from_out = (uint)(obj.get_int("from_out") ?? 0);
                uint to_node = (uint)(obj.get_int("to_node") ?? 0);
                uint to_in = (uint)(obj.get_int("to_in") ?? 0);
                int fi = g.find_node_idx(from_node);
                int ti = g.find_node_idx(to_node);
                if (fi < 0 || ti < 0) continue;
                graph::Node from_n = g.nodes.get((sz)fi);
                graph::Node to_n = g.nodes.get((sz)ti);
                if ((usz)from_out >= (usz)from_n.outputs.len() || (usz)to_in >= (usz)to_n.inputs.len()) continue;
                g.add_link(from_node, from_n.outputs.get((sz)from_out), to_node, to_n.inputs.get((sz)to_in));
            }
        }
    }
    return true;
}

fn bool load_graph_from_json(graph::Graph* g, String json_text) {
    Object*? root_opt = json::tparse(json_text);
    if (catch err = root_opt) return false;
    Object* root = root_opt;
    if (!root.is_map()) return false;

    g.free();
    g.init(mem);

    if (looks_like_compiler_graph(root)) {
        return load_compiler_graph_object(g, root);
    }
    return load_editor_graph_object(g, root);
}

fn graph::NodeKind kind_from_name(String name) {
    if (name == "input") return graph::NodeKind.NK_INPUT;
    if (name == "output") return graph::NodeKind.NK_OUTPUT;
    if (name == "const") return graph::NodeKind.NK_CONST;
    if (name == "const_i32") return graph::NodeKind.NK_CONST_I32;
    if (name == "add") return graph::NodeKind.NK_ADD;
    if (name == "sub") return graph::NodeKind.NK_SUB;
    if (name == "mul") return graph::NodeKind.NK_MUL;
    if (name == "div") return graph::NodeKind.NK_DIV;
    if (name == "neg") return graph::NodeKind.NK_NEG;
    if (name == "abs") return graph::NodeKind.NK_ABS;
    if (name == "mod") return graph::NodeKind.NK_MOD;
    if (name == "in_range") return graph::NodeKind.NK_IN_RANGE;
    if (name == "scale") return graph::NodeKind.NK_SCALE;
    if (name == "min") return graph::NodeKind.NK_MIN;
    if (name == "max") return graph::NodeKind.NK_MAX;
    if (name == "clamp") return graph::NodeKind.NK_CLAMP;
    if (name == "cmp_eq") return graph::NodeKind.NK_CMP_EQ;
    if (name == "cmp_ne") return graph::NodeKind.NK_CMP_NE;
    if (name == "cmp_lt") return graph::NodeKind.NK_CMP_LT;
    if (name == "cmp_le") return graph::NodeKind.NK_CMP_LE;
    if (name == "cmp_gt") return graph::NodeKind.NK_CMP_GT;
    if (name == "cmp_ge") return graph::NodeKind.NK_CMP_GE;
    if (name == "xor") return graph::NodeKind.NK_XOR;
    if (name == "and") return graph::NodeKind.NK_AND;
    if (name == "or") return graph::NodeKind.NK_OR;
    if (name == "not") return graph::NodeKind.NK_NOT;
    if (name == "mux") return graph::NodeKind.NK_MUX;
    if (name == "hyst") return graph::NodeKind.NK_HYST;
    if (name == "edge_rise") return graph::NodeKind.NK_EDGE_RISE;
    if (name == "edge_fall") return graph::NodeKind.NK_EDGE_FALL;
    if (name == "delay_on") return graph::NodeKind.NK_DELAY_ON;
    if (name == "delay_off") return graph::NodeKind.NK_DELAY_OFF;
    if (name == "sr_latch") return graph::NodeKind.NK_SR_LATCH;
    if (name == "lpf") return graph::NodeKind.NK_LPF;
    if (name == "changed") return graph::NodeKind.NK_CHANGED;
    if (name == "flash") return graph::NodeKind.NK_FLASH;
    if (name == "pulse") return graph::NodeKind.NK_PULSE;
    if (name == "slew") return graph::NodeKind.NK_SLEW;
    if (name == "min_hold") return graph::NodeKind.NK_MIN_HOLD;
    if (name == "max_hold") return graph::NodeKind.NK_MAX_HOLD;
    if (name == "counter") return graph::NodeKind.NK_COUNTER;
    if (name == "timer_us") return graph::NodeKind.NK_TIMER_US;
    if (name == "toggle") return graph::NodeKind.NK_TOGGLE;
    if (name == "add_i32") return graph::NodeKind.NK_ADD_I32;
    if (name == "sub_i32") return graph::NodeKind.NK_SUB_I32;
    if (name == "mul_i32") return graph::NodeKind.NK_MUL_I32;
    if (name == "div_i32") return graph::NodeKind.NK_DIV_I32;
    if (name == "mod_i32") return graph::NodeKind.NK_MOD_I32;
    if (name == "shl") return graph::NodeKind.NK_SHL;
    if (name == "shr") return graph::NodeKind.NK_SHR;
    if (name == "bit_and") return graph::NodeKind.NK_BIT_AND;
    if (name == "bit_or") return graph::NodeKind.NK_BIT_OR;
    if (name == "bit_xor") return graph::NodeKind.NK_BIT_XOR;
    if (name == "bit_not") return graph::NodeKind.NK_BIT_NOT;
    if (name == "clamp_i32") return graph::NodeKind.NK_CLAMP_I32;
    if (name == "i32_to_fx") return graph::NodeKind.NK_I32_TO_FX;
    if (name == "fx_to_i32") return graph::NodeKind.NK_FX_TO_I32;
    if (name == "cmp_lt_i32") return graph::NodeKind.NK_CMP_LT_I32;
    if (name == "cmp_eq_i32") return graph::NodeKind.NK_CMP_EQ_I32;
    if (name == "table1d") return graph::NodeKind.NK_TABLE1D;
    if (name == "const_u32") return graph::NodeKind.NK_CONST_U32;
    if (name == "add_u32") return graph::NodeKind.NK_ADD_U32;
    if (name == "sub_u32") return graph::NodeKind.NK_SUB_U32;
    if (name == "mul_u32") return graph::NodeKind.NK_MUL_U32;
    if (name == "div_u32") return graph::NodeKind.NK_DIV_U32;
    if (name == "mod_u32") return graph::NodeKind.NK_MOD_U32;
    if (name == "shl_u32") return graph::NodeKind.NK_SHL_U32;
    if (name == "shr_u32") return graph::NodeKind.NK_SHR_U32;
    if (name == "bit_and_u32") return graph::NodeKind.NK_BIT_AND_U32;
    if (name == "bit_or_u32") return graph::NodeKind.NK_BIT_OR_U32;
    if (name == "bit_xor_u32") return graph::NodeKind.NK_BIT_XOR_U32;
    if (name == "bit_not_u32") return graph::NodeKind.NK_BIT_NOT_U32;
    if (name == "clamp_u32") return graph::NodeKind.NK_CLAMP_U32;
    if (name == "u32_to_fx") return graph::NodeKind.NK_U32_TO_FX;
    if (name == "fx_to_u32") return graph::NodeKind.NK_FX_TO_U32;
    if (name == "cmp_lt_u32") return graph::NodeKind.NK_CMP_LT_U32;
    if (name == "cmp_eq_u32") return graph::NodeKind.NK_CMP_EQ_U32;
    return graph::NodeKind.NK_CONST;
}
