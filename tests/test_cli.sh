#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TOOL="$ROOT/tools/build/ccvmtool"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

cd "$ROOT/tools"
c3c build ccvmtool >/dev/null

# compile/decompile round trip
cat > "$TMP/g.json" <<'JSON'
{"inputs":[{"id":1,"name":"a","type":"fx"},{"id":2,"name":"b","type":"fx"}],"nodes":[{"id":"s","op":"ADD","a":"a","b":"b"}],"outputs":[{"id":10,"name":"y","type":"fx","src":"s"}]}
JSON
"$TOOL" compile "$TMP/g.json" -o "$TMP/g.bb"
"$TOOL" decompile "$TMP/g.bb" | grep -q "CCVM program"
"$TOOL" decompile "$TMP/g.bb" --json | grep -q '"magic":"CCVM"'
"$TOOL" decompile "$TMP/g.bb" --dot -o "$TMP/g.dot"
grep -q "digraph ccvm" "$TMP/g.dot"

# opt override warning
cat > "$TMP/g2.json" <<'JSON'
{"opt":0,"inputs":[{"id":1,"name":"a","type":"fx"}],"nodes":[{"id":"c","op":"CONST","value":2.0},{"id":"m","op":"MUL","a":"a","b":"c"}],"outputs":[{"id":2,"name":"y","type":"fx","src":"m"}]}
JSON
"$TOOL" compile "$TMP/g2.json" -o "$TMP/o.bb" -O2 2>"$TMP/err.txt"
grep -q "overrides json opt" "$TMP/err.txt"

# O0 vs O2 both produce loadable blobs
"$TOOL" compile "$TMP/g2.json" -o "$TMP/o0.bb" -O0
"$TOOL" compile "$TMP/g2.json" -o "$TMP/o2.bb" -O2
"$TOOL" decompile "$TMP/o0.bb" | grep -q "instrs:"
"$TOOL" decompile "$TMP/o2.bb" | grep -q "instrs:"

# editor graph JSON (ccvm_editor schema) compiles through the same bridge as the editor
"$TOOL" compile editor/examples/add.json -o "$TMP/editor_add.bb"
"$TOOL" decompile "$TMP/editor_add.bb" | grep -q "CCVM program (format v3"
"$TOOL" compile editor/examples/hyst.json -o "$TMP/editor_hyst.bb"
"$TOOL" decompile "$TMP/editor_hyst.bb" | grep -q "TIMER\|HYST\|END"

echo "cli tests OK"
