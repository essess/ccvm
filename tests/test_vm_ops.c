#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "unity.h"
#include "ccvm.h"
#include "ccvm_build.h"

void setUp(void) {}
void tearDown(void) {}

static void run_prog(const uint8_t *blob, size_t size, float in0, float in1, float *out0) {
    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(blob, (uint32_t)size, &prog));
    ccvm_value_t slots[64]; uint32_t state[64];
    ccvm_t vm; ccvm_init(&vm, &prog, slots, state);
    if (ccvm_program_input_count(&prog) >= 1) { ccvm_value_t v; v.f=in0; ccvm_set_input(&vm,0,v); }
    if (ccvm_program_input_count(&prog) >= 2) { ccvm_value_t v; v.f=in1; ccvm_set_input(&vm,1,v); }
    ccvm_eval(&vm, 1.0f);
    *out0 = ccvm_get_output(&vm,0).f;
}

static void build_binop(uint16_t op, uint8_t **out, size_t *sz) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t a = ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t c = ccvm_build_input(b,2,CCVM_TYPE_F32);
    ccvm_ref_t r = ccvm_build_op2(b,op,a,c);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,out,sz));
    ccvm_build_free(b);
}

static void test_arith(void) {
    uint8_t *blob=NULL; size_t sz=0; float out=0;
    build_binop(CCVM_OP_ADD,&blob,&sz); run_prog(blob,sz,2,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,5,out); free(blob);
    build_binop(CCVM_OP_SUB,&blob,&sz); run_prog(blob,sz,5,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,2,out); free(blob);
    build_binop(CCVM_OP_MUL,&blob,&sz); run_prog(blob,sz,4,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,12,out); free(blob);
    build_binop(CCVM_OP_DIV,&blob,&sz); run_prog(blob,sz,6,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,2,out); free(blob);
    build_binop(CCVM_OP_DIV,&blob,&sz); run_prog(blob,sz,6,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,out); free(blob); /* div0 */
}

static void test_cmp_logic(void) {
    uint8_t *blob=NULL; size_t sz=0; float out=0;
    build_binop(CCVM_OP_CMP_GT,&blob,&sz); run_prog(blob,sz,5,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_CMP_GT,&blob,&sz); run_prog(blob,sz,2,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,out); free(blob);
    build_binop(CCVM_OP_CMP_LT,&blob,&sz); run_prog(blob,sz,2,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_CMP_EQ,&blob,&sz); run_prog(blob,sz,3,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_CMP_NE,&blob,&sz); run_prog(blob,sz,3,4,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_AND,&blob,&sz); run_prog(blob,sz,1,1,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_AND,&blob,&sz); run_prog(blob,sz,1,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,out); free(blob);
    build_binop(CCVM_OP_OR,&blob,&sz); run_prog(blob,sz,0,1,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
}

static void test_unary(void) {
    uint8_t *blob=NULL; size_t sz=0; float out=0;
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t a = ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t r = ccvm_build_op1(b,CCVM_OP_NEG,a);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    run_prog(blob,sz,5,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,-5,out); free(blob);

    b = ccvm_build_new();
    a = ccvm_build_input(b,1,CCVM_TYPE_F32);
    r = ccvm_build_op1(b,CCVM_OP_ABS,a);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    run_prog(blob,sz,-7,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,7,out); free(blob);

    b = ccvm_build_new();
    a = ccvm_build_input(b,1,CCVM_TYPE_F32);
    r = ccvm_build_op1(b,CCVM_OP_NOT,a);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    run_prog(blob,sz,0,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
}

static void test_clamp_and_mux(void) {
    uint8_t *blob=NULL; size_t sz=0; float out=0;
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t lo = ccvm_build_const_f32(b,0.0f);
    ccvm_ref_t hi = ccvm_build_const_f32(b,10.0f);
    ccvm_ref_t r = ccvm_build_op3(b,CCVM_OP_CLAMP,x,lo,hi);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    run_prog(blob,sz,-5,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,out);
    run_prog(blob,sz,5,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,5,out);
    run_prog(blob,sz,15,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,10,out);
    free(blob);

    b = ccvm_build_new();
    ccvm_ref_t cond = ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t av = ccvm_build_const_f32(b,2.0f);
    ccvm_ref_t bv = ccvm_build_const_f32(b,9.0f);
    r = ccvm_build_op3(b,CCVM_OP_MUX,cond,av,bv);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r);
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    run_prog(blob,sz,0,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,2,out);
    run_prog(blob,sz,1,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,9,out);
    free(blob);
}

static void test_more_ops(void) {
    uint8_t *blob=NULL; size_t sz=0; float out=0;
    build_binop(CCVM_OP_CMP_LE,&blob,&sz); run_prog(blob,sz,3,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_CMP_LE,&blob,&sz); run_prog(blob,sz,4,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,out); free(blob);
    build_binop(CCVM_OP_CMP_GE,&blob,&sz); run_prog(blob,sz,3,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_XOR,&blob,&sz); run_prog(blob,sz,1,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    build_binop(CCVM_OP_XOR,&blob,&sz); run_prog(blob,sz,1,1,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,out); free(blob);
    build_binop(CCVM_OP_MIN,&blob,&sz); run_prog(blob,sz,3,7,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,3,out); free(blob);
    build_binop(CCVM_OP_MAX,&blob,&sz); run_prog(blob,sz,3,7,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,7,out); free(blob);
}

static void test_high_value_ops(void) {
    uint8_t *blob=NULL; size_t sz=0; float out=0;
    build_binop(CCVM_OP_MOD,&blob,&sz); run_prog(blob,sz,10,3,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);
    /* in_range */
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t x=ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t lo=ccvm_build_const_f32(b,2); ccvm_ref_t hi=ccvm_build_const_f32(b,5);
    ccvm_ref_t r=ccvm_build_op3(b,CCVM_OP_IN_RANGE,x,lo,hi);
    ccvm_build_output(b,10,CCVM_TYPE_F32,r); TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz)); ccvm_build_free(b);
    run_prog(blob,sz,3,0,&out); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,out); free(blob);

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
    float c0=2.0f, c1=3.0f; memcpy(buf+off,&c0,4); off+=4; memcpy(buf+off,&c1,4); off+=4;
    /* input desc id=1 slot=0 */
    buf[off]=1;buf[off+4]=0;buf[off+6]=0; off+=8; off=(off+3)&~3u;
    /* output desc id=2 slot=1 */
    buf[off]=2;buf[off+4]=1;buf[off+6]=0; off+=8; off=(off+3)&~3u;
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,off,&prog));
    ccvm_value_t slots[4]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=4.0f; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 11.0f, ccvm_get_output(&vm,0).f);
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
    return UNITY_END();
}
