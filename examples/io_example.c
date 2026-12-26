/* Example: load a .bb blob and drive it by I/O id.
 *
 * The blob is self-describing: each input/output carries an id. The host
 * resolves id -> index once (at load/swap time), then drives I/O by index.
 */
#include <stdio.h>
#include <stdint.h>
#include "ccvm.h"

extern const unsigned char ccvm_image[];
extern unsigned int ccvm_image_len;

/* Host-side agreed-upon ids (could be channel ids or name hashes). */
#define ID_IN_A   10
#define ID_IN_B   11
#define ID_OUT_R  20

int main(void) {
    ccvm_program_t prog;
    if (!ccvm_program_load(ccvm_image, ccvm_image_len, &prog)) {
        fprintf(stderr, "bad blob\n");
        return 1;
    }

    /* Resolve ids -> indices once (swap-safe). */
    int in_a = ccvm_find_input(&prog, ID_IN_A);
    int in_b = ccvm_find_input(&prog, ID_IN_B);
    int out_r = ccvm_find_output(&prog, ID_OUT_R);
    if (in_a < 0 || in_b < 0 || out_r < 0) {
        fprintf(stderr, "missing expected I/O\n");
        return 1;
    }

    ccvm_value_t slots[64];
    uint32_t state[64];
    ccvm_t vm;
    ccvm_init(&vm, &prog, slots, state);

    ccvm_value_t v; v.f = 3.5f; ccvm_set_input(&vm, (uint32_t)in_a, v);
    v.f = 2.25f; ccvm_set_input(&vm, (uint32_t)in_b, v);

    ccvm_eval(&vm, 16.0f);

    printf("result = %f\n", ccvm_get_output(&vm, (uint32_t)out_r).f);
    return 0;
}