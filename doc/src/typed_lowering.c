#include <stdio.h>
#include <stdint.h>
#include "ccvm_build.h"
#include "ccvm_typed.h"
int main(void){
    /* generic ops on i32 inputs get lowered; i32 const fold happens at O2 */
    ccvm_builder_t *b=ccvm_build_new(); ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t x = ccvm_build_input(b,1,CCVM_TYPE_I32);
    ccvm_ref_t y = ccvm_build_input(b,2,CCVM_TYPE_I32);
    ccvm_ref_t c2 = ccvm_build_const_i32(b,2);
    ccvm_ref_t c3 = ccvm_build_const_i32(b,3);
    ccvm_ref_t sumc = ccvm_build_op2(b,CCVM_OP_ADD, c2, c3); /* generic add on i32 consts */
    ccvm_ref_t sum = ccvm_build_op2(b,CCVM_OP_ADD, x, y);   /* generic add on i32 inputs */
    ccvm_ref_t prod = ccvm_build_op2(b,CCVM_OP_MUL, sum, sumc);
    ccvm_ref_t asf = ccvm_build_op1(b,CCVM_OP_I32_TO_F32, prod);
    ccvm_ref_t back = ccvm_build_op1(b,CCVM_OP_F32_TO_I32, asf); /* cast round trip */
    ccvm_build_output(b,10,CCVM_TYPE_I32,back);
    ccvm_build_emit_file(b, "/tmp/opencode/typed_o0.bb"); ccvm_build_free(b);

    b=ccvm_build_new(); ccvm_build_set_opt(b, CCVM_OPT_O2);
    x = ccvm_build_input(b,1,CCVM_TYPE_I32);
    y = ccvm_build_input(b,2,CCVM_TYPE_I32);
    c2 = ccvm_build_const_i32(b,2);
    c3 = ccvm_build_const_i32(b,3);
    sumc = ccvm_build_op2(b,CCVM_OP_ADD, c2, c3);
    sum = ccvm_build_op2(b,CCVM_OP_ADD, x, y);
    prod = ccvm_build_op2(b,CCVM_OP_MUL, sum, sumc);
    asf = ccvm_build_op1(b,CCVM_OP_I32_TO_F32, prod);
    back = ccvm_build_op1(b,CCVM_OP_F32_TO_I32, asf);
    ccvm_build_output(b,10,CCVM_TYPE_I32,back);
    ccvm_build_emit_file(b, "/tmp/opencode/typed_o2.bb"); ccvm_build_free(b);
    return 0;
}
