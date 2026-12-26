# ccvm (C VM)

Portable, no-alloc, run-to-completion bytecode VM for compiled DAG graphs.

## Files
- `bytecode.h` — blob format + opcodes (contract)
- `ccvm.h` — public API
- `vm.c` — interpreter

No raylib, no Odin, no heap. Depends only on `stdint.h`/`stdbool.h`.

## Build (standalone)
```sh
cc -std=c11 -Wall -Wextra -O2 -Ivm -c vm/vm.c -o vm.o
```

## Integration
```c
#include "ccvm.h"
#include "out.h" // generated blob: ccvm_blob / ccvm_blob_len

static ccvm_program_t prog;
static ccvm_t vm;
static ccvm_value_t slots[/* prog.slot_count */];
static uint32_t state[/* prog.state_words */];

void init(void) {
    ccvm_program_load(ccvm_blob, ccvm_blob_len, &prog);
    // allocate slots/state using ccvm_program_slot_count/state_words
    ccvm_init(&vm, &prog, slots, state);
}

void step(float dt_ms, float in0) {
    ccvm_value_t v; v.f = in0;
    ccvm_set_input(&vm, 0, v);     // by input index
    ccvm_eval(&vm, dt_ms);          // runs to completion
    float out0 = ccvm_get_output(&vm, 0).f;
}
```

## Rules
- One eval = run whole program to completion. No blocking, no waits.
- Inputs must be set before eval. `dt_ms` is explicit per eval.
- State persists across evals (caller owns `state[]`).
