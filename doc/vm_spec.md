# ccvm VM spec (current)

This document describes the **current** ccvm implementation. If code and this doc disagree, code is the source of truth and this doc must be updated.

## Scope

- **Runtime (`vm/`)**: pure C11, no heap, no OS calls, no floating point. Embeddable. Numeric values are `i32`, `u32` or signed fixed point (`ccvm_fx_t` in `vm/ccvm_fx.h`; Q16.16 default, plus Q24.8/Q8.24 presets).
- **Blob format (`.bb`)**: little-endian, versioned, loadable via `ccvm_program_load()`.
- **Builder (`builder/`)**: host-side graph builder/optimizer/emitter (malloc allowed).
- **Tools (`tools/`)**: C3 CLI for JSON compile and decompile (text/json/dot).

## Execution model

- A program is a linear instruction stream evaluated top-to-bottom by `ccvm_eval()`.
- One eval runs to completion (no blocking, no waits).
- `dt_us` (uint32_t microseconds) is passed per eval and used by time-based stateful ops; time constants and accumulators are integer microseconds. Max `dt_us` 4,294,967,295 (~71.58 min).
- State persists across evals; only `ccvm_init()` resets runtime state (slots zeroed, state seeded from blob `state_init`).

## Public API (`vm/ccvm.h`)

- `ccvm_program_load(blob,size,&prog)` — validates header/section bounds, sets up `ccvm_program_t` views into blob.
- `ccvm_program_*` accessors — slot/state/input/output counts.
- `ccvm_find_input/output(prog,id)` — resolve external I/O id to index.
- `ccvm_init(vm,prog,slots,state)` — resets runtime (slots zeroed, state copied from `state_init`; no default inputs applied).
- `ccvm_set_input` / `ccvm_get_output` — index-based I/O.
- `ccvm_eval(vm,dt_us)` — executes full instruction stream (`dt_us` is uint32_t microseconds). It drives all time-based stateful ops (including `LPF_1P`: `alpha = 1 - exp(-dt_us / tau_us)` in Q16.16 via `ccvm_fx_lpf_alpha()`).

Optional compile-time hooks (`CCVM_ENABLE_HOOKS`):
- `ccvm_hooks_t` + `ccvm_set_hooks()` with `on_eval_begin/on_instr/on_eval_end` (observe-only).
- Resumable stepping: `ccvm_eval_begin(vm,dt_us)`, `ccvm_eval_step(vm)`
  (`CCVM_STEP_RUNNING`/`CCVM_STEP_DONE`/`CCVM_STEP_ERROR`),
  `ccvm_eval_abort(vm)`.
- Raw inspection: `ccvm_get_slot_bits(vm,slot)`, `ccvm_get_state_bits(vm,index)`.
- `ccvm_eval()` in a hooks build runs the same instruction loop via
  `ccvm_eval_begin`/`ccvm_eval_step`. When hooks are disabled, none of this
  state or code exists and the embedded hot path is unchanged.

## Build options (compile-time)

- Default: safe+portable checks, `switch` dispatch.
- `CCVM_THREADED_DISPATCH` (GCC/Clang): computed-goto dispatch.
- `CCVM_UNCHECKED`: skip hot-path slot/const/state bounds checks (trusted/validated blobs only).

## Blob format (`vm/bytecode.h`)

### Constants
- Magic: `CCVM_MAGIC` = `0x4343564D` (`"CCVM"`)
- Version: `CCVM_VERSION` = `3`

### Header (`ccvm_header_t`)
Fields: `magic, version, instr_count, slot_count, state_words, const_count, input_count, output_count, table_count, reserved` (all u16 counts except magic/version u32).

### Sections (in order, 4-byte aligned where required by loader)
1. `ccvm_instr_t[instr_count]` (12 bytes each: `op,dst,a,b,c,flags` u16)
2. `ccvm_value_t[const_count]` (4 bytes)
3. `ccvm_io_desc_t[input_count]` (`id` u32, `slot` u16, `type` u16)
4. `ccvm_io_desc_t[output_count]`
5. `uint32_t[state_words]` (state init)
6. `ccvm_table_desc_t[table_count]` (`kind,x_count,y_count,z_offset,x_offset,y_offset`)
7. `ccvm_fx_t[]` table data (remaining blob bytes)

Loader validates section bounds and table descriptor ranges.

## Opcodes

Defined in `vm/bytecode.h` (`CCVM_OP_*`): END, CONST, LOAD_INPUT, STORE_OUTPUT, ADD, SUB, MUL, DIV, NEG, ABS, MIN, MAX, CLAMP, SCALE, CMP_EQ/NE/LT/LE/GT/GE, AND/OR/XOR/NOT, MUX, HYST, EDGE_RISE/FALL, DELAY_ON/OFF, SR_LATCH, TOGGLE, PULSE, FLASH, CHANGED, TABLE1D, TABLE2D, ADD_I32, SUB_I32, MUL_I32, CMP_LT_I32, CMP_EQ_I32, I32_TO_FX, FX_TO_I32, MOD, DIV_I32, MOD_I32, SHL, SHR, BIT_AND, BIT_OR, BIT_XOR, BIT_NOT, CLAMP_I32, IN_RANGE, SLEW, MIN_HOLD, MAX_HOLD, COUNTER, TIMER_US, LPF_1P, INIT_STATE, DIV_U32, MOD_U32, SHR_U32, CMP_LT_U32, CLAMP_U32, U32_TO_FX, FX_TO_U32, FX_SHL, FX_SHR, FX_MUL_SHIFT, FX_DIV_SHIFT.

Arithmetic/compare/logic opcodes (ADD/SUB/MUL/DIV/NEG/ABS/MIN/MAX/CLAMP/SCALE/CMP_*/AND/OR/XOR/NOT/MUX/IN_RANGE/TABLE1D/TABLE2D) operate on signed fixed-point values (default Q16.16, `CCVM_FX_ONE = 65536`); boolean results are `CCVM_FX_ONE`/`0`. Type codes `CCVM_TYPE_FX` (0/Q16.16), `CCVM_TYPE_FX8` (4/Q24.8), `CCVM_TYPE_FX24` (5/Q8.24) are carried in I/O and builder debug metadata; `FX_SHL`/`FX_SHR` align operand scales and `FX_MUL_SHIFT`/`FX_DIV_SHIFT` apply a shift in `flags` for products/quotients of mixed scales. There are no float operations in the VM.

Semantics are implemented in `vm/ccvm.c` (code is source of truth).

## Builder (`builder/ccvm_build.h`)

- Graph builder with `ccvm_build_*` API (inputs/`const_fx`/`const_i32`/`const_u32`, ops, stateful helpers, table1d, output, emit, `ccvm_build_set_out_type`, `ccvm_build_set_flags`, `ccvm_build_attach_init`). Time parameters use microseconds; FX parameters use `ccvm_fx_t`; integer parameters use `i32`/`u32`.
- Emits `.bb` conforming to the VM loader (including the `state_init` section before tables and table data).
- Optimization levels (`ccvm_build_set_opt`): O0/O1/O2; **slot reuse always applied**.
  - O0: no opts (slot reuse still applied; every non-input node emits one instruction)
  - O1: DCE + algebraic/identity simplifications safe for saturating Q16.16 and integer ops (e.g. no double-`NEG` removal across saturation)
  - O2: O1 + FX/i32/u32 constant folding + CSE (CSE compares raw constant bit patterns and keeps FX vs i32 constants distinct)
- Current builder assumes nodes are added in dependency order.
- `ccvm_build_attach_init(b, node, init_ref)` attaches an input as the initial value of a stateful node's primary state word; emit inserts `CCVM_OP_INIT_STATE` which latches the slot on the first eval after `ccvm_init()`.
- `MIN_HOLD`/`MAX_HOLD` use two state words (`value`, `has_value`). `LPF_1P` stores `tau_us` and derives its Q16.16 coefficient from `dt_us` at eval time.
- u32 operations reuse the 32-bit bitwise opcodes where sign is irrelevant (`ADD_I32`/`SUB_I32`/`MUL_I32`, shifts, bitwise, `CMP_EQ_I32`) and use dedicated opcodes where signedness matters (`DIV_U32`, `MOD_U32`, `SHR_U32`, `CMP_LT_U32`, `CLAMP_U32`, `U32_TO_FX`, `FX_TO_U32`). The `out_type` debug metadata distinguishes `CCVM_TYPE_U32` values.
- Optional PC-tooling debug metadata: `ccvm_build_set_tag()` tags nodes/outputs,
  `ccvm_build_set_name()` records host labels, `ccvm_build_get_debug()` returns
  emitted node info (tag, slot, state range, type, pc, name), inputs, and
  outputs; `ccvm_build_debug_free()` releases it. Blobs are unchanged. Hosts can
  use this static slot↔name mapping, or keep resolving at runtime with
  `ccvm_find_input(prog, id)` / `ccvm_find_output(prog, id)`.

### Typed builder (`builder/ccvm_typed.h`)
- Thin typed wrapper over the builder API.
- Generic constructors (`add/sub/mul/div/gt/lt/select/eq/cast`) check basic type constraints, insert casts for mixed numeric i32/fx, and lower to typed opcodes where available.
- Builder nodes carry basic `out_type` metadata; a simple lowering step rewrites generic ops to i32 variants when both inputs are i32.
- Full graph-wide inference lives in the editor's `compile_bridge.c3`; `ccvm_typed.h` itself remains a thin wrapper.

## Tools

- `ccvmtool compile <graph.json> -o <out.bb> [-O0|-O1|-O2|--opt N]` (cmdline opt overrides JSON `opt` with warning). Accepts legacy tool JSON or editor graph JSON; editor graphs are compiled via the shared bridge at O0 and match the editor's `.bb` byte-for-byte (the editor writes a matching `<name>.json` sidecar next to each `.bb`).
- `ccvmtool decompile <file.bb> [--json|--dot [-o out.dot]]`.
- Compile prints a static cost estimate; decompiler JSON includes `estimate` (`instr_count`, `total_units`, PC-relative units baseline from benchmark table).

## Testing

`make test` runs C Unity tests (VM/ops/state/builder, including hook-enabled builds), C3 tests (including the editor suite), CLI e2e, and fuzz smoke. Fuzz harnesses exist for loader/eval (plain and `-DCCVM_ENABLE_HOOKS` step API) and builder O0-vs-O2 differential (including `const_i32`, i32/u32 ops, and debug metadata). ASan/UBSan targets available.

## PC micro-benchmark (reference only)

Measured on this Linux x86_64 host with `gcc -O2` (not embedded). Each case is a tiny program
executed repeatedly (warmup + 7 batches, median reported); numbers include eval-loop/dispatch overhead, so absolute ns are indicative only.
Use for relative ranking, not MCU timing.

| Rank | Opcode | ns/eval (approx, PC) | Relative |
|---:|---|---:|---:|
| 1 | BIT_NOT | 4.26 | 1.00x |
| 2 | ABS | 4.37 | 1.03x |
| 3 | FX_TO_I32 | 4.38 | 1.03x |
| 4 | BIT_XOR | 4.47 | 1.05x |
| 5 | NEG | 4.48 | 1.05x |
| 6 | BIT_OR | 4.51 | 1.06x |
| 7 | SHL | 4.57 | 1.07x |
| 8 | ADD_I32 | 4.57 | 1.07x |
| 9 | BIT_AND | 4.58 | 1.07x |
| 10 | SUB_I32 | 4.60 | 1.08x |
| 11 | MUL_I32 | 4.61 | 1.08x |
| 12 | SHR | 4.62 | 1.08x |
| 13 | MAX | 4.62 | 1.09x |
| 14 | I32_TO_FX | 4.63 | 1.09x |
| 15 | MIN | 4.66 | 1.09x |
| 16 | ADD | 4.77 | 1.12x |
| 17 | SUB | 4.77 | 1.12x |
| 18 | CMP_GT | 4.83 | 1.13x |
| 19 | CMP_NE | 4.83 | 1.13x |
| 20 | CMP_LT_I32 | 4.83 | 1.13x |
| 21 | CMP_EQ_I32 | 4.84 | 1.14x |
| 22 | CMP_GE | 4.85 | 1.14x |
| 23 | CMP_LT | 4.85 | 1.14x |
| 24 | CMP_EQ | 4.86 | 1.14x |
| 25 | CMP_LE | 4.86 | 1.14x |
| 26 | MOD_I32 | 4.94 | 1.16x |
| 27 | MUL | 4.97 | 1.17x |
| 28 | CLAMP_I32 | 5.25 | 1.23x |
| 29 | DIV_I32 | 5.34 | 1.25x |
| 30 | NOT | 5.35 | 1.25x |
| 31 | XOR | 5.37 | 1.26x |
| 32 | SCALE | 5.40 | 1.27x |
| 33 | MOD | 5.46 | 1.28x |
| 34 | MUX | 5.61 | 1.32x |
| 35 | OR | 5.62 | 1.32x |
| 36 | DIV | 5.80 | 1.36x |
| 37 | AND | 6.56 | 1.54x |
| 38 | EDGE_FALL | 6.76 | 1.59x |
| 39 | HYST | 7.27 | 1.71x |
| 40 | EDGE_RISE | 7.32 | 1.72x |
| 41 | CLAMP | 7.80 | 1.83x |
| 42 | DELAY_OFF | 8.01 | 1.88x |
| 43 | IN_RANGE | 8.02 | 1.88x |
| 44 | TIMER_US | 8.06 | 1.89x |
| 45 | SR_LATCH | 8.24 | 1.93x |
| 46 | DELAY_ON | 8.49 | 1.99x |
| 47 | COUNTER | 8.97 | 2.11x |
| 48 | SLEW | 9.17 | 2.15x |
| 49 | FLASH | 9.23 | 2.17x |
| 50 | MIN_HOLD | 9.74 | 2.29x |
| 51 | MAX_HOLD | 9.93 | 2.33x |
| 52 | TOGGLE | 9.95 | 2.33x |
| 53 | CHANGED | 11.21 | 2.63x |
| 54 | PULSE | 12.14 | 2.85x |
| 55 | TABLE1D | 13.68 | 3.21x |
| 56 | LPF_1P | 15.83 | 3.71x |
| 57 | TABLE2D | 20.57 | 4.83x |

Regenerate with: `make bench` (or `gcc -O2 -Ivm -Ibuilder tests/bench_vm.c builder/ccvm_build.c vm/ccvm.c -lm -o /tmp/bench_vm && /tmp/bench_vm`).
`tests/bench_vm.c` also shows optional hook-based profiling (`CCVM_ENABLE_HOOKS` + `ccvm_profile.h`) as an example.
