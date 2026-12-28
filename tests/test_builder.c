#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "unity.h"
#include "ccvm.h"
#include "ccvm_build.h"
#include "ccvm_typed.h"
#include "test_fx.h"

void setUp(void) {}
void tearDown(void) {}

static void test_build_add_and_eval(void) {
    ccvm_builder_t *b = ccvm_build_new();
    TEST_ASSERT_NOT_NULL(b);

    ccvm_ref_t in_a = ccvm_build_input(b, 10, CCVM_TYPE_FX);
    ccvm_ref_t in_b = ccvm_build_input(b, 11, CCVM_TYPE_FX);
    ccvm_ref_t sum = ccvm_build_op2(b, CCVM_OP_ADD, in_a, in_b);
    ccvm_build_output(b, 20, CCVM_TYPE_FX, sum);

    uint8_t *blob = NULL; size_t size = 0;
    TEST_ASSERT_TRUE_MESSAGE(ccvm_build_emit(b, &blob, &size), ccvm_build_error(b));
    TEST_ASSERT_NOT_NULL(blob);
    TEST_ASSERT_TRUE(size > 0);

    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(blob, (uint32_t)size, &prog));

    ccvm_value_t slots[16];
    uint32_t state[4] = {0};
    ccvm_t vm;
    ccvm_init(&vm, &prog, slots, state);

    int ia = ccvm_find_input(&prog, 10);
    int ib = ccvm_find_input(&prog, 11);
    int out = ccvm_find_output(&prog, 20);
    TEST_ASSERT_EQUAL_INT(0, ia);
    TEST_ASSERT_EQUAL_INT(1, ib);
    TEST_ASSERT_EQUAL_INT(0, out);

    ccvm_value_t v; v.i = FXF(3.5f); ccvm_set_input(&vm, (uint32_t)ia, v);
    v.i = FXF(2.25f); ccvm_set_input(&vm, (uint32_t)ib, v);
    ccvm_eval(&vm, 16000);
    TEST_ASSERT_INT32_WITHIN(2, FXF(5.75f), ccvm_get_output(&vm, (uint32_t)out).i);

    free(blob);
    ccvm_build_free(b);
}

static void test_build_const_mul(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in_a = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t two = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t prod = ccvm_build_op2(b, CCVM_OP_MUL, in_a, two);
    ccvm_build_output(b, 100, CCVM_TYPE_FX, prod);

    uint8_t *blob = NULL; size_t size = 0;
    TEST_ASSERT_TRUE(ccvm_build_emit(b, &blob, &size));

    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(blob, (uint32_t)size, &prog));
    ccvm_value_t slots[16]; uint32_t state[1]={0};
    ccvm_t vm; ccvm_init(&vm, &prog, slots, state);
    ccvm_value_t v; v.i = FXF(7.0f); ccvm_set_input(&vm, 0, v);
    ccvm_eval(&vm, 0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(14.0f), ccvm_get_output(&vm, 0).i);

    free(blob);
    ccvm_build_free(b);
}

static void test_slot_reuse(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0); /* no DCE/fold, but slot reuse still happens */
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t c1 = ccvm_build_const_fx(b, FXF(1.0f));
    ccvm_ref_t r = ccvm_build_op2(b, CCVM_OP_ADD, in, c1);
    for (int i=0;i<20;i++) {
        ccvm_ref_t c = ccvm_build_const_fx(b, FXF(1.0f));
        r = ccvm_build_op2(b, CCVM_OP_ADD, r, c);
    }
    ccvm_build_output(b, 2, CCVM_TYPE_FX, r);
    uint8_t *blob=NULL; size_t size=0;
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&size));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)size,&prog));
    /* 1 input + limited reused slots, should be much less than 1+1+20+20 */
    TEST_ASSERT_TRUE(ccvm_program_slot_count(&prog) < 10);
    free(blob); ccvm_build_free(b);
}

static void test_const_fold_and_dce(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t c2 = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t c3 = ccvm_build_const_fx(b, FXF(3.0f));
    ccvm_ref_t sum = ccvm_build_op2(b, CCVM_OP_ADD, c2, c3); /* folds to 5 */
    ccvm_ref_t dead = ccvm_build_const_fx(b, FXF(99.0f)); /* dead */
    (void)dead;
    ccvm_build_output(b, 1, CCVM_TYPE_FX, sum);
    uint8_t *blob=NULL; size_t size=0;
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&size));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)size,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0};
    ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(5.0f), ccvm_get_output(&vm,0).i);
    /* dead const should be gone, folded const should remain small */
    TEST_ASSERT_TRUE(prog.header->instr_count <= 3); /* CONST 5 + END (or similar) */
    free(blob); ccvm_build_free(b);
}

static void test_determinism_same_bytes(void) {
    uint8_t *b1=NULL,*b2=NULL; size_t s1=0,s2=0;
    for (int pass=0; pass<2; pass++) {
        ccvm_builder_t *b = ccvm_build_new();
        ccvm_build_set_opt(b, CCVM_OPT_O2);
        ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_FX);
        ccvm_ref_t c = ccvm_build_const_fx(b, FXF(3.0f));
        ccvm_ref_t m = ccvm_build_op2(b, CCVM_OP_MUL, in, c);
        ccvm_build_output(b, 2, CCVM_TYPE_FX, m);
        bool ok = ccvm_build_emit(b, pass==0?&b1:&b2, pass==0?&s1:&s2);
        TEST_ASSERT_TRUE(ok);
        ccvm_build_free(b);
    }
    TEST_ASSERT_EQUAL_UINT32((uint32_t)s1, (uint32_t)s2);
    TEST_ASSERT_EQUAL_MEMORY(b1, b2, s1);
    free(b1); free(b2);
}

static void test_o0_o2_equivalence(void) {
    /* build same graph at O0 and O2, eval with same inputs, compare outputs */
    uint8_t *blob0=NULL,*blob2=NULL; size_t sz0=0,sz2=0;
    for (int level=0; level<=2; level+=2) {
        ccvm_builder_t *b = ccvm_build_new();
        ccvm_build_set_opt(b, level);
        ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
        ccvm_ref_t y = ccvm_build_input(b, 2, CCVM_TYPE_FX);
        ccvm_ref_t c2 = ccvm_build_const_fx(b, FXF(2.0f));
        ccvm_ref_t c3 = ccvm_build_const_fx(b, FXF(3.0f));
        ccvm_ref_t sumc = ccvm_build_op2(b, CCVM_OP_ADD, c2, c3); /* foldable */
        ccvm_ref_t t1 = ccvm_build_op2(b, CCVM_OP_MUL, x, sumc);
        ccvm_ref_t t2 = ccvm_build_op2(b, CCVM_OP_ADD, x, y);
        ccvm_ref_t t3 = ccvm_build_op2(b, CCVM_OP_ADD, x, y); /* CSE */
        ccvm_ref_t t4 = ccvm_build_op2(b, CCVM_OP_MUL, t2, t3);
        ccvm_ref_t out = ccvm_build_op2(b, CCVM_OP_ADD, t1, t4);
        ccvm_ref_t dead = ccvm_build_op2(b, CCVM_OP_SUB, out, out); (void)dead;
        ccvm_build_output(b, 10, CCVM_TYPE_FX, out);
        uint8_t **bp = (level==0)?&blob0:&blob2; size_t *sp = (level==0)?&sz0:&sz2;
        TEST_ASSERT_TRUE(ccvm_build_emit(b,bp,sp));
        ccvm_build_free(b);
    }
    ccvm_program_t p0,p2;
    TEST_ASSERT_TRUE(ccvm_program_load(blob0,(uint32_t)sz0,&p0));
    TEST_ASSERT_TRUE(ccvm_program_load(blob2,(uint32_t)sz2,&p2));
    ccvm_value_t s0[32], s2v[32]; uint32_t st0[8]={0}, st2[8]={0};
    ccvm_t v0,v2; ccvm_init(&v0,&p0,s0,st0); ccvm_init(&v2,&p2,s2v,st2);
    ccvm_fx_t xs[] = {FXF(0.0f), FXF(1.0f), FXF(-2.5f), FXF(100.0f)};
    ccvm_fx_t ys[] = {FXF(0.0f), FXF(3.0f), FXF(4.5f), FXF(-10.0f)};
    for (int i=0;i<4;i++) {
        ccvm_value_t vx; vx.i = xs[i]; ccvm_set_input(&v0,0,vx); ccvm_set_input(&v2,0,vx);
        ccvm_value_t vy; vy.i = ys[i]; ccvm_set_input(&v0,1,vy); ccvm_set_input(&v2,1,vy);
        ccvm_eval(&v0, 1000); ccvm_eval(&v2, 1000);
        TEST_ASSERT_EQUAL_INT32(ccvm_get_output(&v0,0).i, ccvm_get_output(&v2,0).i);
    }
    free(blob0); free(blob2);
}

static void test_malformed_blob_rejected(void) {
    ccvm_program_t prog;
    uint8_t buf[64]; memset(buf, 0, sizeof(buf));
    TEST_ASSERT_FALSE(ccvm_program_load(buf, sizeof(buf), &prog)); /* bad magic */
    TEST_ASSERT_FALSE(ccvm_program_load(NULL, 0, &prog));
    TEST_ASSERT_FALSE(ccvm_program_load(buf, 4, &prog)); /* too small */
}

static void test_algebraic_identities(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t c0 = ccvm_build_const_fx(b, FXF(0.0f));
    ccvm_ref_t c1 = ccvm_build_const_fx(b, FXF(1.0f));
    ccvm_ref_t r = ccvm_build_op2(b, CCVM_OP_ADD, x, c0); /* x+0 */
    r = ccvm_build_op2(b, CCVM_OP_MUL, r, c1); /* *1 */
    r = ccvm_build_op2(b, CCVM_OP_SUB, r, c0); /* -0 */
    ccvm_build_output(b, 2, CCVM_TYPE_FX, r);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.i = FXF(42.5f); ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(42.5f), ccvm_get_output(&vm,0).i);
    /* should collapse to END only (pass-through) */
    TEST_ASSERT_EQUAL_UINT16(1, prog.header->instr_count);
    free(blob); ccvm_build_free(b);
}

static void test_cse_reuses_node(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t y = ccvm_build_input(b, 2, CCVM_TYPE_FX);
    ccvm_ref_t s1 = ccvm_build_op2(b, CCVM_OP_ADD, x, y);
    ccvm_ref_t s2 = ccvm_build_op2(b, CCVM_OP_ADD, x, y); /* same */
    ccvm_ref_t p = ccvm_build_op2(b, CCVM_OP_MUL, s1, s2);
    ccvm_build_output(b, 10, CCVM_TYPE_FX, p);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    /* ADD once + MUL + END = 3 instrs */
    TEST_ASSERT_EQUAL_UINT16(3, prog.header->instr_count);
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i = FXF(2); ccvm_set_input(&vm,0,vx);
    ccvm_value_t vy; vy.i = FXF(3); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(25.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_o0_keeps_dead_code(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t c2 = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t c3 = ccvm_build_const_fx(b, FXF(3.0f));
    ccvm_ref_t sum = ccvm_build_op2(b, CCVM_OP_ADD, c2, c3);
    ccvm_ref_t dead = ccvm_build_const_fx(b, FXF(99.0f)); (void)dead;
    ccvm_build_output(b, 1, CCVM_TYPE_FX, sum);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    /* O0 should not DCE/fold: CONST 2, CONST 3, ADD, CONST 99, END = 5 */
    TEST_ASSERT_EQUAL_UINT16(5, prog.header->instr_count);
    ccvm_value_t slots[16]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(5.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_const_fold_unary_binary(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t c4 = ccvm_build_const_fx(b, FXF(4.0f));
    ccvm_ref_t c2 = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t div = ccvm_build_op2(b, CCVM_OP_DIV, c4, c2);
    ccvm_ref_t neg = ccvm_build_op1(b, CCVM_OP_NEG, div);
    ccvm_ref_t abs = ccvm_build_op1(b, CCVM_OP_ABS, neg);
    ccvm_build_output(b, 1, CCVM_TYPE_FX, abs);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(2.0f), ccvm_get_output(&vm,0).i);
    TEST_ASSERT_TRUE(prog.header->instr_count <= 3);
    free(blob); ccvm_build_free(b);
}

static void test_golden_blob_size_stable(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t c = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t m = ccvm_build_op2(b, CCVM_OP_MUL, x, c);
    ccvm_build_output(b, 2, CCVM_TYPE_FX, m);
    uint8_t *blob=NULL; size_t sz=0;
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    /* golden: header(24)+instrs(3*12 aligned to 36)+consts(4)+inputs(8)+outputs(8 aligned)=80 */
    TEST_ASSERT_EQUAL_UINT32(80, (uint32_t)sz);
    /* magic "CCVM" as little-endian u32 */
    TEST_ASSERT_EQUAL_UINT8('M', blob[0]);
    TEST_ASSERT_EQUAL_UINT8('V', blob[1]);
    TEST_ASSERT_EQUAL_UINT8('C', blob[2]);
    TEST_ASSERT_EQUAL_UINT8('C', blob[3]);
    free(blob); ccvm_build_free(b);
}

static uint32_t rng_next(uint32_t *s) { uint32_t x=*s; x^=x<<13; x^=x>>17; x^=x<<5; *s=x; return x; }

static void test_builder_table1d(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_fx_t xs[] = {FXF(0.0f),FXF(5.0f),FXF(10.0f)}; ccvm_fx_t ys[] = {FXF(0.0f),FXF(50.0f),FXF(100.0f)};
    ccvm_ref_t t = ccvm_build_table1d(b, in, xs, ys, 3);
    ccvm_build_output(b, 2, CCVM_TYPE_FX, t);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.i = FXF(2.5f); ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(25.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_commutative_cse_and_peephole(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t y = ccvm_build_input(b,2,CCVM_TYPE_FX);
    ccvm_ref_t a1 = ccvm_build_op2(b,CCVM_OP_ADD,x,y);
    ccvm_ref_t a2 = ccvm_build_op2(b,CCVM_OP_ADD,y,x); /* commutative */
    ccvm_ref_t sum = ccvm_build_op2(b,CCVM_OP_MUL,a1,a2);
    /* double neg */
    ccvm_ref_t n1 = ccvm_build_op1(b,CCVM_OP_NEG,x);
    ccvm_ref_t n2 = ccvm_build_op1(b,CCVM_OP_NEG,n1);
    ccvm_ref_t out = ccvm_build_op2(b,CCVM_OP_ADD,sum,n2);
    ccvm_build_output(b,10,CCVM_TYPE_FX,out);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[32]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i = FXF(2); ccvm_value_t vy; vy.i = FXF(3); ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    /* (2+3)*(3+2) + x = 25+2 = 27 */
    TEST_ASSERT_INT32_WITHIN(2, FXF(27.0f), ccvm_get_output(&vm,0).i);
    /* should be small: add, mul, add, neg, neg, end (double NEG kept for saturation semantics) */
    TEST_ASSERT_TRUE(prog.header->instr_count <= 7);
    free(blob); ccvm_build_free(b);
}

static void test_mux_const_fold(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t cond = ccvm_build_const_fx(b, FXF(0.0f));
    ccvm_ref_t a = ccvm_build_const_fx(b, FXF(11.0f));
    ccvm_ref_t c = ccvm_build_const_fx(b, FXF(22.0f));
    ccvm_ref_t r = ccvm_build_op3(b,CCVM_OP_MUX,cond,a,c);
    ccvm_build_output(b,1,CCVM_TYPE_FX,r);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(11.0f), ccvm_get_output(&vm,0).i);
    TEST_ASSERT_TRUE(prog.header->instr_count <= 2);
    free(blob); ccvm_build_free(b);
}

static void test_typed_i32_ops(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_typed_ref_t x = ccvm_typed_input(b, 1, CCVM_TY_I32);
    ccvm_typed_ref_t y = ccvm_typed_input(b, 2, CCVM_TY_I32);
    ccvm_typed_ref_t sum = ccvm_typed_add(b, x, y);
    ccvm_typed_output(b, 10, sum);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i=7; ccvm_value_t vy; vy.i=5; ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_EQUAL_INT32(12, ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_typed_i32_const(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_typed_ref_t x = ccvm_typed_input(b, 1, CCVM_TY_I32);
    ccvm_typed_ref_t c = ccvm_typed_const_i32(b, 5);
    ccvm_typed_ref_t sum = ccvm_typed_add(b, x, c);
    ccvm_typed_output(b, 10, sum);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i=7; ccvm_set_input(&vm,0,vx);
    ccvm_eval(&vm,0);
    TEST_ASSERT_EQUAL_INT32(12, ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_typed_auto_cast(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_typed_ref_t x = ccvm_typed_input(b, 1, CCVM_TY_I32);
    ccvm_typed_ref_t y = ccvm_typed_input(b, 2, CCVM_TY_FX);
    ccvm_typed_ref_t sum = ccvm_typed_add(b, x, y); /* should auto-cast i32->fx */
    TEST_ASSERT_EQUAL((int)CCVM_TY_FX, (int)sum.type);
    ccvm_typed_output(b, 10, sum);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[16]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i=2; ccvm_value_t vy; vy.i = FXF(3.5f); ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(5.5f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_typed_builder(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_typed_ref_t x = ccvm_typed_input(b, 1, CCVM_TY_FX);
    ccvm_typed_ref_t y = ccvm_typed_input(b, 2, CCVM_TY_FX);
    ccvm_typed_ref_t sum = ccvm_typed_add(b, x, y);
    ccvm_typed_ref_t cond = ccvm_typed_gt(b, sum, ccvm_typed_const_fx(b, FXF(10.0f)));
    ccvm_typed_ref_t out = ccvm_typed_select(b, cond, x, y);
    ccvm_typed_output(b, 10, out);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[32]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i = FXF(20); ccvm_value_t vy; vy.i = FXF(1); ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_INT32_WITHIN(2, FXF(1.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_builder_timer_and_counter(void) {
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t run = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t rst = ccvm_build_input(b,2,CCVM_TYPE_FX);
    ccvm_ref_t t = ccvm_build_timer_us(b, run, rst);
    ccvm_build_output(b,10,CCVM_TYPE_U32,t);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t one; one.i=FXF(1.0f); ccvm_value_t zero; zero.i=0;
    ccvm_set_input(&vm,0,one); ccvm_set_input(&vm,1,zero);
    ccvm_eval(&vm,10000); ccvm_eval(&vm,5000);
    TEST_ASSERT_EQUAL_UINT32(15000u, ccvm_get_output(&vm,0).u);
    ccvm_set_input(&vm,1,one); ccvm_eval(&vm,1000); TEST_ASSERT_EQUAL_UINT32(0u, ccvm_get_output(&vm,0).u);
    free(blob); ccvm_build_free(b);
}

static void test_builder_stateful(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t d = ccvm_build_delay_on(b, in, 10000u);
    ccvm_build_output(b, 2, CCVM_TYPE_FX, d);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[8]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.i = FXF(1); ccvm_set_input(&vm,0,v);
    ccvm_eval(&vm,5000); TEST_ASSERT_INT32_WITHIN(2, FXF(0), ccvm_get_output(&vm,0).i);
    ccvm_eval(&vm,5000); TEST_ASSERT_INT32_WITHIN(2, FXF(1), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_random_differential_o0_o2(void) {
    uint32_t seed = 0xC0FFEEu;
    for (int iter=0; iter<200; iter++) {
        uint8_t *blob0=NULL,*blob2=NULL; size_t sz0=0,sz2=0;
        uint32_t s1=seed+iter*101, s2=seed+iter*101;
        for (int level=0; level<=2; level+=2) {
            uint32_t *st = (level==0)?&s1:&s2;
            ccvm_builder_t *b = ccvm_build_new();
            ccvm_build_set_opt(b, level);
            ccvm_ref_t refs[64]; uint32_t nrefs=0;
            uint32_t ninputs = (rng_next(st)%3)+1;
            uint32_t nconsts = (rng_next(st)%4);
            uint32_t nnodes = (rng_next(st)%20)+1;
            uint32_t nouts = (rng_next(st)%2)+1;
            for (uint32_t i=0;i<ninputs && nrefs<64;i++) refs[nrefs++]=ccvm_build_input(b,i+1,CCVM_TYPE_FX);
            for (uint32_t i=0;i<nconsts && nrefs<64;i++) refs[nrefs++]=ccvm_build_const_fx(b, FXF((int)(rng_next(st)%9)-4));
            for (uint32_t i=0;i<nnodes && nrefs<64;i++) {
                uint16_t ops[] = {CCVM_OP_ADD,CCVM_OP_SUB,CCVM_OP_MUL,CCVM_OP_MIN,CCVM_OP_MAX,CCVM_OP_NEG,CCVM_OP_ABS};
                uint16_t op = ops[rng_next(st)%7];
                ccvm_ref_t a = refs[rng_next(st)%nrefs];
                ccvm_ref_t r;
                if (op==CCVM_OP_NEG || op==CCVM_OP_ABS) r = ccvm_build_op1(b,op,a);
                else { ccvm_ref_t bb = refs[rng_next(st)%nrefs]; r = ccvm_build_op2(b,op,a,bb); }
                refs[nrefs++]=r;
            }
            for (uint32_t i=0;i<nouts && nrefs>0;i++) ccvm_build_output(b,100+i,CCVM_TYPE_FX,refs[rng_next(st)%nrefs]);
            uint8_t **bp=(level==0)?&blob0:&blob2; size_t *sp=(level==0)?&sz0:&sz2;
            TEST_ASSERT_TRUE(ccvm_build_emit(b,bp,sp));
            ccvm_build_free(b);
        }
        ccvm_program_t p0,p2;
        TEST_ASSERT_TRUE(ccvm_program_load(blob0,(uint32_t)sz0,&p0));
        TEST_ASSERT_TRUE(ccvm_program_load(blob2,(uint32_t)sz2,&p2));
        ccvm_value_t sl0[128], sl2[128]; uint32_t st0[16]={0}, st2[16]={0};
        ccvm_t v0,v2; ccvm_init(&v0,&p0,sl0,st0); ccvm_init(&v2,&p2,sl2,st2);
        uint32_t ic = ccvm_program_input_count(&p0);
        for (uint32_t i=0;i<ic;i++){ ccvm_value_t v; v.i = (ccvm_fx_t)(((int64_t)((int)i*5-2) * CCVM_FX_ONE) / 4); ccvm_set_input(&v0,i,v); ccvm_set_input(&v2,i,v); }
        ccvm_eval(&v0,1000); ccvm_eval(&v2,1000);
        uint32_t oc = ccvm_program_output_count(&p0);
        TEST_ASSERT_EQUAL_UINT32(oc, ccvm_program_output_count(&p2));
        for (uint32_t i=0;i<oc;i++) {
            TEST_ASSERT_EQUAL_INT32(ccvm_get_output(&v0,i).i, ccvm_get_output(&v2,i).i);
        }
        free(blob0); free(blob2);
    }
}


static void test_const_i32_cse_distinct(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t a = ccvm_build_const_i32(b, 7);
    ccvm_ref_t c = ccvm_build_const_i32(b, 3);
    ccvm_ref_t s = ccvm_build_op2(b, CCVM_OP_SUB_I32, a, c);
    ccvm_build_output(b, 1, CCVM_TYPE_I32, s);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[2]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm, 0);
    TEST_ASSERT_EQUAL_INT32(4, ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_table1d_with_state_init(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t c15 = ccvm_build_const_fx(b, FXF(15.0f));
    ccvm_ref_t c1 = ccvm_build_const_fx(b, FXF(1.0f));
    ccvm_ref_t d = ccvm_build_delay_on(b, c1, 5000u);
    ccvm_fx_t xs[3] = { FXF(0.0f), FXF(10.0f), FXF(20.0f) };
    ccvm_fx_t ys[3] = { FXF(0.0f), FXF(100.0f), FXF(150.0f) };
    ccvm_ref_t t = ccvm_build_table1d(b, c15, xs, ys, 3);
    ccvm_build_output(b, 1, CCVM_TYPE_FX, d);
    ccvm_build_output(b, 2, CCVM_TYPE_FX, t);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[16]; uint32_t state[4]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm, 10000);
    TEST_ASSERT_EQUAL_INT32(FXF(1.0f), ccvm_get_output(&vm,0).i);
    TEST_ASSERT_EQUAL_INT32(FXF(125.0f), ccvm_get_output(&vm,1).i);
    free(blob); ccvm_build_free(b);
}

static void test_builder_debug_info(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_build_set_tag(b, 1);
    ccvm_build_set_name(b, "throttle");
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_build_set_tag(b, 2);
    ccvm_build_set_name(b, "gain");
    ccvm_ref_t c = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_build_set_tag(b, 3);
    ccvm_build_set_name(b, "torque");
    ccvm_ref_t add = ccvm_build_op2(b, CCVM_OP_ADD, in, c);
    ccvm_build_set_tag(b, 4);
    ccvm_build_set_name(b, "torque_out");
    ccvm_build_output(b, 2, CCVM_TYPE_FX, add);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));

    ccvm_build_debug_t dbg;
    TEST_ASSERT_TRUE(ccvm_build_get_debug(b, &dbg));
    TEST_ASSERT_EQUAL_UINT32(2, dbg.node_count);
    TEST_ASSERT_EQUAL_UINT32(2, dbg.nodes[0].tag);
    TEST_ASSERT_EQUAL_UINT16(0, dbg.nodes[0].pc);
    TEST_ASSERT_EQUAL_UINT32(3, dbg.nodes[1].tag);
    TEST_ASSERT_EQUAL_UINT16(1, dbg.nodes[1].pc);
    TEST_ASSERT_EQUAL_UINT32(1, dbg.input_count);
    TEST_ASSERT_EQUAL_UINT32(1, dbg.inputs[0].tag);
    TEST_ASSERT_EQUAL_UINT32(1, dbg.output_count);
    TEST_ASSERT_EQUAL_UINT32(4, dbg.outputs[0].tag);
    TEST_ASSERT_EQUAL_UINT16(dbg.nodes[1].slot, dbg.outputs[0].slot);
    TEST_ASSERT_EQUAL_STRING("gain", dbg.nodes[0].name);
    TEST_ASSERT_EQUAL_STRING("torque", dbg.nodes[1].name);
    TEST_ASSERT_EQUAL_STRING("throttle", dbg.inputs[0].name);
    TEST_ASSERT_EQUAL_STRING("torque_out", dbg.outputs[0].name);
    ccvm_build_debug_free(&dbg);
    TEST_ASSERT_EQUAL_UINT32(0, dbg.node_count);

    free(blob); ccvm_build_free(b);
}


static void test_lpf_dt_invariant(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t lp = ccvm_build_lpf_1p(b, x, 100000u); /* tau = 100 ms */
    ccvm_build_output(b, 2, CCVM_TYPE_FX, lp);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slotsA[8], slotsB[8]; uint32_t stA[4]={0}, stB[4]={0};
    ccvm_t va, vb; ccvm_init(&va,&prog,slotsA,stA); ccvm_init(&vb,&prog,slotsB,stB);
    ccvm_value_t v; v.i = FXF(10.0f); ccvm_set_input(&va, 0, v); ccvm_set_input(&vb, 0, v);
    for (int i = 0; i < 10; i++) ccvm_eval(&va, 10000); /* 10 x 10 ms = 100 ms */
    ccvm_eval(&vb, 100000);                              /* 1 x 100 ms = 100 ms */
    /* 10 * (1 - exp(-1)) ~= 6.3212; FX approximation within ~0.01 */
    TEST_ASSERT_INT32_WITHIN(700, FXF(6.3212f), ccvm_get_output(&va,0).i);
    TEST_ASSERT_INT32_WITHIN(200, ccvm_get_output(&va,0).i, ccvm_get_output(&vb,0).i);

    /* dt = 0 must not advance the filter */
    ccvm_fx_t before = ccvm_get_output(&va,0).i;
    ccvm_eval(&va, 0);
    TEST_ASSERT_EQUAL_INT32(before, ccvm_get_output(&va,0).i);

    /* very large dt saturates to the input */
    ccvm_value_t v2; v2.i = FXF(20.0f); ccvm_set_input(&va, 0, v2);
    ccvm_eval(&va, 1000000000u);
    TEST_ASSERT_INT32_WITHIN(2, FXF(20.0f), ccvm_get_output(&va,0).i);
    free(blob); ccvm_build_free(b);

    /* tau == 0 means immediate */
    b = ccvm_build_new();
    ccvm_ref_t x0 = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t lp0 = ccvm_build_lpf_1p(b, x0, 0u);
    ccvm_build_output(b, 2, CCVM_TYPE_FX, lp0);
    uint8_t *blob0=NULL; size_t sz0=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob0,&sz0));
    ccvm_program_t prog0; TEST_ASSERT_TRUE(ccvm_program_load(blob0,(uint32_t)sz0,&prog0));
    ccvm_value_t s0[4]; uint32_t st0[2]={0}; ccvm_t vm0; ccvm_init(&vm0,&prog0,s0,st0);
    ccvm_value_t v0; v0.i = FXF(9.0f); ccvm_set_input(&vm0, 0, v0);
    ccvm_eval(&vm0, 1000);
    TEST_ASSERT_INT32_WITHIN(2, FXF(9.0f), ccvm_get_output(&vm0,0).i);
    free(blob0); ccvm_build_free(b);
}

static void test_init_state_from_slot(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t init = ccvm_build_input(b, 2, CCVM_TYPE_FX);
    ccvm_build_set_tag(b, 7);
    ccvm_build_set_name(b, "filtered");
    ccvm_ref_t lp = ccvm_build_lpf_1p(b, x, 100000u);
    ccvm_build_attach_init(b, lp, init);
    ccvm_build_set_tag(b, 8);
    ccvm_build_set_name(b, "filtered_out");
    ccvm_build_output(b, 2, CCVM_TYPE_FX, lp);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_build_debug_t dbg;
    TEST_ASSERT_TRUE(ccvm_build_get_debug(b, &dbg));
    TEST_ASSERT_EQUAL_UINT32(1, dbg.node_count);
    TEST_ASSERT_EQUAL_UINT32(7, dbg.nodes[0].tag);
    TEST_ASSERT_EQUAL_UINT16(1, dbg.nodes[0].state_words);
    TEST_ASSERT_EQUAL_STRING("filtered", dbg.nodes[0].name);
    TEST_ASSERT_EQUAL_UINT32(1, dbg.nodes[0].pc);
    TEST_ASSERT_EQUAL_UINT16(CCVM_OP_INIT_STATE, prog.instrs[0].op);
    TEST_ASSERT_EQUAL_UINT16(CCVM_OP_LPF_1P, prog.instrs[dbg.nodes[0].pc].op);
    TEST_ASSERT_EQUAL_UINT32(1, dbg.output_count);
    TEST_ASSERT_EQUAL_STRING("filtered_out", dbg.outputs[0].name);
    ccvm_build_debug_free(&dbg);
    ccvm_value_t slots[16]; uint32_t state[8]={0};
    ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i = FXF(10.0f);
    ccvm_value_t vi; vi.i = FXF(50.0f);
    ccvm_set_input(&vm, 0, vx);
    ccvm_set_input(&vm, 1, vi);
    ccvm_eval(&vm, 100000);
    ccvm_fx_t y1 = ccvm_get_output(&vm,0).i;
    TEST_ASSERT_TRUE(y1 > FXF(24.0f) && y1 < FXF(25.0f)); /* 50 + (1-e^-1)*(10-50) */

    /* init is ignored on subsequent evals */
    vi.i = FXF(99.0f); ccvm_set_input(&vm, 1, vi);
    ccvm_eval(&vm, 100000);
    ccvm_fx_t y2 = ccvm_get_output(&vm,0).i;
    TEST_ASSERT_TRUE(y2 > FXF(10.0f) && y2 < y1);

    /* ccvm_init re-arms init */
    ccvm_init(&vm,&prog,slots,state);
    ccvm_set_input(&vm, 0, vx);
    vi.i = FXF(50.0f); ccvm_set_input(&vm, 1, vi);
    ccvm_eval(&vm, 100000);
    TEST_ASSERT_EQUAL_INT32(y1, ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_init_state_min_hold(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_FX);
    ccvm_ref_t rst = ccvm_build_input(b, 2, CCVM_TYPE_FX);
    ccvm_ref_t init = ccvm_build_input(b, 3, CCVM_TYPE_FX);
    ccvm_ref_t mh = ccvm_build_min_hold(b, x, rst);
    ccvm_build_attach_init(b, mh, init);
    ccvm_build_output(b, 2, CCVM_TYPE_FX, mh);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[16]; uint32_t state[8]={0};
    ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i = FXF(50.0f); ccvm_set_input(&vm, 0, vx);
    ccvm_value_t vr; vr.i = 0; ccvm_set_input(&vm, 1, vr);
    ccvm_value_t vi; vi.i = FXF(40.0f); ccvm_set_input(&vm, 2, vi);
    ccvm_eval(&vm, 10000);
    TEST_ASSERT_INT32_WITHIN(2, FXF(40.0f), ccvm_get_output(&vm,0).i);
    vx.i = FXF(30.0f); ccvm_set_input(&vm, 0, vx);
    ccvm_eval(&vm, 10000);
    TEST_ASSERT_INT32_WITHIN(2, FXF(30.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}


static void test_u32_ops(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t c_max = ccvm_build_const_i32(b, (int32_t)0xFFFFFFFFu);
    ccvm_ref_t c_two = ccvm_build_const_i32(b, 2);
    ccvm_ref_t c_ten = ccvm_build_const_i32(b, 10);
    ccvm_ref_t c_zero = ccvm_build_const_i32(b, 0);
    ccvm_ref_t c_100 = ccvm_build_const_i32(b, 100);
    ccvm_ref_t c_hi = ccvm_build_const_i32(b, (int32_t)0x80000000u);
    ccvm_ref_t c_one = ccvm_build_const_i32(b, 1);
    ccvm_ref_t c_fxmax = ccvm_build_const_fx(b, CCVM_FX_MAX);
    ccvm_ref_t c_negf = ccvm_build_const_fx(b, FXF(-1.0f));

    ccvm_ref_t div_u = ccvm_build_op2(b, CCVM_OP_DIV_U32, c_max, c_two);
    ccvm_ref_t mod_u = ccvm_build_op2(b, CCVM_OP_MOD_U32, c_max, c_ten);
    ccvm_ref_t shr_u = ccvm_build_op2(b, CCVM_OP_SHR_U32, c_hi, c_one);
    ccvm_ref_t clt_u = ccvm_build_op2(b, CCVM_OP_CMP_LT_U32, c_one, c_max);
    ccvm_ref_t clamp_u = ccvm_build_op3(b, CCVM_OP_CLAMP_U32, c_max, c_zero, c_100);
    ccvm_ref_t u2fx = ccvm_build_op1(b, CCVM_OP_U32_TO_FX, c_max);
    ccvm_ref_t fx2u = ccvm_build_op1(b, CCVM_OP_FX_TO_U32, c_fxmax);
    ccvm_ref_t fx2u_neg = ccvm_build_op1(b, CCVM_OP_FX_TO_U32, c_negf);

    ccvm_build_output(b, 1, CCVM_TYPE_U32, div_u);
    ccvm_build_output(b, 2, CCVM_TYPE_U32, mod_u);
    ccvm_build_output(b, 3, CCVM_TYPE_U32, shr_u);
    ccvm_build_output(b, 4, CCVM_TYPE_BOOL, clt_u);
    ccvm_build_output(b, 5, CCVM_TYPE_U32, clamp_u);
    ccvm_build_output(b, 6, CCVM_TYPE_FX, u2fx);
    ccvm_build_output(b, 7, CCVM_TYPE_U32, fx2u);
    ccvm_build_output(b, 8, CCVM_TYPE_U32, fx2u_neg);

    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[32]; uint32_t state[4]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm, 10000);

    TEST_ASSERT_EQUAL_UINT32(0x7FFFFFFFu, ccvm_get_output(&vm,0).u);
    TEST_ASSERT_EQUAL_UINT32(5u, ccvm_get_output(&vm,1).u);
    TEST_ASSERT_EQUAL_UINT32(0x40000000u, ccvm_get_output(&vm,2).u);
    TEST_ASSERT_EQUAL_INT32(CCVM_FX_ONE, ccvm_get_output(&vm,3).i);
    TEST_ASSERT_EQUAL_UINT32(100u, ccvm_get_output(&vm,4).u);
    TEST_ASSERT_EQUAL_INT32(CCVM_FX_MAX, ccvm_get_output(&vm,5).i);
    TEST_ASSERT_EQUAL_UINT32(32767u, ccvm_get_output(&vm,6).u);
    TEST_ASSERT_EQUAL_UINT32(0u, ccvm_get_output(&vm,7).u);

    free(blob); ccvm_build_free(b);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_build_add_and_eval);
    RUN_TEST(test_build_const_mul);
    RUN_TEST(test_slot_reuse);
    RUN_TEST(test_const_fold_and_dce);
    RUN_TEST(test_determinism_same_bytes);
    RUN_TEST(test_o0_o2_equivalence);
    RUN_TEST(test_malformed_blob_rejected);
    RUN_TEST(test_algebraic_identities);
    RUN_TEST(test_cse_reuses_node);
    RUN_TEST(test_o0_keeps_dead_code);
    RUN_TEST(test_const_fold_unary_binary);
    RUN_TEST(test_golden_blob_size_stable);
    RUN_TEST(test_commutative_cse_and_peephole);
    RUN_TEST(test_mux_const_fold);
    RUN_TEST(test_typed_i32_ops);
    RUN_TEST(test_typed_i32_const);
    RUN_TEST(test_typed_auto_cast);
    RUN_TEST(test_typed_builder);
    RUN_TEST(test_builder_table1d);
    RUN_TEST(test_builder_timer_and_counter);
    RUN_TEST(test_builder_stateful);
    RUN_TEST(test_random_differential_o0_o2);
    RUN_TEST(test_const_i32_cse_distinct);
    RUN_TEST(test_table1d_with_state_init);
    RUN_TEST(test_builder_debug_info);
    RUN_TEST(test_lpf_dt_invariant);
    RUN_TEST(test_init_state_from_slot);
    RUN_TEST(test_init_state_min_hold);
    RUN_TEST(test_u32_ops);
    return UNITY_END();
}
