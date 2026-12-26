#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "ccvm.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    ccvm_program_t prog;
    if (!ccvm_program_load(data, (uint32_t)size, &prog)) return 0;

    uint32_t slot_count = ccvm_program_slot_count(&prog);
    uint32_t state_words = ccvm_program_state_words(&prog);
    uint32_t in_count = ccvm_program_input_count(&prog);
    uint32_t out_count = ccvm_program_output_count(&prog);

    /* cap allocations to avoid OOM in fuzzer process */
    if (slot_count > 4096 || state_words > 4096 || in_count > 4096 || out_count > 4096) return 0;

    ccvm_value_t slots[4096];
    uint32_t state[4096];
    ccvm_t vm;
    ccvm_init(&vm, &prog, slots, state);

    /* set inputs from fuzz bytes */
    for (uint32_t i = 0; i < in_count && (i * 4 + 4) <= size; i++) {
        ccvm_value_t v;
        memcpy(&v, data + i * 4, 4);
        ccvm_set_input(&vm, i, v);
    }

    ccvm_eval(&vm, 16.0f);
    for (uint32_t i = 0; i < out_count; i++) {
        (void)ccvm_get_output(&vm, i);
    }
    /* eval twice to exercise state persistence */
    ccvm_eval(&vm, 0.0f);
    return 0;
}
