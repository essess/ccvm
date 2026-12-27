# ccvm VM spec (current)

This document describes the **current** ccvm implementation. If code and this doc disagree, code is the source of truth and this doc must be updated.

## Scope

- **Runtime (`vm/`)**: pure C11, no heap, no OS calls. Embeddable.
- **Blob format (`.bb`)**: little-endian, versioned, loadable via `ccvm_program_load()`.
- **Builder (`builder/`)**: host-side graph builder/optimizer/emitter (malloc allowed).
- **Tools (`tools/`)**: C3 CLI for JSON compile and decompile (text/json/dot).

## Execution model

- A program is a linear instruction stream evaluated top-to-bottom by `ccvm_eval()`.
- One eval runs to completion (no blocking, no waits).
- `dt_ms` is passed per eval and used by time-based stateful ops.
- State persists across evals; only `ccvm_init()` resets runtime state (slots zeroed, state seeded from blob `state_init`).

## Public API (`vm/ccvm.h`)

- `ccvm_program_load(blob,size,&prog)` — validates header/section bounds, sets up `ccvm_program_t` views into blob.
- `ccvm_program_*` accessors — slot/state/input/output counts.
- `ccvm_find_input/output(prog,id)` — resolve external I/O id to index.
- `ccvm_init(vm,prog,slots,state)` — resets runtime (slots zeroed, state copied from `state_init`; no default inputs applied).
- `ccvm_set_input` / `ccvm_get_output` — index-based I/O.
- `ccvm_eval(vm,dt_ms)` — executes full instruction stream.

Optional compile-time hooks (`CCVM_ENABLE_HOOKS`): `ccvm_hooks_t`, `ccvm_set_hooks()` with `on_eval_begin/on_instr/on_eval_end`.

## Build options (compile-time)

- Default: safe+portable checks, `switch` dispatch.
- `CCVM_THREADED_DISPATCH` (GCC/Clang): computed-goto dispatch.
- `CCVM_UNCHECKED`: skip hot-path slot/const/state bounds checks (trusted/validated blobs only).

## Blob format (`vm/bytecode.h`)

### Constants
- Magic: `CCVM_MAGIC` = `0x4343564D` (`"CCVM"`)
- Version: `CCVM_VERSION` = `3` (version 2 blobs are rejected: `TIMER_MS` grew from one state word to two)

### Header (`ccvm_header_t`)
Fields: `magic, version, instr_count, slot_count, state_words, const_count, input_count, output_count, table_count, reserved` (all u16 counts except magic/version u32).

### Sections (in order, 4-byte aligned where required by loader)
1. `ccvm_instr_t[instr_count]` (12 bytes each: `op,dst,a,b,c,flags` u16)
2. `ccvm_value_t[const_count]` (4 bytes)
3. `ccvm_io_desc_t[input_count]` (`id` u32, `slot` u16, `type` u16)
4. `ccvm_io_desc_t[output_count]`
5. `uint32_t[state_words]` (state init)
6. `ccvm_table_desc_t[table_count]` (`kind,x_count,y_count,z_offset,x_offset,y_offset`)
7. `float[]` table data (remaining blob bytes)

Loader validates section bounds and table descriptor ranges.

## Opcodes

Defined in `vm/bytecode.h` (`CCVM_OP_*`): END, CONST, LOAD_INPUT, STORE_OUTPUT, ADD, SUB, MUL, DIV, NEG, ABS, MIN, MAX, CLAMP, SCALE, CMP_EQ/NE/LT/LE/GT/GE, AND/OR/XOR/NOT, MUX, HYST, EDGE_RISE/FALL, DELAY_ON/OFF, SR_LATCH, TOGGLE, PULSE, FLASH, CHANGED, TABLE1D, TABLE2D, ADD_I32, SUB_I32, MUL_I32, CMP_LT_I32, CMP_EQ_I32, I32_TO_F32, F32_TO_I32, MOD, DIV_I32, MOD_I32, SHL, SHR, BIT_AND, BIT_OR, BIT_XOR, BIT_NOT, CLAMP_I32, IN_RANGE, SLEW, MIN_HOLD, MAX_HOLD, COUNTER, TIMER_MS, LPF_1P.

Semantics are implemented in `vm/ccvm.c` (code is source of truth).

## Builder (`builder/ccvm_build.h`)

- Graph builder with `ccvm_build_*` API (inputs/consts/ops/stateful helpers/table1d/output/emit).
- Emits `.bb` conforming to the VM loader.
- Optimization levels (`ccvm_build_set_opt`): O0/O1/O2; **slot reuse always applied**.
  - O0: no opts (slot reuse still applied)
  - O1: DCE + algebraic/identity simplifications
  - O2: O1 + const folding + CSE
- Current builder assumes nodes are added in dependency order.

### Typed builder (`builder/ccvm_typed.h`)
- Thin typed wrapper over the builder API.
- Generic constructors (`add/sub/mul/div/gt/lt/select/eq/cast`) check basic type constraints, insert casts for mixed numeric i32/f32, and lower to typed opcodes where available.
- Builder nodes carry basic `out_type` metadata; a simple lowering step rewrites generic ops to i32 variants when both inputs are i32.
- Full graph-wide inference over untyped graphs remains future work.

## Tools

- `ccvmtool compile <graph.json> -o <out.bb> [-O0|-O1|-O2|--opt N]` (cmdline opt overrides JSON `opt` with warning).
- `ccvmtool decompile <file.bb> [--json|--dot [-o out.dot]]`.
- Compile prints a static cost estimate; decompiler JSON includes `estimate` (`instr_count`, `total_units`, PC-relative units baseline from benchmark table).

## Testing

`make test` runs C Unity tests (VM/ops/state/builder, including hook-enabled builds), C3 tests, CLI e2e, and fuzz smoke. Fuzz harnesses exist for loader/eval and builder O0-vs-O2 differential. ASan/UBSan targets available.

## PC micro-benchmark (reference only)

Measured on this Linux x86_64 host with `gcc -O2` (not embedded). Each case is a tiny program
executed repeatedly (warmup + 7 batches, median reported); numbers include eval-loop/dispatch overhead, so absolute ns are indicative only.
Use for relative ranking, not MCU timing.

| Rank | Opcode | ns/eval (approx, PC) | Relative |
|---:|---|---:|---:|
| 1 | NEG | 4.30 | 1.00x |
| 2 | BIT_NOT | 4.37 | 1.02x |
| 3 | I32_TO_F32 | 4.41 | 1.03x |
| 4 | F32_TO_I32 | 4.45 | 1.04x |
| 5 | NOT | 4.48 | 1.04x |
| 6 | MUL | 4.52 | 1.05x |
| 7 | ABS | 4.52 | 1.05x |
| 8 | OR | 4.54 | 1.06x |
| 9 | ADD | 4.56 | 1.06x |
| 10 | ADD_I32 | 4.63 | 1.08x |
| 11 | SHR | 4.65 | 1.08x |
| 12 | SHL | 4.65 | 1.08x |
| 13 | BIT_OR | 4.66 | 1.08x |
| 14 | BIT_AND | 4.66 | 1.08x |
| 15 | CMP_NE | 4.78 | 1.11x |
| 16 | CMP_GE | 4.78 | 1.11x |
| 17 | CMP_EQ | 4.79 | 1.12x |
| 18 | MUL_I32 | 4.85 | 1.13x |
| 19 | CMP_LT | 4.95 | 1.15x |
| 20 | CMP_LE | 4.96 | 1.16x |
| 21 | SUB | 4.97 | 1.16x |
| 22 | MAX | 4.99 | 1.16x |
| 23 | CMP_EQ_I32 | 5.02 | 1.17x |
| 24 | CMP_LT_I32 | 5.03 | 1.17x |
| 25 | BIT_XOR | 5.12 | 1.19x |
| 26 | SUB_I32 | 5.13 | 1.19x |
| 27 | CMP_GT | 5.21 | 1.21x |
| 28 | XOR | 5.22 | 1.21x |
| 29 | MIN | 5.33 | 1.24x |
| 30 | DIV | 5.48 | 1.27x |
| 31 | CLAMP_I32 | 5.48 | 1.28x |
| 32 | MUX | 5.51 | 1.28x |
| 33 | SCALE | 5.52 | 1.29x |
| 34 | MOD_I32 | 5.68 | 1.32x |
| 35 | DIV_I32 | 5.71 | 1.33x |
| 36 | AND | 5.95 | 1.38x |
| 37 | EDGE_RISE | 6.45 | 1.50x |
| 38 | LPF_1P | 6.74 | 1.57x |
| 39 | HYST | 7.04 | 1.64x |
| 40 | SLEW | 7.08 | 1.65x |
| 41 | EDGE_FALL | 7.38 | 1.72x |
| 42 | TIMER_MS | 7.39 | 1.72x |
| 43 | MOD | 7.84 | 1.83x |
| 44 | COUNTER | 7.86 | 1.83x |
| 45 | SR_LATCH | 8.04 | 1.87x |
| 46 | MIN_HOLD | 8.14 | 1.89x |
| 47 | CLAMP | 8.47 | 1.97x |
| 48 | DELAY_OFF | 8.58 | 2.00x |
| 49 | MAX_HOLD | 8.77 | 2.04x |
| 50 | DELAY_ON | 8.80 | 2.05x |
| 51 | IN_RANGE | 8.82 | 2.05x |
| 52 | FLASH | 8.94 | 2.08x |
| 53 | TABLE1D | 9.54 | 2.22x |
| 54 | TOGGLE | 9.84 | 2.29x |
| 55 | CHANGED | 11.24 | 2.62x |
| 56 | TABLE2D | 13.91 | 3.24x |
| 57 | PULSE | 16.04 | 3.73x |

Regenerate with: `make bench` (or `gcc -O2 -Ivm -Ibuilder tests/bench_vm.c builder/ccvm_build.c vm/ccvm.c -lm -o /tmp/bench_vm && /tmp/bench_vm`).
`tests/bench_vm.c` also shows optional hook-based profiling (`CCVM_ENABLE_HOOKS` + `ccvm_profile.h`) as an example.
