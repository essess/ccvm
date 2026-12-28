# AGENTS

Notes for coding agents working in ccvm.

## Build / test
- `make` builds C libs (`build/libccvm.a`, `build/libccvm_build.a`) — integer/fixed-point only, no floating point.
- `make test-c` builds and runs C Unity tests (VM, VM ops/state, builder).
- `make test-c3` runs C3 tool tests (`cd tools && c3c test`).
- `make test-editor` runs editor C3 tests (`cd tools/editor && c3c test`).
- `make test-cli` runs CLI end-to-end tests.
- `make test-hooks` runs C tests compiled with `-DCCVM_ENABLE_HOOKS`.
- `make test-asan` runs C tests with ASan/UBSan.
- `make test-threaded` / `make test-unchecked` run C tests with those compile-time options.
- `make test` runs test-c + test-c3 + test-editor + test-cli + test-hooks + fuzz-smoke.
- Standalone VM compile check: `cc -std=c11 -Wall -Wextra -O2 -Ivm -c vm/ccvm.c -o /tmp/ccvm.o`

## Components / boundaries
- `vm/` — **pure C11 runtime** (no heap, no OS). Embeddable. This is the core deliverable.
- `builder/` — **pure C builder library** (host/build-time; malloc/file I/O allowed). Builds graphs, applies optimizations, allocates slots/state, and emits `.bb` blobs conforming to `vm/bytecode.h`. No JSON parsing. Current builder assumes nodes are added in dependency order.
- `tools/` — **C3 host-only PC tools** (use `project.json`):
  - JSON graph -> `.bb` compiler (uses the C builder).
  - `.bb` decompiler (human-readable text, JSON, or Graphviz DOT).
  - `tools/editor/` — C3 + raylib graph editor (depends on builder/VM).
- DSL/text ingestion: skip.

**Strict boundary rule (editor work):** when building out the editor, change **only** `tools/editor/` (and editor-only docs/assets). Do **not** change `vm/` or `builder/` code. The editor is a dependent of the builder/VM. If a builder/VM change seems needed, stop and discuss it first; only proceed with explicit user authorization. This rule must not be broken.

## Graph JSON formats (keep all consumers in sync)
- Canonical editor graph JSON: `{"nodes":[{id,kind,label,x,y,p0,p1,p2,flags,vt,tc,tx,ty}],"links":[...]}`; emitted pretty-printed (4-space indent) by `tools/editor/src/io_json.c3`. The editor's `Compile` writes a sidecar copy next to the `.bb`.
- Compiler input JSON: `{"inputs":[{id,name,type}],"nodes":[{id,op,a,b,value}],"outputs":[{id,name,type,src}]}`; consumed by `tools/src/compile.c3`. The editor also loads this schema (auto-detected in `iojson::load_graph_from_json`).
- Any change to graph JSON fields, schemas, op/type names, or fixed-point representation must update all of: `tools/editor/src/io_json.c3`, `tools/editor/src/compile_bridge.c3`, `tools/editor/src/editor/editor.c3`, `tools/src/compile.c3`, `tools/src/decompile.c3`, `tools/editor/examples/` (graphs + scenarios + README), tests, and `README.md`/`doc/vm_spec.md`/`tools/editor/README.md`.

## Conventions
- Pure C11, no heap, no OS calls, no floating point in `vm/`. Values are `i32`, `u32`, or signed fixed point (`vm/ccvm_fx.h`; Q16.16 default with Q8.24/Q24.8 presets). Keep `vm/` standalone-compilable.
- Public headers: `vm/bytecode.h`, `vm/ccvm.h`. Artifact: `build/libccvm.a`.
- Extension for compiled blobs: `.bb` (bytecode blob).
- Prefixes: `CCVM_` (macros/types/opcodes), `ccvm_` (functions).
- Builder (C) should follow the same C style/prefixing where it touches the blob format (`ccvm_build_*`).
- C3 is for host tooling only; VM and builder stay straight C.
- **C3 stdlib first:** when building C3 tools, prefer stdlib modules over ad-hoc code (e.g. `std::collections` for lists/maps, `std::io`/`file`, `std::encoding::json`, `std::core::dstring` for builders, `std::math`, `std::sort`). Only roll custom code when stdlib lacks the feature.
- **Code is the source of truth:** when docs/comments and code disagree, trust the code and update docs to match.

## Execution flow
- `ccvm_init()` wipes/resets all internal state (slots zeroed, state seeded from blob); applies
  no default input values.
- Startup: host loads all inputs with defaults.
- Normal: host updates only desired inputs, calls `ccvm_eval()` once, reads outputs.
- No reset between evals; state persists. Only `ccvm_init()` wipes/resets.

## Testing
- **C (VM, builder):** Unity (`tests/unity/`). Run with `make test-c`.
- **C3 (host tools):** use C3's built-in test runner (`c3c test` / project tests) for C3 code only. C3 tools use `project.json` (no Makefile for C3 parts).
- Keep C and C3 test suites separate.

### Testing requirements (compiler/builder must be rock solid)
- **Code is source of truth**; tests must pin observable behavior.
- **Determinism/repeatability:** same graph + same options => identical bytes/output.
- **Differential equivalence:** for any supported graph, O0 and optimized levels must produce identical observable eval results (same inputs => same outputs). Slot reuse is always on and must preserve semantics.
- **Property/invariant tests:** emitted blobs always load (`ccvm_program_load` succeeds); no OOB reads/writes; eval is run-to-completion.
- **Negative/fuzz-style parser tests:** malformed/truncated/bad-magic/bad-count blobs must be rejected cleanly (no crash/UB).
- **Fuzzing (recommended):** libFuzzer harnesses in `fuzz/` for (1) blob loader/eval (`ccvm_program_load` + `ccvm_eval` on arbitrary bytes) and (2) builder/optimizer on random graph sequences with O0-vs-O2 differential checks. Build with `make fuzz-build`, run with ASan+UBSan. Fuzzing is nondeterministic (corpus/seed/schedule), so different runs may find different issues. Use `python3 fuzz/fuzz_run.py [load|builder|all]` to run until Ctrl-C with logs in `build/fuzz-logs/`.
- **Sanitizers:** run tests under ASan/UBSan (`make test-asan`) and valgrind when useful.
- **Golden cases:** keep small fixed graphs with known outputs/byte stability where appropriate.
- Prefer adding tests alongside any builder/optimizer/codegen change.

## Simulator hooks
- Hooks are compile-time gated by `CCVM_ENABLE_HOOKS` and must have **zero impact** when disabled.
- Intended for simulator/debugger UI, instruction tracing, golden traces, and test diagnostics.
- Not for embedded/production hot path; default builds must keep hooks off.
- Tests should exercise both modes: non-hook build (default) and hook-enabled build (`test-hooks`).
- The editor (`tools/editor/project.json`) enables `CCVM_ENABLE_HOOKS` because it drives the VM step API (`ccvm_eval_begin`/`ccvm_eval_step`) and reads slots/state through the VM.

## Editor evaluation semantics (`tools/editor/`)
- The C VM is the golden execution engine. The editor must not reimplement evaluation in C3; it compiles with the builder and executes/reads values through the VM API and builder debug metadata.
- The RMB menu is typeless: only `Const` and `Input` carry an authored type (`vtype`: fx16/fx8/fx24/i32/u32, cycled in the Inspector; fx16 = signed Q16.16, fx8 = Q24.8, fx24 = Q8.24). `compile_bridge.c3` infers every operation's type, selects the typed VM opcode, and inserts casts; `Output` descriptors and builder debug metadata carry the resolved name/slot/type for the host.
- Values are cycle-scoped: on Reset, graph load/edit, or the start of a new eval cycle, every computed node is unevaluated and its title band shows `= ?`. Exception: `Input`, `Const`, `ConstI32` and `ConstU32` values are known from the graph configuration and display immediately from reset/cycle start (still downstream of them shows `?` until each downstream node executes).
- A node's value is produced only when that node executes. Its output becomes visible to downstream input ports only after it has been executed in the current cycle; downstream nodes/ports show `?` until then.
- `Run` executes complete VM evals one per frame; `Step` executes exactly one node (in topological order, via VM instructions) and highlights the next node with `NEXT` in its title band.
- `Input`, `Const`, `ConstI32` and `ConstU32` are passive known values (no need to step them) and are not part of the step order; their values are written/seeded at cycle start, so stepping starts at the first computed node they feed into.
- `Output` nodes are passive (no VM instruction to step): they eagerly show their source node's value whenever that source has been evaluated, and they are not part of the step order.
- When the last computed node executes, the cycle is complete: final values remain visible for inspection and `NEXT` wraps to the first computed node of the next cycle. The next `Step` starts that new cycle, clearing computed-node values back to `= ?` before executing the first node.
- Parameter or graph edits restart the cycle unevaluated deliberately (no eager preview evaluation/trickling).
- Node parameters are entered as text in the Inspector: click the row, type, Enter commits, Esc cancels; fractional input is coerced to the nearest representable value for the parameter's type.
- `Run Once` (`V`) resets VM state via `ccvm_init()` and performs exactly one complete eval pass.
- Every `Compile` (`C`) opens the destination file picker; the first time it defaults to the editor startup working directory with `out.bb`, afterwards it retains the last successfully written directory/filename. Overwrites are silent (no confirmation).
- When a scenario is loaded, the Status panel shows `scenario: row X/N` for the row currently being evaluated. Loading a graph (`Load`) unloads any previously loaded scenario completely and reports `loaded graph (scenario unloaded)` alongside the loaded-graph status.
- The editor keeps a cumulative `elapsed_us` counter shown in the lower-left overlay as `elapsed h:m:s:ms:us`. It adds each completed eval's `dt_us` (Run/Run Once frames and completed Step cycles) and resets on Reset, graph load, or loading a new scenario.
- Time-based nodes must be schedule-agnostic by using the `dt_us` (uint32_t microseconds) passed to `ccvm_eval()` (e.g. `LPF_1P` takes `tau_us` and computes Q16.16 `alpha = 1 - exp(-dt_us/tau_us)` via `vm/ccvm_fx.h`); no floating point in VM/builder.
- Stateful nodes that hold a value/history expose an `init` input: the VM latches it on the first eval after `ccvm_init()` (so Reset/reload re-arms it), and ignores it afterwards. It can be wired to a `Const` or driven from an `Input` slot loaded by the host before the first eval.

## VM build options
- Default: safe+portable (bounds checks, switch dispatch).
- `CCVM_THREADED_DISPATCH`: computed-goto dispatch for GCC/Clang perf builds (opt-in).
- `CCVM_UNCHECKED`: skip hot-path bounds checks for trusted/validated blobs only. Never use with untrusted blobs.
- Keep options compile-time; do not add runtime config to eval hot path.

## Docs / generated graphs
- `doc/vm_spec.md` is the current VM spec; keep it in sync with code (not historical).
- `doc/doc.md` explains generated artifacts and optimization showcases.
- Graph sources live in `doc/src/*.json`; regenerate SVGs via `ccvmtool compile/decompile --dot` + `dot -Tsvg`.
- When adding/changing optimizations or codegen, update the example sources and regenerated graphs.

## Future testing (when grown)
- When C test suite grows or target (on-device) runs are needed, consider ThrowTheSwitch **Ceedling** (orchestrates Unity + CMock, auto-discovers tests, cross-compile support).
- When mocking host interfaces (flash, timers, I/O around `ccvm_eval`), consider **CMock** (auto-generates mocks from headers).
- Do not adopt until multiple C test modules or hardware-integration tests exist.