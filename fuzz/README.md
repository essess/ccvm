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
- `fuzz_load.c` — feeds arbitrary bytes into `ccvm_program_load` + `ccvm_eval`.
- `fuzz_builder.c` — generates random valid graphs, emits at O0/O2, asserts load/eval/O0-vs-O2 equivalence.
