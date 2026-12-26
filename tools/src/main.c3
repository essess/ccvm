module ccvmtool;
import std::io;
import std::io::file;

fn void main(String[] args) {
    if (args.len < 2) {
        usage();
        return;
    }
    String cmd = args[1];
    if (cmd == "decompile") {
        run_decompile(args);
    } else if (cmd == "compile") {
        run_compile(args);
    } else if (cmd == "help" || cmd == "--help" || cmd == "-h") {
        usage();
    } else {
        io::eprintfn("unknown command: %s", cmd);
        usage();
    }
}

fn void usage() {
    io::printn("ccvmtool - ccvm bytecode tools");
    io::printn("");
    io::printn("Usage:");
    io::printn("  ccvmtool decompile <file.bb> [--json|--dot] [-o out.dot]");
    io::printn("  ccvmtool compile <graph.json> -o <out.bb> [-O0|-O1|-O2] [--opt N]");
}
