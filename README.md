# ccvm — Custom Channel Virtual Machine (C)

`ccvm` is intended to be consumed as a **git submodule** in other projects.

Portable, no-alloc, run-to-completion bytecode VM for compiled DAG graphs.
Extracted and stabilised from the `dag-editor-poc` project (`vm/` domain).

## What it is
A small C11 interpreter that executes a pre-compiled bytecode blob (`.bb`). Everything is integer or signed fixed point (`vm/ccvm_fx.h`; Q16.16 default with Q8.24/Q24.8 presets); the VM uses no floating point and needs no libm.
At compile time, the builder/tooling lowers a graph into a linear instruction stream (plus
const/state/I/O tables). At runtime the VM executes that stream top-to-bottom to completion.
No graph traversal, no heap, no OS calls in the core.

Primary target: embedded (RP2350-class MCU). Host (Linux/macOS/Windows) builds
use the same source.

## Components

- `vm/` — **pure C11 runtime** (no heap, no OS). Embeddable core.
- `builder/` — **pure C builder library** (host/build-time). Builds graphs, applies optimizations,
  allocates slots/state, and emits `.bb` blobs conforming to `vm/bytecode.h`. No JSON parsing.
- `tools/` — **C3 host-only PC tools**:
  - JSON graph -> `.bb` compiler (uses the C builder).
  - `.bb` decompiler (human-readable text, JSON, or Graphviz DOT).
  - `tools/editor/` — C3 + raylib/raygui DAG editor, VM stepper, and file picker
    (loads build debug metadata and drives the VM step API).
  (Embedded users can use the builder directly.)

## Files
- `vm/bytecode.h` — blob format + opcodes (the shared contract)
- `vm/ccvm.h` / `vm/ccvm.c` — VM API + interpreter
- `vm/ccvm_fx.h` — Q16.16 fixed-point helpers and presets (no floating point)
- `vm/ccvm_profile.h` — optional hook-based profiling helper (host-side)
- `builder/ccvm_build.h/.c` — builder/optimizer/emitter
- `builder/ccvm_typed.h` — typed generic builder wrappers (type-checked lowering)
- `tests/` — C Unity tests (VM, VM ops/state, builder), hook-enabled tests, CLI test
- `fuzz/` — libFuzzer harnesses and `fuzz_run.py`
- `tools/` — C3 CLI tools (`project.json`); `tools/editor/` is the GUI editor
- `examples/io_example.c` — minimal host integration example
- `tools/editor/examples/` — automotive example graphs + scenarios for the editor
- `doc/` — design notes and generated graphs

## Image / I/O model

- A VM image is a single `const` `.bb` blob (flash/RO). Mutable runtime state lives in caller-owned RAM
  (`slots[]`, `state[]`).
- The blob contains one linear instruction stream. `ccvm_eval()` runs it top-to-bottom to completion;
  there are no multiple entry points.
- The blob exposes external `input_count`/`output_count` and I/O descriptors
  (`id`, `slot`, `type`), so the host addresses I/O by stable ids/indices without knowing internal slot allocation.
- Resolve ids once at load/swap time (`ccvm_find_input`/`ccvm_find_output`), then use indices in the eval loop.

## Execution flow

- **Init (`ccvm_init`):** wipes all internal state (slots zeroed, state words seeded from the
  blob's `state_init`). No default input values are applied; the host decides inputs.
- **Startup:** host loads ALL inputs with defaults, then may call `ccvm_eval()` (or defer).
- **Normal operation:** host updates only the input channels it wants to run against (as few
  as one), calls `ccvm_eval()` once, then reads desired outputs.
- **No reset between evals:** internal state persists across `ccvm_eval()` calls; only `ccvm_init()`
  wipes/resets it.
- See `examples/io_example.c` for a minimal host driver.

## Performance note

`ccvm_program_load()` is O(blob size) and intended for **init-time use** (load once,
reuse the `ccvm_program_t`). `ccvm_eval()` is the hot path (O(instruction count)).
Do not reload per eval if you need high throughput.

## Builder optimization levels

Slot reuse is **always** performed (reduces `slot_count` / RAM). Optimization levels control
additional compile-time passes (default: `CCVM_OPT_O2`):

- `CCVM_OPT_O0` — no optimizations (slot reuse still applied).
- `CCVM_OPT_O1` — O0 + dead code elimination + algebraic/identity simplifications.
- `CCVM_OPT_O2` — O1 + constant folding + CSE (commutative-aware) + simple peepholes (e.g. mux-const).

Set via `ccvm_build_set_opt(builder, CCVM_OPT_Ox)`.

## Simulator hooks / profiling (optional, zero embedded impact)

Compile with `-DCCVM_ENABLE_HOOKS` to enable a hook table (`ccvm_hooks_t`) and `ccvm_set_hooks()`.
Hooks can observe `eval_begin`, per-instruction (`pc`, `ins`), and `eval_end`. When the macro is not
defined, hook code compiles out completely (no struct fields, no branches, no overhead).

For profiling, `vm/ccvm_profile.h` provides a hook-based per-opcode counter (host-side, also gated by `CCVM_ENABLE_HOOKS`).

**Intended usage**
- **Simulator/debugger UI:** attach hooks to show per-instruction execution, pc/op, and inspect slots/state after each step.
- **Resumable stepping (hooks build only):** `ccvm_eval_begin(vm, dt_us)`, `ccvm_eval_step(vm)`, `ccvm_eval_abort(vm)`, plus `ccvm_get_slot_bits()` / `ccvm_get_state_bits()` for raw inspection. `ccvm_eval()` in a hooks build runs the same begin/step loop.
- **Tracing/golden traces:** record instruction streams for known blobs.
- **Test/debug diagnostics:** use hooks to assert instruction counts, op sequences, and that optimized vs unoptimized runs execute expected paths.
- Builder debug metadata (`ccvm_build_set_tag`, `ccvm_build_set_name`, `ccvm_build_get_debug`) maps emitted instructions back to graph node tags/names/slots/types for PC tooling; blobs are unchanged.

**Not intended for embedded hot path:** keep hooks disabled in production/embedded builds; use the normal `ccvm_eval()` path.

## VM build options (compile-time)

- **Default (no defines):** safe + portable. Bounds checks enabled, normal `switch` dispatch.
- **`CCVM_THREADED_DISPATCH`:** computed-goto dispatch (GCC/Clang). Faster hot path on supported compilers; falls back is not needed because the macro is opt-in. Use for host/sim/perf builds where compiler supports it.
- **`CCVM_UNCHECKED`:** skips slot/const/state bounds checks in eval hot path. Use only for **trusted, validated blobs** (already loaded/verified) on constrained targets. Keep checks enabled during development and for untrusted blobs.

These are compile-time only (zero runtime configuration). Do not combine `CCVM_UNCHECKED` with untrusted input.

## Mental model

- **Compile time:** builder/tooling lowers a graph into a linear bytecode blob (instructions + const/state/I/O tables). The current builder emits in dependency order as provided.
- **Runtime:** the VM executes that instruction stream top-to-bottom to completion. No graph traversal, no dependency resolution, no blocking.

## Using as a git submodule

Add to a host project:

```sh
git submodule add <url-to-ccvm> ccvm
git submodule update --init --recursive
```

Then build the VM library inside the submodule and link it:

```sh
make -C ccvm
# link: -Lccvm/build -lccvm  (and -Iccvm/vm for headers)
```

The public headers live in `ccvm/vm/` (`bytecode.h`, `ccvm.h`). The compiled
artifact is `ccvm/build/libccvm.a`.

## Build (standalone)
```sh
make            # builds C libs (VM + builder)
make test-c     # C Unity tests (VM, ops, state, builder)
make test-c3    # C3 tool tests
make test-editor # editor C3 tests
make test-cli   # CLI end-to-end tests
make test-hooks # C tests compiled with CCVM_ENABLE_HOOKS
make test-asan  # C tests with ASan+UBSan
make test-threaded  # C tests with CCVM_THREADED_DISPATCH
make test-unchecked # C tests with CCVM_UNCHECKED
make fuzz-build # build libFuzzer harnesses (clang)
python3 fuzz/fuzz_run.py [load|builder|all]  # run fuzzing until Ctrl-C (logs to build/fuzz-logs/)
make test       # test-c + test-c3 + test-editor + test-cli + test-hooks + fuzz-smoke
```

Standalone VM compile check:
```sh
cc -std=c11 -Wall -Wextra -O2 -Ivm -c vm/ccvm.c -o ccvm.o
```

## Tools (C3, PC-only)

Build:
```sh
cd tools
c3c build ccvmtool
```

### Compiler (`compile`)

```sh
./build/ccvmtool compile <graph.json> -o <out.bb> [-O0|-O1|-O2] [--opt N]
```

- `-o <path>`: output `.bb` path (default: `out.bb`).
- Accepts both the legacy tool graph schema (`inputs`/`nodes` with `op`) and the editor graph JSON schema (`nodes` with `kind` + `links`). Editor graphs are compiled through the same C3 compile bridge at O0, so the resulting `.bb` is byte-identical to the editor's Compile output. The editor writes `<output>.json` next to each compiled `.bb` for exactly this check. Conversely, the editor's Load picker also accepts the compiler-input schema and converts it into an editor graph (see `tools/editor/README.md`).
- `-O0|-O1|-O2` or `--opt N`: optimization level (default: O2).
  - `O0`: no optimizations (slot reuse still applied).
  - `O1`: O0 + dead code elimination + algebraic/identity simplifications.
  - `O2`: O1 + constant folding + common subexpression elimination.
- If JSON contains `"opt"` and a cmdline opt is also given, the **cmdline wins** and a warning is emitted.
- If only JSON `"opt"` is given, it is used.
- On success the compiler prints a static cost estimate (PC-relative units; see `doc/vm_spec.md`).

Example:
```sh
./build/ccvmtool compile graph.json -o out.bb -O2
```

### Decompiler (`decompile`)

```sh
./build/ccvmtool decompile <file.bb> [--json | --dot] [-o <out.dot>]
```

- default: human-readable text to stdout.
- `--json`: JSON (lowered blob view) to stdout, including `estimate` metadata.
- `--dot [-o out.dot]`: Graphviz DOT to stdout or file.

Examples:
```sh
./build/ccvmtool decompile out.bb
./build/ccvmtool decompile out.bb --json
./build/ccvmtool decompile out.bb --dot -o graph.dot
```

### Visualizing DOT

Render DOT with Graphviz (`dot` required; the decompiler emits DOT only):

```sh
dot -Tsvg graph.dot -o graph.svg   # or -Tpng / -Tpdf
```

Open the SVG/PNG in a browser or image viewer. Install Graphviz:
- Ubuntu/Debian: `sudo apt install graphviz`
- macOS: `brew install graphviz`
- Windows: `winget install graphviz` (or Graphviz installer / Chocolatey / Scoop)

## Integration example
```c
#include "ccvm.h"
#include "out.h"   /* generated: ccvm_blob / ccvm_blob_len */

static ccvm_program_t prog;
static ccvm_t vm;
static ccvm_value_t slots[MAX_SLOTS];   /* size from ccvm_program_slot_count() */
static uint32_t state[MAX_STATE];        /* size from ccvm_program_state_words() */

void init(void) {
    ccvm_program_load(ccvm_blob, ccvm_blob_len, &prog);
    ccvm_init(&vm, &prog, slots, state);   /* caller owns buffers */
}

void step(uint32_t dt_us, ccvm_fx_t in0) {
    ccvm_value_t v; v.i = in0;             /* fixed-point for FX values; raw bits for i32/u32 */
    ccvm_set_input(&vm, 0, v);
    ccvm_eval(&vm, dt_us);                  /* runs to completion; dt in microseconds */
    ccvm_fx_t out0 = ccvm_get_output(&vm, 0).i;
}
```

## Rules
- One eval = run the whole program to completion. No blocking, no waits.
- Inputs must be set before eval. `dt_us` is explicit per eval (uint32_t microseconds; max 4,294,967,295 ≈ 71.58 min). Node time constants remain in milliseconds.
- State persists across evals (caller owns `state[]`).
- Blob must be 4-byte aligned in memory (flash arrays are; heap buffers: align).

## ABI / data contract notes
- Little-endian, position-independent within the blob.
- `ccvm_value_t` is a 4-byte union `{int32_t i; uint32_t u;}`. Fixed-point values (`ccvm_fx_t`; Q16.16 default, with Q8.24/Q24.8 presets) live in `.i` (`CCVM_FX_ONE = 65536` for Q16.16).
- Instruction is 12 bytes: `op,dst,a,b,c,flags` (all uint16_t).
- See `vm/bytecode.h` for the full opcode list and `doc/` for design rationale.
