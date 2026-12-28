# Fuzz harnesses

Requires clang with libFuzzer.

Build:
```sh
make fuzz-build
```

Run (examples):
```sh
mkdir -p /tmp/ccvm-corpus-load /tmp/ccvm-corpus-builder
./build/fuzz_load /tmp/ccvm-corpus-load -max_total_time=60
./build/fuzz_builder /tmp/ccvm-corpus-builder -max_total_time=60
```

Harnesses:
- `fuzz_load.c` — feeds arbitrary bytes into `ccvm_program_load` + `ccvm_eval`. Also built as `fuzz_load_hooks` with `-DCCVM_ENABLE_HOOKS` to fuzz the resumable step API (`ccvm_eval_begin`/`ccvm_eval_step`), `ccvm_eval_abort`, and raw slot/state inspection.
- `fuzz_builder.c` — generates random valid graphs (including const_i32 / i32 ops and u32 ops), emits at O0/O2, reads/frees debug metadata, asserts load/eval/O0-vs-O2 equivalence.
