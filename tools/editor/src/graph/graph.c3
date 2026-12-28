module ccvm_editor::graph;
import std::collections::list;

alias NodeId = uint;
alias PortId = uint;
alias LinkId = uint;

enum PortKind : char { PORT_IN, PORT_OUT }

struct Port {
    PortId id;
    NodeId node;
    PortKind kind;
    String name;
    ushort type;
}

struct Link {
    LinkId id;
    NodeId from_node;
    PortId from_port;
    NodeId to_node;
    PortId to_port;
}

enum NodeKind : char {
    NK_INPUT,
    NK_OUTPUT,
    NK_CONST,
    NK_CONST_I32,
    NK_ADD,
    NK_SUB,
    NK_MUL,
    NK_DIV,
    NK_NEG,
    NK_ABS,
    NK_MIN,
    NK_MAX,
    NK_CLAMP,
    NK_SCALE,
    NK_MOD,
    NK_IN_RANGE,
    NK_CMP_EQ,
    NK_CMP_NE,
    NK_CMP_LT,
    NK_CMP_LE,
    NK_CMP_GT,
    NK_CMP_GE,
    NK_AND,
    NK_OR,
    NK_XOR,
    NK_NOT,
    NK_MUX,
    NK_HYST,
    NK_EDGE_RISE,
    NK_EDGE_FALL,
    NK_DELAY_ON,
    NK_DELAY_OFF,
    NK_SR_LATCH,
    NK_TOGGLE,
    NK_LPF,
    NK_CHANGED,
    NK_FLASH,
    NK_PULSE,
    NK_SLEW,
    NK_MIN_HOLD,
    NK_MAX_HOLD,
    NK_COUNTER,
    NK_TIMER_US,
    NK_ADD_I32,
    NK_SUB_I32,
    NK_MUL_I32,
    NK_DIV_I32,
    NK_MOD_I32,
    NK_SHL,
    NK_SHR,
    NK_BIT_AND,
    NK_BIT_OR,
    NK_BIT_XOR,
    NK_BIT_NOT,
    NK_CLAMP_I32,
    NK_I32_TO_FX,
    NK_FX_TO_I32,
    NK_CMP_LT_I32,
    NK_CMP_EQ_I32,
    NK_TABLE1D,
    NK_CONST_U32,
    NK_ADD_U32,
    NK_SUB_U32,
    NK_MUL_U32,
    NK_DIV_U32,
    NK_MOD_U32,
    NK_SHL_U32,
    NK_SHR_U32,
    NK_BIT_AND_U32,
    NK_BIT_OR_U32,
    NK_BIT_XOR_U32,
    NK_BIT_NOT_U32,
    NK_CLAMP_U32,
    NK_U32_TO_FX,
    NK_FX_TO_U32,
    NK_CMP_LT_U32,
    NK_CMP_EQ_U32,
}

struct Node {
    NodeId id;
    NodeKind kind;
    String label;
    float x;
    float y;
    float w;
    float h;
    List{PortId} inputs;
    List{PortId} outputs;
    int param0;
    int param1;
    int param2;
    int[8] table_x;
    int[8] table_y;
    int table_count;
    int flags;
    ushort vtype; // 0=f32, 1=i32, 2=u32 (authored type for Input/Const)
    int rank;
}

struct Graph {
    List{Node} nodes;
    List{Port} ports;
    List{Link} links;
    NodeId next_node;
    PortId next_port;
    LinkId next_link;
}

fn void Graph.init(&self, Allocator alloc) {
    self.nodes.init(alloc);
    self.ports.init(alloc);
    self.links.init(alloc);
    self.next_node = 1;
    self.next_port = 1;
    self.next_link = 1;
}

fn void Graph.free(&self) {
    for (usz i = 0; i < (usz)self.nodes.len(); i++) {
        Node* n = &self.nodes[(sz)i];
        n.inputs.free();
        n.outputs.free();
        if (n.label.len > 0) { mem::free(n.label.ptr); }
    }
    self.nodes.free();
    self.ports.free();
    self.links.free();
}

fn void Graph.auto_layout(&self) {
    // Layered topo layout: depth by longest path from sources (POC-style).
    usz count = (usz)self.nodes.len();
    if (count == 0) return;

    // topo order via Kahn
    int[] indeg = mem::new_array(int, (sz)count);
    for (usz i = 0; i < count; i++) indeg[i] = 0;
    for (usz i = 0; i < (usz)self.links.len(); i++) {
        Link l = self.links.get((sz)i);
        int ti = self.find_node_idx(l.to_node);
        if (ti >= 0) indeg[ti]++;
    }

    // order list
    List{NodeId} order;
    order.init(self.nodes.allocator);
    // queue all zero-indegree
    bool[] queued = mem::new_array(bool, (sz)count);
    for (usz i = 0; i < count; i++) queued[i] = false;
    for (usz i = 0; i < count; i++) {
        if (indeg[i] == 0) { order.push(self.nodes.get((sz)i).id); queued[i] = true; }
    }
    // simple repeated pass (Kahn) - O(n^2) but graphs small
    bool progress = true;
    int guard = 0;
    while (progress && (usz)order.len() < count && guard < 100000) {
        progress = false;
        guard++;
        for (usz i = 0; i < count; i++) {
            if (queued[i]) continue;
            // all predecessors queued?
            Node n = self.nodes.get((sz)i);
            bool ready = true;
            for (usz j = 0; j < (usz)self.links.len(); j++) {
                Link l = self.links.get((sz)j);
                if (l.to_node != n.id) continue;
                int fi = self.find_node_idx(l.from_node);
                if (fi >= 0 && !queued[fi]) { ready = false; break; }
            }
            if (ready) {
                order.push(n.id);
                queued[i] = true;
                progress = true;
            }
        }
    }
    // append any remaining (cycles) in id order
    for (usz i = 0; i < count; i++) {
        if (!queued[i]) { order.push(self.nodes.get((sz)i).id); queued[i] = true; }
    }

    // depth by longest path
    int[] depth = mem::new_array(int, (sz)count);
    for (usz i = 0; i < count; i++) depth[i] = 0;
    for (usz oi = 0; oi < (usz)order.len(); oi++) {
        NodeId nid = order.get((sz)oi);
        int ni = self.find_node_idx(nid);
        if (ni < 0) continue;
        int d = depth[ni];
        for (usz li = 0; li < (usz)self.links.len(); li++) {
            Link l = self.links.get((sz)li);
            if (l.from_node != nid) continue;
            int ti = self.find_node_idx(l.to_node);
            if (ti >= 0) {
                int nd = d + 1;
                if (nd > depth[ti]) depth[ti] = nd;
            }
        }
    }

    int max_depth = 0;
    for (usz i = 0; i < count; i++) if (depth[i] > max_depth) max_depth = depth[i];

    int[] col_row = mem::new_array(int, (sz)(max_depth + 1));
    for (int r = 0; r <= max_depth; r++) col_row[r] = 0;

    float x0 = 60.0f;
    float y0 = 60.0f;
    float x_gap = 380.0f;
    float y_gap = 180.0f;

    for (usz i = 0; i < count; i++) {
        int d = depth[i];
        int row = col_row[d];
        self.nodes[(sz)i].x = x0 + (float)d * x_gap;
        self.nodes[(sz)i].y = y0 + (float)row * y_gap;
        self.nodes[(sz)i].rank = d;
        col_row[d] = row + 1;
    }

    mem::free(indeg);
    mem::free(queued);
    mem::free(depth);
    mem::free(col_row);
    order.free();
}

fn Node* Graph.node_at(&self, usz idx) {
    return &self.nodes[(sz)idx];
}
fn Port* Graph.port_at(&self, usz idx) {
    return &self.ports[(sz)idx];
}

fn int Graph.find_node_idx(&self, NodeId id) {
    for (usz i = 0; i < (usz)self.nodes.len(); i++) {
        if (self.nodes.get((sz)i).id == id) return (int)i;
    }
    return -1;
}
fn PortId Graph.add_port(&self, NodeId node, PortKind kind, String name, ushort type) {
    Port p;
    p.id = self.next_port++;
    p.node = node;
    p.kind = kind;
    p.name = name;
    p.type = type;
    self.ports.push(p);
    return p.id;
}

fn NodeId Graph.add_node(&self, NodeKind kind, String label, float x, float y) {
    Node n;
    n.id = self.next_node++;
    n.kind = kind;
    n.label = label.copy(self.nodes.allocator);
    n.x = x; n.y = y;
    n.w = 300; n.h = 120;
    n.inputs.init(self.nodes.allocator);
    n.outputs.init(self.nodes.allocator);
    n.param0 = 0;
    n.param1 = 0;
    n.param2 = 0;
    n.table_count = 0;
    n.flags = 0;
    n.vtype = 0;
    NodeId id = n.id;
    switch (kind) {
        case NK_INPUT:
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
        case NK_OUTPUT:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
        case NK_CONST:
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 70;
        case NK_ADD:
        case NK_SUB:
        case NK_MUL:
        case NK_DIV:
        case NK_MIN:
        case NK_MAX:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
        case NK_CLAMP:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "lo", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "hi", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 100;
        case NK_CMP_GT:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_AND:
        case NK_OR:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_NOT:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.h = 70;
        case NK_MUX:
            n.inputs.push(self.add_port(id, PORT_IN, "cond", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 100;
        case NK_HYST:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.param0 = 2 * 65536;
            n.param1 = -2 * 65536;
            n.flags = 1; // polarity high
            n.h = 90;
        case NK_EDGE_RISE:
        case NK_EDGE_FALL:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.h = 90;
        case NK_DELAY_ON:
        case NK_DELAY_OFF:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.param0 = 100000; // 100 ms in us
            n.h = 90;
        case NK_SR_LATCH:
            n.inputs.push(self.add_port(id, PORT_IN, "set", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "reset", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_TOGGLE:
            n.inputs.push(self.add_port(id, PORT_IN, "trig", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "set", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "reset", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_LPF:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.param0 = 100000; // tau_us (100 ms)
            n.h = 90;
        case NK_NEG:
        case NK_ABS:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 70;
        case NK_SCALE:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.param0 = 1 * 65536;
            n.h = 90;
        case NK_MOD:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
        case NK_IN_RANGE:
            n.inputs.push(self.add_port(id, PORT_IN, "x", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "lo", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "hi", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_SLEW:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.param0 = 1 * 65536;
            n.param1 = 1 * 65536;
            n.h = 90;
        case NK_MIN_HOLD:
        case NK_MAX_HOLD:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "reset", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 90;
        case NK_COUNTER:
            n.inputs.push(self.add_port(id, PORT_IN, "inc", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "dec", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "reset", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 1));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 1));
        case NK_TIMER_US:
            n.inputs.push(self.add_port(id, PORT_IN, "run", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "reset", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "init", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 90;
        case NK_CONST_I32:
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 1));
            n.h = 70;
        case NK_CMP_EQ:
        case NK_CMP_NE:
        case NK_CMP_LT:
        case NK_CMP_LE:
        case NK_CMP_GE:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_XOR:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 3));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_CHANGED:
            n.inputs.push(self.add_port(id, PORT_IN, "in", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.param0 = 1 * 65536;
            n.param1 = 100000; // 100 ms
            n.h = 90;
        case NK_ADD_I32:
        case NK_SUB_I32:
        case NK_MUL_I32:
        case NK_DIV_I32:
        case NK_MOD_I32:
        case NK_SHL:
        case NK_SHR:
        case NK_BIT_AND:
        case NK_BIT_OR:
        case NK_BIT_XOR:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 1));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 1));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 1));
        case NK_BIT_NOT:
        case NK_I32_TO_FX:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 1));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 1));
            n.h = 70;
        case NK_FX_TO_I32:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 1));
            n.h = 70;
        case NK_CLAMP_I32:
            n.inputs.push(self.add_port(id, PORT_IN, "x", 1));
            n.inputs.push(self.add_port(id, PORT_IN, "lo", 1));
            n.inputs.push(self.add_port(id, PORT_IN, "hi", 1));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 1));
        case NK_CMP_LT_I32:
        case NK_CMP_EQ_I32:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 1));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 1));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_TABLE1D:
            n.inputs.push(self.add_port(id, PORT_IN, "x", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.table_count = 3;
            n.table_x[0] = 0; n.table_y[0] = 0;
            n.table_x[1] = 1 * 65536; n.table_y[1] = 1 * 65536;
            n.table_x[2] = 2 * 65536; n.table_y[2] = 2 * 65536;
            n.h = 90;
        case NK_CONST_U32:
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 2));
            n.h = 70;
        case NK_ADD_U32:
        case NK_SUB_U32:
        case NK_MUL_U32:
        case NK_DIV_U32:
        case NK_MOD_U32:
        case NK_SHL_U32:
        case NK_SHR_U32:
        case NK_BIT_AND_U32:
        case NK_BIT_OR_U32:
        case NK_BIT_XOR_U32:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 2));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 2));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 2));
        case NK_BIT_NOT_U32:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 2));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 2));
            n.h = 70;
        case NK_CLAMP_U32:
            n.inputs.push(self.add_port(id, PORT_IN, "x", 2));
            n.inputs.push(self.add_port(id, PORT_IN, "lo", 2));
            n.inputs.push(self.add_port(id, PORT_IN, "hi", 2));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 2));
        case NK_U32_TO_FX:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 2));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 0));
            n.h = 70;
        case NK_FX_TO_U32:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 0));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 2));
            n.h = 70;
        case NK_CMP_LT_U32:
        case NK_CMP_EQ_U32:
            n.inputs.push(self.add_port(id, PORT_IN, "a", 2));
            n.inputs.push(self.add_port(id, PORT_IN, "b", 2));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
        case NK_FLASH:
            n.inputs.push(self.add_port(id, PORT_IN, "enable", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.param0 = 100000;
            n.param1 = 100000;
            n.h = 90;
        case NK_PULSE:
            n.inputs.push(self.add_port(id, PORT_IN, "trig", 3));
            n.outputs.push(self.add_port(id, PORT_OUT, "out", 3));
            n.param0 = 100000;
            n.param1 = 100000;
            n.param2 = 1;
            n.flags = 2; // rising edge trigger by default
            n.h = 90;
    }
    int rows = (int)n.inputs.len() > (int)n.outputs.len() ? (int)n.inputs.len() : (int)n.outputs.len();
    if (rows < 1) rows = 1;
    n.h = 56.0f + (float)rows * 40.0f; // 56 = title band + padding before first port
    self.nodes.push(n);
    return id;
}

fn LinkId Graph.add_link(&self, NodeId from_node, PortId from_port, NodeId to_node, PortId to_port) {
    if (from_node == to_node) return 0;
    if (self.find_node_idx(from_node) < 0 || self.find_node_idx(to_node) < 0) return 0;
    // Replace any existing link into this input (single driver).
    for (usz i = 0; i < (usz)self.links.len(); i++) {
        Link l = self.links.get((sz)i);
        if (l.to_port == to_port) {
            self.links.remove_at((sz)i);
            break;
        }
    }
    Link l;
    l.id = self.next_link++;
    l.from_node = from_node; l.from_port = from_port;
    l.to_node = to_node; l.to_port = to_port;
    self.links.push(l);
    return l.id;
}

fn void Graph.remove_link(&self, LinkId id) {
    for (usz i = 0; i < (usz)self.links.len(); i++) {
        if (self.links.get((sz)i).id == id) { self.links.remove_at((sz)i); return; }
    }
}

fn void Graph.remove_node(&self, NodeId id) {
    // remove links touching node
    int i = (int)self.links.len() - 1;
    while (i >= 0) {
        Link l = self.links.get((sz)i);
        if (l.from_node == id || l.to_node == id) self.links.remove_at((sz)i);
        i--;
    }
    // remove ports
    i = (int)self.ports.len() - 1;
    while (i >= 0) {
        if (self.ports.get((sz)i).node == id) self.ports.remove_at((sz)i);
        i--;
    }
    // remove node
    for (usz j = 0; j < (usz)self.nodes.len(); j++) {
        if (self.nodes.get((sz)j).id == id) {
            Node* n = &self.nodes[(sz)j];
            n.inputs.free();
            n.outputs.free();
            if (n.label.len > 0) { mem::free(n.label.ptr); }
            self.nodes.remove_at((sz)j);
            return;
        }
    }
}
