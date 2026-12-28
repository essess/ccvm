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

    ccvm_value_t v;
    v.i = 3 * CCVM_FX_ONE + CCVM_FX_ONE / 2;     /* 3.5 in Q16.16 */
    ccvm_set_input(&vm, (uint32_t)in_a, v);
    v.i = 2 * CCVM_FX_ONE + CCVM_FX_ONE / 4;     /* 2.25 in Q16.16 */
    ccvm_set_input(&vm, (uint32_t)in_b, v);

    ccvm_eval(&vm, 16000u); /* 16 ms in microseconds */

    ccvm_fx_t res = ccvm_get_output(&vm, (uint32_t)out_r).i;
    printf("result = %d.%04d (Q16.16 bits=0x%08x)\n", (int)(res / CCVM_FX_ONE),
        (int)(((long)(res % CCVM_FX_ONE) * 10000) / CCVM_FX_ONE), (uint32_t)res);
    return 0;
}