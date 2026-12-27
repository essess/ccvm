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
{"inputs":[{"id":1,"name":"a","type":"f32"},{"id":2,"name":"b","type":"f32"}],"nodes":[{"id":"s","op":"ADD","a":"a","b":"b"}],"outputs":[{"id":10,"name":"y","type":"f32","src":"s"}]}
JSON
"$TOOL" compile "$TMP/g.json" -o "$TMP/g.bb"
"$TOOL" decompile "$TMP/g.bb" | grep -q "CCVM program"
"$TOOL" decompile "$TMP/g.bb" --json | grep -q '"magic":"CCVM"'
"$TOOL" decompile "$TMP/g.bb" --dot -o "$TMP/g.dot"
grep -q "digraph ccvm" "$TMP/g.dot"

# opt override warning
cat > "$TMP/g2.json" <<'JSON'
{"opt":0,"inputs":[{"id":1,"name":"a","type":"f32"}],"nodes":[{"id":"c","op":"CONST","value":2.0},{"id":"m","op":"MUL","a":"a","b":"c"}],"outputs":[{"id":2,"name":"y","type":"f32","src":"m"}]}
JSON
"$TOOL" compile "$TMP/g2.json" -o "$TMP/o.bb" -O2 2>"$TMP/err.txt"
grep -q "overrides json opt" "$TMP/err.txt"

# O0 vs O2 both produce loadable blobs
"$TOOL" compile "$TMP/g2.json" -o "$TMP/o0.bb" -O0
"$TOOL" compile "$TMP/g2.json" -o "$TMP/o2.bb" -O2
"$TOOL" decompile "$TMP/o0.bb" | grep -q "instrs:"
"$TOOL" decompile "$TMP/o2.bb" | grep -q "instrs:"

# SCALE takes its factor and offset as constants
cat > "$TMP/g3.json" <<'JSON'
{"inputs":[{"id":1,"name":"a","type":"f32"}],"nodes":[{"id":"s","op":"SCALE","a":"a","factor":2.0,"offset":10.0}],"outputs":[{"id":2,"name":"y","type":"f32","src":"s"}]}
JSON
"$TOOL" compile "$TMP/g3.json" -o "$TMP/g3.bb"
"$TOOL" decompile "$TMP/g3.bb" | grep -q "SCALE"

# a misspelled node name is reported, not a crash, and writes no blob
cat > "$TMP/g4.json" <<'JSON'
{"inputs":[{"id":1,"name":"a","type":"f32"}],"nodes":[{"id":"s","op":"ADD","a":"a","b":"nope"}],"outputs":[{"id":2,"name":"y","type":"f32","src":"s"}]}
JSON
"$TOOL" compile "$TMP/g4.json" -o "$TMP/g4.bb" 2>"$TMP/err4.txt" || true
grep -q "emit failed" "$TMP/err4.txt"
test ! -e "$TMP/g4.bb"

echo "cli tests OK"
