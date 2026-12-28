#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "unity.h"
#include "ccvm.h"
#include "ccvm_build.h"
#include "test_fx.h"

void setUp(void) {}
void tearDown(void) {}

static ccvm_fx_t run_prog(const uint8_t *blob, size_t size, int in0, int in1) {
    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(blob, (uint32_t)size, &prog));
    ccvm_value_t slots[64]; uint32_t state[64];
    ccvm_t vm; ccvm_init(&vm, &prog, slots, state);
    if (ccvm_program_input_count(&prog) >= 1) { ccvm_value_t v; v.i=(ccvm_fx_t)(in0 * CCVM_FX_ONE); ccvm_set_input(&vm,0,v); }
    if (ccvm_program_input_count(&prog) >= 2) { ccvm_value_t v; v.i=(ccvm_fx_t)(in1 * CCVM_FX_ONE); ccvm_set_input(&vm,1,v); }
    ccvm_eval(&vm, 1000);
    return ccvm_get_output(&vm,0).i;
}

static void build_binop(uint16_t op, uint8_t **out, size_t *sz) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t a = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t c = ccvm_build_input(b,2,CCVM_TYPE_FX);
    ccvm_ref_t r = ccvm_build_op2(b,op,a,c);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,out,sz));
    ccvm_build_free(b);
}

static void test_arith(void) {
    uint8_t *blob=NULL; size_t sz=0; ccvm_fx_t out=0;
    build_binop(CCVM_OP_ADD,&blob,&sz); out = run_prog(blob,sz,2,3); TEST_ASSERT_INT32_WITHIN(2, FXF(5), out); free(blob);
    build_binop(CCVM_OP_SUB,&blob,&sz); out = run_prog(blob,sz,5,3); TEST_ASSERT_INT32_WITHIN(2, FXF(2), out); free(blob);
    build_binop(CCVM_OP_MUL,&blob,&sz); out = run_prog(blob,sz,4,3); TEST_ASSERT_INT32_WITHIN(2, FXF(12), out); free(blob);
    build_binop(CCVM_OP_DIV,&blob,&sz); out = run_prog(blob,sz,6,3); TEST_ASSERT_INT32_WITHIN(2, FXF(2), out); free(blob);
    build_binop(CCVM_OP_DIV,&blob,&sz); out = run_prog(blob,sz,6,0); TEST_ASSERT_INT32_WITHIN(2, FXF(0), out); free(blob); /* div0 */
}

static void test_cmp_logic(void) {
    uint8_t *blob=NULL; size_t sz=0; ccvm_fx_t out=0;
    build_binop(CCVM_OP_CMP_GT,&blob,&sz); out = run_prog(blob,sz,5,3); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_CMP_GT,&blob,&sz); out = run_prog(blob,sz,2,3); TEST_ASSERT_INT32_WITHIN(2, FXF(0), out); free(blob);
    build_binop(CCVM_OP_CMP_LT,&blob,&sz); out = run_prog(blob,sz,2,3); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_CMP_EQ,&blob,&sz); out = run_prog(blob,sz,3,3); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_CMP_NE,&blob,&sz); out = run_prog(blob,sz,3,4); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_AND,&blob,&sz); out = run_prog(blob,sz,1,1); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_AND,&blob,&sz); out = run_prog(blob,sz,1,0); TEST_ASSERT_INT32_WITHIN(2, FXF(0), out); free(blob);
    build_binop(CCVM_OP_OR,&blob,&sz); out = run_prog(blob,sz,0,1); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
}

static void test_unary(void) {
    uint8_t *blob=NULL; size_t sz=0; ccvm_fx_t out=0;
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t a = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t r = ccvm_build_op1(b,CCVM_OP_NEG,a);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    out = run_prog(blob,sz,5,0); TEST_ASSERT_INT32_WITHIN(2, FXF(-5), out); free(blob);

    b = ccvm_build_new();
    a = ccvm_build_input(b,1,CCVM_TYPE_FX);
    r = ccvm_build_op1(b,CCVM_OP_ABS,a);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    out = run_prog(blob,sz,-7,0); TEST_ASSERT_INT32_WITHIN(2, FXF(7), out); free(blob);

    b = ccvm_build_new();
    a = ccvm_build_input(b,1,CCVM_TYPE_FX);
    r = ccvm_build_op1(b,CCVM_OP_NOT,a);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    out = run_prog(blob,sz,0,0); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
}

static void test_clamp_and_mux(void) {
    uint8_t *blob=NULL; size_t sz=0; ccvm_fx_t out=0;
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t lo = ccvm_build_const_fx(b, FXF(0.0f));
    ccvm_ref_t hi = ccvm_build_const_fx(b, FXF(10.0f));
    ccvm_ref_t r = ccvm_build_op3(b,CCVM_OP_CLAMP,x,lo,hi);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    out = run_prog(blob,sz,-5,0); TEST_ASSERT_INT32_WITHIN(2, FXF(0), out);
    out = run_prog(blob,sz,5,0); TEST_ASSERT_INT32_WITHIN(2, FXF(5), out);
    out = run_prog(blob,sz,15,0); TEST_ASSERT_INT32_WITHIN(2, FXF(10), out);
    free(blob);

    b = ccvm_build_new();
    ccvm_ref_t cond = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t av = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t bv = ccvm_build_const_fx(b, FXF(9.0f));
    r = ccvm_build_op3(b,CCVM_OP_MUX,cond,av,bv);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    out = run_prog(blob,sz,0,0); TEST_ASSERT_INT32_WITHIN(2, FXF(2), out);
    out = run_prog(blob,sz,1,0); TEST_ASSERT_INT32_WITHIN(2, FXF(9), out);
    free(blob);
}

static void test_more_ops(void) {
    uint8_t *blob=NULL; size_t sz=0; ccvm_fx_t out=0;
    build_binop(CCVM_OP_CMP_LE,&blob,&sz); out = run_prog(blob,sz,3,3); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_CMP_LE,&blob,&sz); out = run_prog(blob,sz,4,3); TEST_ASSERT_INT32_WITHIN(2, FXF(0), out); free(blob);
    build_binop(CCVM_OP_CMP_GE,&blob,&sz); out = run_prog(blob,sz,3,3); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_XOR,&blob,&sz); out = run_prog(blob,sz,1,0); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    build_binop(CCVM_OP_XOR,&blob,&sz); out = run_prog(blob,sz,1,1); TEST_ASSERT_INT32_WITHIN(2, FXF(0), out); free(blob);
    build_binop(CCVM_OP_MIN,&blob,&sz); out = run_prog(blob,sz,3,7); TEST_ASSERT_INT32_WITHIN(2, FXF(3), out); free(blob);
    build_binop(CCVM_OP_MAX,&blob,&sz); out = run_prog(blob,sz,3,7); TEST_ASSERT_INT32_WITHIN(2, FXF(7), out); free(blob);
}

static void test_high_value_ops(void) {
    uint8_t *blob=NULL; size_t sz=0; ccvm_fx_t out=0;
    build_binop(CCVM_OP_MOD,&blob,&sz); out = run_prog(blob,sz,10,3); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);
    /* in_range */
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t x=ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t lo=ccvm_build_const_fx(b, FXF(2)); ccvm_ref_t hi=ccvm_build_const_fx(b, FXF(5));
    ccvm_ref_t r=ccvm_build_op3(b,CCVM_OP_IN_RANGE,x,lo,hi);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r); TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    out = run_prog(blob,sz,3,0); TEST_ASSERT_INT32_WITHIN(2, FXF(1), out); free(blob);

    /* bitwise/shift on i32 */
    b=ccvm_build_new();
    ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32);
    r=ccvm_build_op2(b,CCVM_OP_BIT_AND,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t va; va.i=6; ccvm_value_t vb; vb.i=3; ccvm_set_input(&vm,0,va); ccvm_set_input(&vm,1,vb); ccvm_eval(&vm,0);
    TEST_ASSERT_EQUAL_INT32(2, ccvm_get_output(&vm,0).i); free(blob);

    b=ccvm_build_new(); a=ccvm_build_input(b,1,CCVM_TYPE_I32); c=ccvm_build_input(b,2,CCVM_TYPE_I32);
    r=ccvm_build_op2(b,CCVM_OP_SHL,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog)); ccvm_init(&vm,&prog,slots,state);
    va.i=1; vb.i=3; ccvm_set_input(&vm,0,va); ccvm_set_input(&vm,1,vb); ccvm_eval(&vm,0);
    TEST_ASSERT_EQUAL_INT32(8, ccvm_get_output(&vm,0).i); free(blob);
}

static void test_scale(void) {
    /* build manually: out = in*2 + 3 */
    uint8_t buf[256]; memset(buf,0,sizeof(buf));
    ccvm_header_t *h=(ccvm_header_t*)buf;
    h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
    h->instr_count=2; h->slot_count=2; h->state_words=0; h->const_count=2; h->input_count=1; h->output_count=1;
    uint32_t off=sizeof(*h);
    uint8_t *p=buf+off;
    /* SCALE dst=1 a=in0 b=const0 c=const1 */
    p[0]=CCVM_OP_SCALE; p[1]=0; p[2]=1; p[3]=0; p[4]=0; p[5]=0; p[6]=0; p[7]=0; p[8]=1; p[9]=0; p[10]=0; p[11]=0; p+=12;
    p[0]=CCVM_OP_END; p+=12;
    off = (uint32_t)(sizeof(*h) + 24); off = (off+3)&~3u;
    ccvm_fx_t c0=FXF(2.0f), c1=FXF(3.0f); memcpy(buf+off,&c0,4); off+=4; memcpy(buf+off,&c1,4); off+=4;
    /* input desc id=1 slot=0 */
    buf[off]=1;buf[off+4]=0;buf[off+6]=0; off+=8; off=(off+3)&~3u;
    /* output desc id=2 slot=1 */
    buf[off]=2;buf[off+4]=1;buf[off+6]=0; off+=8; off=(off+3)&~3u;
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,off,&prog));
    ccvm_value_t slots[4]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.i=FXF(4.0f); ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(11.0f), ccvm_get_output(&vm,0).i);
}


static uint32_t run_prog_u32(const uint8_t *blob, size_t size) {
    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(blob, (uint32_t)size, &prog));
    ccvm_value_t slots[64]; uint32_t state[64];
    ccvm_t vm; ccvm_init(&vm, &prog, slots, state);
    ccvm_eval(&vm, 1000);
    return ccvm_get_output(&vm, 0).u;
}

static void build_u32_binop(uint16_t op, int32_t a, int32_t b, uint8_t **out, size_t *sz) {
    ccvm_builder_t *bb = ccvm_build_new();
    ccvm_ref_t ra = ccvm_build_const_i32(bb, a);
    ccvm_ref_t rb = ccvm_build_const_i32(bb, b);
    ccvm_ref_t r = ccvm_build_op2(bb, op, ra, rb);
    ccvm_build_output(bb, 10, CCVM_TYPE_U32, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(bb, out, sz));
    ccvm_build_free(bb);
}

static void test_u32_ops(void) {
    uint8_t *blob=NULL; size_t sz=0;
    build_u32_binop(CCVM_OP_DIV_U32, (int32_t)0xFFFFFFFFu, 10, &blob, &sz);
    TEST_ASSERT_EQUAL_UINT32(429496729u, run_prog_u32(blob, sz)); free(blob);
    build_u32_binop(CCVM_OP_MOD_U32, (int32_t)0xFFFFFFFFu, 10, &blob, &sz);
    TEST_ASSERT_EQUAL_UINT32(5u, run_prog_u32(blob, sz)); free(blob);
    build_u32_binop(CCVM_OP_SHR_U32, (int32_t)0x80000000u, 1, &blob, &sz);
    TEST_ASSERT_EQUAL_UINT32(0x40000000u, run_prog_u32(blob, sz)); free(blob);
    build_u32_binop(CCVM_OP_CMP_LT_U32, 1, (int32_t)0xFFFFFFFFu, &blob, &sz);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)CCVM_FX_ONE, run_prog_u32(blob, sz)); free(blob);

    /* CLAMP_U32 */
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_const_i32(b, (int32_t)0xFFFFFFFFu);
    ccvm_ref_t lo = ccvm_build_const_i32(b, 0);
    ccvm_ref_t hi = ccvm_build_const_i32(b, 100);
    ccvm_ref_t r = ccvm_build_op3(b, CCVM_OP_CLAMP_U32, x, lo, hi);
    ccvm_build_output(b, 10, CCVM_TYPE_U32, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_UINT32(100u, run_prog_u32(blob, sz)); free(blob);

    /* U32_TO_FX saturates at Q16.16 max */
    b = ccvm_build_new();
    x = ccvm_build_const_i32(b, (int32_t)0xFFFFFFFFu);
    r = ccvm_build_op1(b, CCVM_OP_U32_TO_FX, x);
    ccvm_build_output(b, 10, CCVM_TYPE_FX, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_UINT32((uint32_t)CCVM_FX_MAX, run_prog_u32(blob, sz)); free(blob);

    /* FX_TO_U32 saturation and negative clamp */
    b = ccvm_build_new();
    x = ccvm_build_const_fx(b, CCVM_FX_MAX);
    r = ccvm_build_op1(b, CCVM_OP_FX_TO_U32, x);
    ccvm_build_output(b, 10, CCVM_TYPE_U32, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_UINT32(32767u, run_prog_u32(blob, sz)); free(blob);

    b = ccvm_build_new();
    x = ccvm_build_const_fx(b, FXF(-1.0f));
    r = ccvm_build_op1(b, CCVM_OP_FX_TO_U32, x);
    ccvm_build_output(b, 10, CCVM_TYPE_U32, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_UINT32(0u, run_prog_u32(blob, sz)); free(blob);
}


static void test_fx_shift_ops(void) {
    uint8_t *blob=NULL; size_t sz=0;
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t a = ccvm_build_const_fx(b, FXF(1.5f));
    ccvm_ref_t r = ccvm_build_op1(b, CCVM_OP_FX_SHL, a);
    ccvm_build_set_flags(b, r, 4);
    ccvm_build_output(b, 1, CCVM_TYPE_FX, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_INT32(FXF(24.0f), run_prog_u32(blob, sz)); free(blob);

    b = ccvm_build_new();
    a = ccvm_build_const_fx(b, FXF(16.0f));
    r = ccvm_build_op1(b, CCVM_OP_FX_SHR, a);
    ccvm_build_set_flags(b, r, 2);
    ccvm_build_output(b, 1, CCVM_TYPE_FX, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_INT32(FXF(4.0f), run_prog_u32(blob, sz)); free(blob);

    b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_const_fx(b, FXF(2.5f));
    ccvm_ref_t y = ccvm_build_const_fx(b, FXF(2.5f));
    r = ccvm_build_op2(b, CCVM_OP_FX_MUL_SHIFT, x, y);
    ccvm_build_set_flags(b, r, 16);
    ccvm_build_output(b, 1, CCVM_TYPE_FX, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_INT32(FXF(6.25f), run_prog_u32(blob, sz)); free(blob);

    b = ccvm_build_new();
    x = ccvm_build_const_fx(b, FXF(6.0f));
    y = ccvm_build_const_fx(b, FXF(2.0f));
    r = ccvm_build_op2(b, CCVM_OP_FX_DIV_SHIFT, x, y);
    ccvm_build_set_flags(b, r, 16);
    ccvm_build_output(b, 1, CCVM_TYPE_FX, r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    TEST_ASSERT_EQUAL_INT32(FXF(3.0f), run_prog_u32(blob, sz)); free(blob);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_arith);
    RUN_TEST(test_cmp_logic);
    RUN_TEST(test_unary);
    RUN_TEST(test_clamp_and_mux);
    RUN_TEST(test_more_ops);
    RUN_TEST(test_high_value_ops);
    RUN_TEST(test_scale);
    RUN_TEST(test_u32_ops);
    RUN_TEST(test_fx_shift_ops);
    return UNITY_END();
}
