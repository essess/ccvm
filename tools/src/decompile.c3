module ccvmtool;
import std::io;
import std::io::file;
import std::collections::list;

const uint MAGIC = 0x4343564Du; // "CCVM"
const uint VERSION = 3;

struct Header {
    uint magic;
    uint version;
    ushort instr_count;
    ushort slot_count;
    ushort state_words;
    ushort const_count;
    ushort input_count;
    ushort output_count;
    ushort table_count;
    ushort reserved;
}

struct Instr {
    ushort op;
    ushort dst;
    ushort a;
    ushort b;
    ushort c;
    ushort flags;
}

struct IoDesc {
    uint id;
    ushort slot;
    ushort type;
}

fn String op_name(ushort op) {
    switch (op) {
        case 0: return "END";
        case 1: return "CONST";
        case 2: return "LOAD_INPUT";
        case 3: return "STORE_OUTPUT";
        case 4: return "ADD";
        case 5: return "SUB";
        case 6: return "MUL";
        case 7: return "DIV";
        case 8: return "NEG";
        case 9: return "ABS";
        case 10: return "MIN";
        case 11: return "MAX";
        case 12: return "CLAMP";
        case 13: return "SCALE";
        case 14: return "CMP_EQ";
        case 15: return "CMP_NE";
        case 16: return "CMP_LT";
        case 17: return "CMP_LE";
        case 18: return "CMP_GT";
        case 19: return "CMP_GE";
        case 20: return "AND";
        case 21: return "OR";
        case 22: return "XOR";
        case 23: return "NOT";
        case 24: return "MUX";
        case 25: return "HYST";
        case 26: return "EDGE_RISE";
        case 27: return "EDGE_FALL";
        case 28: return "DELAY_ON";
        case 29: return "DELAY_OFF";
        case 30: return "SR_LATCH";
        case 31: return "TOGGLE";
        case 32: return "PULSE";
        case 33: return "FLASH";
        case 34: return "CHANGED";
        case 35: return "TABLE1D";
        case 36: return "TABLE2D";
        case 37: return "ADD_I32";
        case 38: return "SUB_I32";
        case 39: return "MUL_I32";
        case 40: return "CMP_LT_I32";
        case 41: return "CMP_EQ_I32";
        case 42: return "I32_TO_FX";
        case 43: return "FX_TO_I32";
        case 44: return "MOD";
        case 45: return "DIV_I32";
        case 46: return "MOD_I32";
        case 47: return "SHL";
        case 48: return "SHR";
        case 49: return "BIT_AND";
        case 50: return "BIT_OR";
        case 51: return "BIT_XOR";
        case 52: return "BIT_NOT";
        case 53: return "CLAMP_I32";
        case 54: return "IN_RANGE";
        case 55: return "SLEW";
        case 56: return "MIN_HOLD";
        case 57: return "MAX_HOLD";
        case 58: return "COUNTER";
        case 59: return "TIMER_US";
        case 60: return "LPF_1P";
        case 61: return "INIT_STATE";
        case 62: return "DIV_U32";
        case 63: return "MOD_U32";
        case 64: return "SHR_U32";
        case 65: return "CMP_LT_U32";
        case 66: return "CLAMP_U32";
        case 67: return "U32_TO_FX";
        case 68: return "FX_TO_U32";
        case 69: return "FX_SHL";
        case 70: return "FX_SHR";
        case 71: return "FX_MUL_SHIFT";
        case 72: return "FX_DIV_SHIFT";
        default: return "UNKNOWN";
    }
}

fn String type_name(ushort t) {
    switch (t) {
        case 0: return "fx";
        case 1: return "i32";
        case 2: return "u32";
        case 3: return "bool";
        case 4: return "fx8";
        case 5: return "fx24";
        default: return "?";
    }
}

fn uint align4(uint n) => (n + 3u) & ~3u;

fn ushort read_u16(char[] buf, usz off) {
    return (ushort)(buf[off] & 0xFF) | ((ushort)(buf[off + 1] & 0xFF) << 8);
}

fn uint read_u32(char[] buf, usz off) {
    return (uint)(buf[off] & 0xFF)
         | ((uint)(buf[off + 1] & 0xFF) << 8)
         | ((uint)(buf[off + 2] & 0xFF) << 16)
         | ((uint)(buf[off + 3] & 0xFF) << 24);
}

fn uint read_bits(char[] buf, usz off) {
    return read_u32(buf, off);
}

fn Header read_header(char[] buf) {
    Header h;
    h.magic = read_u32(buf, 0);
    h.version = read_u32(buf, 4);
    h.instr_count = read_u16(buf, 8);
    h.slot_count = read_u16(buf, 10);
    h.state_words = read_u16(buf, 12);
    h.const_count = read_u16(buf, 14);
    h.input_count = read_u16(buf, 16);
    h.output_count = read_u16(buf, 18);
    h.table_count = read_u16(buf, 20);
    h.reserved = read_u16(buf, 22);
    return h;
}

fn Instr read_instr(char[] buf, usz off) {
    Instr ins;
    ins.op = read_u16(buf, off);
    ins.dst = read_u16(buf, off + 2);
    ins.a = read_u16(buf, off + 4);
    ins.b = read_u16(buf, off + 6);
    ins.c = read_u16(buf, off + 8);
    ins.flags = read_u16(buf, off + 10);
    return ins;
}

fn IoDesc read_io(char[] buf, usz off) {
    IoDesc d;
    d.id = read_u32(buf, off);
    d.slot = read_u16(buf, off + 4);
    d.type = read_u16(buf, off + 6);
    return d;
}

fn void run_decompile(String[] args) {
    if (args.len < 3) {
        io::eprintfn("decompile: missing file");
        return;
    }
    String path = args[2];
    bool json = false;
    bool dot = false;
    for (usz i = 3; i < args.len; i++) {
        if (args[i] == "--json") json = true;
        if (args[i] == "--dot") dot = true;
    }
    if (dot) {
        run_dot(args);
        return;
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
    if (h.magic != MAGIC) {
        io::eprintfn("bad magic: 0x%08x", h.magic);
        return;
    }
    if (h.version != VERSION) {
        io::eprintfn("unsupported version: %d", h.version);
        return;
    }

    usz off = 24;
    // instructions
    Instr[] instrs = mem::new_array(Instr, h.instr_count);
    for (usz i = 0; i < h.instr_count; i++) {
        instrs[i] = read_instr(data, off + i * 12);
    }
    off = align4((uint)(off + (usz)h.instr_count * 12));

    // consts
    uint[] consts = mem::new_array(uint, h.const_count);
    for (usz i = 0; i < h.const_count; i++) {
        consts[i] = read_bits(data, off + i * 4);
    }
    off = off + (usz)h.const_count * 4;

    // inputs
    IoDesc[] inputs = mem::new_array(IoDesc, h.input_count);
    for (usz i = 0; i < h.input_count; i++) {
        inputs[i] = read_io(data, off + i * 8);
    }
    off = align4((uint)(off + (usz)h.input_count * 8));

    // outputs
    IoDesc[] outputs = mem::new_array(IoDesc, h.output_count);
    for (usz i = 0; i < h.output_count; i++) {
        outputs[i] = read_io(data, off + i * 8);
    }
    off = align4((uint)(off + (usz)h.output_count * 8));

    if (json) {
        emit_json(h, instrs, consts, inputs, outputs, data);
    } else {
        emit_text(h, instrs, consts, inputs, outputs);
    }
}

fn ushort state_words_for_op(ushort op) {
    switch (op) {
        case 25: return 1; // HYST
        case 26: return 1; // EDGE_RISE
        case 27: return 1; // EDGE_FALL
        case 28: return 2; // DELAY_ON
        case 29: return 2; // DELAY_OFF
        case 30: return 1; // SR_LATCH
        case 31: return 2; // TOGGLE
        case 32: return 4; // PULSE
        case 33: return 2; // FLASH
        case 34: return 4; // CHANGED
        default: return 0;
    }
}

fn void emit_text(Header h, Instr[] instrs, uint[] consts, IoDesc[] inputs, IoDesc[] outputs) {
    io::printfn("CCVM program (format v%d, %d slot words, %d state words)", h.version, h.slot_count, h.state_words);
    io::printfn("  instrs: %d  consts: %d  inputs: %d  outputs: %d  tables: %d",
        h.instr_count, h.const_count, h.input_count, h.output_count, h.table_count);
    io::printfn("  slots: %d total (%d input-mapped, %d output-mapped)", h.slot_count, h.input_count, h.output_count);

    io::printn("");
    io::printn("inputs:");
    foreach (i, in : inputs) {
        io::printfn("  [%d] id=%d type=%s slot=%d", i, in.id, type_name(in.type), in.slot);
    }

    io::printn("");
    io::printn("outputs:");
    foreach (i, out : outputs) {
        io::printfn("  [%d] id=%d type=%s slot=%d", i, out.id, type_name(out.type), out.slot);
    }

    io::printn("");
    io::printn("consts:");
    foreach (i, c : consts) {
        io::printfn("  [%d] 0x%08x", i, c);
    }

    io::printn("");
    io::printn("instrs:");
    foreach (i, ins : instrs) {
        ushort sw = state_words_for_op(ins.op);
        if (sw > 0) {
            io::printfn("  %d: %-10s dst=%d a=%d b=%d c=%d flags=%d  [state=%d words @%d]", i, op_name(ins.op), ins.dst, ins.a, ins.b, ins.c, ins.flags, sw, ins.a);
        } else {
            io::printfn("  %d: %-10s dst=%d a=%d b=%d c=%d flags=%d", i, op_name(ins.op), ins.dst, ins.a, ins.b, ins.c, ins.flags);
        }
    }
}

fn void emit_json(Header h, Instr[] instrs, uint[] consts, IoDesc[] inputs, IoDesc[] outputs, char[] raw) {
    io::print("{\"magic\":\"CCVM\",\"version\":");
    io::printf("%d", h.version);
    io::printf(",\"slot_count\":%d,\"state_words\":%d", h.slot_count, h.state_words);

    io::print(",\"inputs\":[");
    foreach (i, in : inputs) {
        if (i > 0) io::print(",");
        io::printf("{\"id\":%d,\"type\":\"%s\",\"slot\":%d}", in.id, type_name(in.type), in.slot);
    }
    io::print("]");

    io::print(",\"outputs\":[");
    foreach (i, out : outputs) {
        if (i > 0) io::print(",");
        io::printf("{\"id\":%d,\"type\":\"%s\",\"slot\":%d}", out.id, type_name(out.type), out.slot);
    }
    io::print("]");

    io::print(",\"consts\":[");
    foreach (i, c : consts) {
        if (i > 0) io::print(",");
        io::printf("%d", c);
    }
    io::print("]");

    io::print(",\"instrs\":[");
    foreach (i, ins : instrs) {
        if (i > 0) io::print(",");
        io::printf("{\"op\":\"%s\",\"dst\":%d,\"a\":%d,\"b\":%d,\"c\":%d,\"flags\":%d}",
            op_name(ins.op), ins.dst, ins.a, ins.b, ins.c, ins.flags);
    }
    io::print("]");
    CcvmEstimate est = ccvm_build_estimate(&raw[0], raw.len);
    io::printf(",\"estimate\":{\"instr_count\":%d,\"total_units\":%d.%02d}", est.instr_count, est.total_units / 100, est.total_units % 100);
    io::print("}");
    io::printn("");
}
