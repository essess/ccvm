# ccvm (C VM)

Portable, no-alloc, run-to-completion bytecode VM for compiled DAG graphs.

## Files
- `bytecode.h` — blob format + opcodes (contract)
- `ccvm.h` — public API
- `ccvm_fx.h` — Q16.16 fixed-point helpers (shared with the builder)
- `ccvm.c` — interpreter
- `ccvm_profile.h` — optional hook-based profiling helper (`CCVM_ENABLE_HOOKS`)

No raylib, no Odin, no heap, no float. Depends only on `stdint.h`/`stdbool.h` (`vm/ccvm_fx.h` provides Q16.16 helpers, with Q24.8/Q8.24 presets).

## Build (standalone)
```sh
cc -std=c11 -Wall -Wextra -O2 -Ivm -c vm/ccvm.c -o ccvm.o
```

Optional PC-side instrumentation (compiled out when not defined):
```sh
cc -std=c11 -Wall -Wextra -O2 -DCCVM_ENABLE_HOOKS -Ivm -c vm/ccvm.c -o ccvm.o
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

void step(uint32_t dt_us, ccvm_fx_t in0) {
    ccvm_value_t v; v.i = in0;      // fixed-point for FX inputs, raw bits for i32/u32
    ccvm_set_input(&vm, 0, v);     // by input index
    ccvm_eval(&vm, dt_us);          // runs to completion; dt in microseconds (u32)
    ccvm_fx_t out0 = ccvm_get_output(&vm, 0).i;
}
```

## Rules
- One eval = run whole program to completion. No blocking, no waits.
- Inputs must be set before eval. `dt_us` (uint32_t microseconds, max ~71.58 min) is explicit per eval.
- State persists across evals (caller owns `state[]`).

## Hooks / stepping (`CCVM_ENABLE_HOOKS`)

Observe-only hooks (also used by `ccvm_profile.h`):
```c
struct ccvm_hooks {
    void *user;
    void (*on_eval_begin)(void *user, ccvm_t *vm, uint32_t dt_us);
    void (*on_instr)(void *user, ccvm_t *vm, uint16_t pc, const ccvm_instr_t *ins);
    void (*on_eval_end)(void *user, ccvm_t *vm);
};
void ccvm_set_hooks(ccvm_t *vm, const ccvm_hooks_t *hooks);
```

Resumable single-instruction stepping for PC tools:
```c
bool ccvm_eval_begin(ccvm_t *vm, uint32_t dt_us);
int  ccvm_eval_step(ccvm_t *vm); // CCVM_STEP_RUNNING / CCVM_STEP_DONE / CCVM_STEP_ERROR
void ccvm_eval_abort(ccvm_t *vm);
uint32_t ccvm_get_slot_bits(const ccvm_t *vm, uint32_t slot);
uint32_t ccvm_get_state_bits(const ccvm_t *vm, uint32_t index);
```

`ccvm_eval_step()` executes exactly one instruction (calling `on_instr` first), and
returns `CCVM_STEP_DONE` after `CCVM_OP_END`/the end of the instruction stream
(calling `on_eval_end`). When `CCVM_ENABLE_HOOKS` is not defined, none of the
step state or functions exist and the default hot path (including threaded
dispatch) is unchanged.

## Timing and initial state
- `dt_us` (uint32_t microseconds) is passed to every `ccvm_eval()` and used by
  time-based ops. Max single `dt_us` is 4,294,967,295 (~71.58 minutes).
  Time constants/accumulators are integer microseconds.
  `LPF_1P` takes `tau_us` in its constant operand and computes a Q16.16
  coefficient `alpha = 1 - exp(-dt_us / tau_us)` via `ccvm_fx_lpf_alpha()`
  (integer helper in `vm/ccvm_fx.h`, no libm), so its response is independent
  of eval rate (`dt_us == 0` does not advance; `tau_us == 0` is immediate).
- All arithmetic is integer or signed fixed point (`ccvm_fx_t`; Q16.16 by
  default, with Q24.8/Q8.24 presets). `ccvm_value_t` is `{ int32_t i; uint32_t u; }`; FX values
  are stored in `.i` (`CCVM_FX_ONE = 65536`). Boolean op results are FX
  `CCVM_FX_ONE`/`0`; truthiness tests raw bits != 0.
- `CCVM_OP_INIT_STATE` (`dst` = flag state word, `a` = value state word,
  `b` = init slot) latches an input slot into node state on the first eval after
  `ccvm_init()`; the builder emits it automatically when a node's init input is
  attached with `ccvm_build_attach_init()`. Stateful nodes with a held value or
  history expose this init input; `MIN_HOLD`/`MAX_HOLD` use state words
  `[value, has_value]`.
