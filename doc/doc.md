# ccvm docs and generated graphs

Code is the source of truth for behavior. These generated artifacts illustrate the
current compiler/VM behavior.

## How to regenerate

Graph sources live in `doc/src/*.json`. Regenerate with:

```sh
cd tools && c3c build ccvmtool
T=./build/ccvmtool

# compile + decompile to DOT + render
$T compile ../doc/src/<name>.json -o /tmp/<name>.bb -O0
$T decompile /tmp/<name>.bb --dot -o /tmp/<name>.dot
dot -Tsvg /tmp/<name>.dot -o ../doc/<name>_o0.svg
```

## Optimization levels

Slot reuse is **always** applied (it reduces slot-word/RAM usage). Levels control
additional passes:

- `-O0` — no optimizations (slot reuse still applied)
- `-O1` — DCE + algebraic/identity simplifications
- `-O2` — O1 + constant folding + CSE

## Graphs

Each case has an O0 and O2 render from the same source.

### Slot reuse (`slot_reuse`)
- Source: [`doc/src/slot_reuse.json`](src/slot_reuse.json)
- Shows: a small chain where values die after last use. Even at O0, slots are reused
  (5 slot words for 8 instructions) instead of one slot per node.
- Files: [`slot_reuse_o0.svg`](slot_reuse_o0.svg), [`slot_reuse_o2.svg`](slot_reuse_o2.svg)

### Dead code elimination (`dce`)
- Source: [`doc/src/dce.json`](src/dce.json)
- Shows: unused nodes (`dead_const`, `dead_mul`, `dead_add`) are removed at O2.
- O0: 6 instrs, 5 slot words. O2: 3 instrs, 3 slot words.
- Files: [`dce_o0.svg`](dce_o0.svg), [`dce_o2.svg`](dce_o2.svg)

### Algebraic/identity simplification (`algebraic`)
- Source: [`doc/src/algebraic.json`](src/algebraic.json)
- Shows: identities like `x+0`, `x*1`, `x-0` collapse; dead `mul0` result is eliminated.
- O0: 8 instrs, 5 slot words. O2: 1 instr, 1 slot word.
- Files: [`algebraic_o0.svg`](algebraic_o0.svg), [`algebraic_o2.svg`](algebraic_o2.svg)

### Constant folding (`const_fold`)
- Source: [`doc/src/const_fold.json`](src/const_fold.json)
- Shows: `2+3` and `5*2` fold at compile time into a single const.
- O0: 6 instrs, 4 slot words. O2: 3 instrs, 3 slot words.
- Files: [`const_fold_o0.svg`](const_fold_o0.svg), [`const_fold_o2.svg`](const_fold_o2.svg)

### Common subexpression elimination (`cse`)
- Source: [`doc/src/cse.json`](src/cse.json)
- Shows: duplicate `x+y` computed once and reused.
- O0: 4 instrs, 5 slot words. O2: 3 instrs, 4 slot words.
- Files: [`cse_o0.svg`](cse_o0.svg), [`cse_o2.svg`](cse_o2.svg)

### Combined (`combined`)
- Source: [`doc/src/combined.json`](src/combined.json)
- Shows: DCE + identity + constant folding + CSE together.
- O0: 14 instrs, 5 slot words. O2: 4 instrs, 3 slot words.
- Files: [`combined_o0.svg`](combined_o0.svg), [`combined_o2.svg`](combined_o2.svg)

### Typed lowering (`typed_lowering`)
- Source: [`doc/src/typed_lowering.c`](src/typed_lowering.c)
- Shows: generic ops on i32 inputs lowered to i32 opcodes, and i32 const folding (`2+3` becomes one const).
  The `i32 -> f32 -> i32` pair at the end is kept: it rounds values above 2^24, so it is not the identity.
- O0: 8 instrs. O2: 6 instrs.
- Files: [`typed_lowering_o0.svg`](typed_lowering_o0.svg), [`typed_lowering_o2.svg`](typed_lowering_o2.svg)

## Other docs

- [`blob_layout.svg`](blob_layout.svg) — `.bb` binary layout.
- [`host_flow.svg`](host_flow.svg) — host init/load/eval flow.
- [`vm_spec.md`](vm_spec.md) — VM spec notes.
- [`can.md`](can.md) — CAN/CAN FD integration notes.
