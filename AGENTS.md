# AGENTS

Notes for coding agents working in ccvm.

## Build / test
- `make` builds C libs (`build/libccvm.a`, `build/libccvm_build.a`).
- `make test-c` builds and runs C Unity tests (VM, VM ops/state, builder).
- `make test-c3` runs C3 tool tests (`cd tools && c3c test`).
- `make test-cli` runs CLI end-to-end tests.
- `make test-hooks` runs C tests compiled with `-DCCVM_ENABLE_HOOKS`.
- `make test-asan` runs C tests with ASan/UBSan.
- `make test-threaded` / `make test-unchecked` run C tests with those compile-time options.
- `make test` runs test-c + test-c3 + test-cli + test-hooks + fuzz-smoke.
- Standalone VM compile check: `cc -std=c11 -Wall -Wextra -O2 -Ivm -c vm/ccvm.c -o /tmp/ccvm.o`

## Components / boundaries
- `vm/` — **pure C11 runtime** (no heap, no OS). Embeddable. This is the core deliverable.
- `builder/` — **pure C builder library** (host/build-time; malloc/file I/O allowed). Builds graphs, applies optimizations, allocates slots/state, and emits `.bb` blobs conforming to `vm/bytecode.h`. No JSON parsing. Current builder assumes nodes are added in dependency order.
- `tools/` — **C3 host-only PC tools** (use `project.json`):
  - JSON graph -> `.bb` compiler (uses the C builder).
  - `.bb` decompiler (human-readable text, JSON, or Graphviz DOT).
- DSL/text ingestion: skip.

## Conventions
- Pure C11, no heap, no OS calls in `vm/`. Keep `vm/` standalone-compilable.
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