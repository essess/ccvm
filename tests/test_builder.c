#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "unity.h"
#include "ccvm.h"
#include "ccvm_build.h"
#include "ccvm_typed.h"

void setUp(void) {}
void tearDown(void) {}

/* Build a graph at one opt level, set input 0, eval once and return one output. */
typedef void (*graph_fn)(ccvm_builder_t *b);
static ccvm_value_t build_eval(graph_fn mk, int opt, ccvm_value_t in, uint32_t out_index) {
    ccvm_value_t r; r.u = 0xDEADBEEFu;
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, opt);
    mk(b);
    uint8_t *blob=NULL; size_t sz=0;
    TEST_ASSERT_TRUE_MESSAGE(ccvm_build_emit(b,&blob,&sz), ccvm_build_error(b));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[64]; uint32_t state[16]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_set_input(&vm,0,in);
    ccvm_eval(&vm,1.0f);
    r = ccvm_get_output(&vm,out_index);
    free(blob); ccvm_build_free(b);
    return r;
}
static ccvm_value_t val_f(float f) { ccvm_value_t v; v.f = f; return v; }

static void test_build_add_and_eval(void) {
    ccvm_builder_t *b = ccvm_build_new();
    TEST_ASSERT_NOT_NULL(b);

    ccvm_ref_t in_a = ccvm_build_input(b, 10, CCVM_TYPE_F32);
    ccvm_ref_t in_b = ccvm_build_input(b, 11, CCVM_TYPE_F32);
    ccvm_ref_t sum = ccvm_build_op2(b, CCVM_OP_ADD, in_a, in_b);
    ccvm_build_output(b, 20, CCVM_TYPE_F32, sum);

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

    ccvm_value_t v; v.f = 3.5f; ccvm_set_input(&vm, (uint32_t)ia, v);
    v.f = 2.25f; ccvm_set_input(&vm, (uint32_t)ib, v);
    ccvm_eval(&vm, 16.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 5.75f, ccvm_get_output(&vm, (uint32_t)out).f);

    free(blob);
    ccvm_build_free(b);
}

static void test_build_const_mul(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in_a = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t two = ccvm_build_const_f32(b, 2.0f);
    ccvm_ref_t prod = ccvm_build_op2(b, CCVM_OP_MUL, in_a, two);
    ccvm_build_output(b, 100, CCVM_TYPE_F32, prod);

    uint8_t *blob = NULL; size_t size = 0;
    TEST_ASSERT_TRUE(ccvm_build_emit(b, &blob, &size));

    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(blob, (uint32_t)size, &prog));
    ccvm_value_t slots[16]; uint32_t state[1]={0};
    ccvm_t vm; ccvm_init(&vm, &prog, slots, state);
    ccvm_value_t v; v.f = 7.0f; ccvm_set_input(&vm, 0, v);
    ccvm_eval(&vm, 0);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 14.0f, ccvm_get_output(&vm, 0).f);

    free(blob);
    ccvm_build_free(b);
}

static void test_slot_reuse(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0); /* no DCE/fold, but slot reuse still happens */
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t c1 = ccvm_build_const_f32(b, 1.0f);
    ccvm_ref_t r = ccvm_build_op2(b, CCVM_OP_ADD, in, c1);
    for (int i=0;i<20;i++) {
        ccvm_ref_t c = ccvm_build_const_f32(b, 1.0f);
        r = ccvm_build_op2(b, CCVM_OP_ADD, r, c);
    }
    ccvm_build_output(b, 2, CCVM_TYPE_F32, r);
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
    ccvm_ref_t c2 = ccvm_build_const_f32(b, 2.0f);
    ccvm_ref_t c3 = ccvm_build_const_f32(b, 3.0f);
    ccvm_ref_t sum = ccvm_build_op2(b, CCVM_OP_ADD, c2, c3); /* folds to 5 */
    ccvm_ref_t dead = ccvm_build_const_f32(b, 99.0f); /* dead */
    (void)dead;
    ccvm_build_output(b, 1, CCVM_TYPE_F32, sum);
    uint8_t *blob=NULL; size_t size=0;
    TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&size));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)size,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0};
    ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, ccvm_get_output(&vm,0).f);
    /* dead const should be gone, folded const should remain small */
    TEST_ASSERT_TRUE(prog.header->instr_count <= 3); /* CONST 5 + END (or similar) */
    free(blob); ccvm_build_free(b);
}

static void test_determinism_same_bytes(void) {
    uint8_t *b1=NULL,*b2=NULL; size_t s1=0,s2=0;
    for (int pass=0; pass<2; pass++) {
        ccvm_builder_t *b = ccvm_build_new();
        ccvm_build_set_opt(b, CCVM_OPT_O2);
        ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_F32);
        ccvm_ref_t c = ccvm_build_const_f32(b, 3.0f);
        ccvm_ref_t m = ccvm_build_op2(b, CCVM_OP_MUL, in, c);
        ccvm_build_output(b, 2, CCVM_TYPE_F32, m);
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
        ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
        ccvm_ref_t y = ccvm_build_input(b, 2, CCVM_TYPE_F32);
        ccvm_ref_t c2 = ccvm_build_const_f32(b, 2.0f);
        ccvm_ref_t c3 = ccvm_build_const_f32(b, 3.0f);
        ccvm_ref_t sumc = ccvm_build_op2(b, CCVM_OP_ADD, c2, c3); /* foldable */
        ccvm_ref_t t1 = ccvm_build_op2(b, CCVM_OP_MUL, x, sumc);
        ccvm_ref_t t2 = ccvm_build_op2(b, CCVM_OP_ADD, x, y);
        ccvm_ref_t t3 = ccvm_build_op2(b, CCVM_OP_ADD, x, y); /* CSE */
        ccvm_ref_t t4 = ccvm_build_op2(b, CCVM_OP_MUL, t2, t3);
        ccvm_ref_t out = ccvm_build_op2(b, CCVM_OP_ADD, t1, t4);
        ccvm_ref_t dead = ccvm_build_op2(b, CCVM_OP_SUB, out, out); (void)dead;
        ccvm_build_output(b, 10, CCVM_TYPE_F32, out);
        uint8_t **bp = (level==0)?&blob0:&blob2; size_t *sp = (level==0)?&sz0:&sz2;
        TEST_ASSERT_TRUE(ccvm_build_emit(b,bp,sp));
        ccvm_build_free(b);
    }
    ccvm_program_t p0,p2;
    TEST_ASSERT_TRUE(ccvm_program_load(blob0,(uint32_t)sz0,&p0));
    TEST_ASSERT_TRUE(ccvm_program_load(blob2,(uint32_t)sz2,&p2));
    ccvm_value_t s0[32], s2v[32]; uint32_t st0[8]={0}, st2[8]={0};
    ccvm_t v0,v2; ccvm_init(&v0,&p0,s0,st0); ccvm_init(&v2,&p2,s2v,st2);
    float xs[] = {0.0f, 1.0f, -2.5f, 100.0f};
    float ys[] = {0.0f, 3.0f, 4.5f, -10.0f};
    for (int i=0;i<4;i++) {
        ccvm_value_t vx; vx.f=xs[i]; ccvm_set_input(&v0,0,vx); ccvm_set_input(&v2,0,vx);
        ccvm_value_t vy; vy.f=ys[i]; ccvm_set_input(&v0,1,vy); ccvm_set_input(&v2,1,vy);
        ccvm_eval(&v0, 1.0f); ccvm_eval(&v2, 1.0f);
        TEST_ASSERT_FLOAT_WITHIN(0.001f, ccvm_get_output(&v0,0).f, ccvm_get_output(&v2,0).f);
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
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t c0 = ccvm_build_const_f32(b, 0.0f);
    ccvm_ref_t c1 = ccvm_build_const_f32(b, 1.0f);
    ccvm_ref_t r = ccvm_build_op2(b, CCVM_OP_ADD, x, c0); /* x+0 */
    r = ccvm_build_op2(b, CCVM_OP_MUL, r, c1); /* *1 */
    r = ccvm_build_op2(b, CCVM_OP_SUB, r, c0); /* -0 */
    ccvm_build_output(b, 2, CCVM_TYPE_F32, r);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=42.5f; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 42.5f, ccvm_get_output(&vm,0).f);
    /* should collapse to END only (pass-through) */
    TEST_ASSERT_EQUAL_UINT16(1, prog.header->instr_count);
    free(blob); ccvm_build_free(b);
}

static void test_cse_reuses_node(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t y = ccvm_build_input(b, 2, CCVM_TYPE_F32);
    ccvm_ref_t s1 = ccvm_build_op2(b, CCVM_OP_ADD, x, y);
    ccvm_ref_t s2 = ccvm_build_op2(b, CCVM_OP_ADD, x, y); /* same */
    ccvm_ref_t p = ccvm_build_op2(b, CCVM_OP_MUL, s1, s2);
    ccvm_build_output(b, 10, CCVM_TYPE_F32, p);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    /* ADD once + MUL + END = 3 instrs */
    TEST_ASSERT_EQUAL_UINT16(3, prog.header->instr_count);
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.f=2; ccvm_set_input(&vm,0,vx);
    ccvm_value_t vy; vy.f=3; ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 25.0f, ccvm_get_output(&vm,0).f);
    free(blob); ccvm_build_free(b);
}

static void graph_distinct_consts(ccvm_builder_t *b) {
    ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t f0 = ccvm_build_const_f32(b, 0.0f);
    ccvm_ref_t c5 = ccvm_build_const_i32(b, 5);
    ccvm_ref_t c7 = ccvm_build_const_i32(b, 7);
    ccvm_build_output(b, 10, CCVM_TYPE_I32, c5);
    ccvm_build_output(b, 11, CCVM_TYPE_I32, c7);
    ccvm_build_output(b, 12, CCVM_TYPE_I32, ccvm_build_op2(b, CCVM_OP_ADD, c5, c7));
    ccvm_build_output(b, 13, CCVM_TYPE_F32, f0);
}
static void test_cse_keeps_distinct_i32_consts(void) {
    /* i32 consts leave const_value at 0, so comparing that field merged them all */
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        TEST_ASSERT_EQUAL_INT32(5,  build_eval(graph_distinct_consts, opt, val_f(0), 0).i);
        TEST_ASSERT_EQUAL_INT32(7,  build_eval(graph_distinct_consts, opt, val_f(0), 1).i);
        TEST_ASSERT_EQUAL_INT32(12, build_eval(graph_distinct_consts, opt, val_f(0), 2).i);
        TEST_ASSERT_EQUAL_HEX32(0,  build_eval(graph_distinct_consts, opt, val_f(0), 3).u);
    }
}

static void graph_trunc(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t i = ccvm_build_op1(b, CCVM_OP_F32_TO_I32, x);
    ccvm_build_output(b, 10, CCVM_TYPE_F32, ccvm_build_op1(b, CCVM_OP_I32_TO_F32, i));
}
static void graph_int_via_float(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_I32);
    ccvm_ref_t f = ccvm_build_op1(b, CCVM_OP_I32_TO_F32, x);
    ccvm_build_output(b, 10, CCVM_TYPE_I32, ccvm_build_op1(b, CCVM_OP_F32_TO_I32, f));
}
static void test_cast_round_trip_is_kept(void) {
    ccvm_value_t big; big.i = 16777217; /* 2^24 + 1 has no float */
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        TEST_ASSERT_EQUAL_FLOAT(3.0f,  build_eval(graph_trunc, opt, val_f(3.7f), 0).f);
        TEST_ASSERT_EQUAL_FLOAT(-3.0f, build_eval(graph_trunc, opt, val_f(-3.7f), 0).f);
        TEST_ASSERT_EQUAL_INT32(16777216, build_eval(graph_int_via_float, opt, big, 0).i);
    }
}

static void graph_not_not_value(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_build_output(b, 10, CCVM_TYPE_F32, ccvm_build_op1(b, CCVM_OP_NOT, ccvm_build_op1(b, CCVM_OP_NOT, x)));
    /* NEG(bool) inherits the bool type but is -1 or -0 */
    ccvm_ref_t neg = ccvm_build_op1(b, CCVM_OP_NEG, ccvm_build_op2(b, CCVM_OP_CMP_GT, x, ccvm_build_const_f32(b, 1.0f)));
    ccvm_build_output(b, 11, CCVM_TYPE_F32, ccvm_build_op1(b, CCVM_OP_NOT, ccvm_build_op1(b, CCVM_OP_NOT, neg)));
}
static void graph_not_not_bool(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t gt = ccvm_build_op2(b, CCVM_OP_CMP_GT, x, ccvm_build_const_f32(b, 1.0f));
    ccvm_build_output(b, 10, CCVM_TYPE_F32, ccvm_build_op1(b, CCVM_OP_NOT, ccvm_build_op1(b, CCVM_OP_NOT, gt)));
}
static void test_double_not_only_folds_for_bools(void) {
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        TEST_ASSERT_EQUAL_FLOAT(1.0f, build_eval(graph_not_not_value, opt, val_f(5.0f), 0).f);
        TEST_ASSERT_EQUAL_FLOAT(0.0f, build_eval(graph_not_not_value, opt, val_f(0.0f), 0).f);
        TEST_ASSERT_EQUAL_FLOAT(1.0f, build_eval(graph_not_not_value, opt, val_f(5.0f), 1).f);
        TEST_ASSERT_EQUAL_FLOAT(1.0f, build_eval(graph_not_not_bool, opt, val_f(5.0f), 0).f);
        TEST_ASSERT_EQUAL_FLOAT(0.0f, build_eval(graph_not_not_bool, opt, val_f(0.5f), 0).f);
    }
    /* the fold still happens where it is exact: CONST, CMP_GT, END */
    ccvm_builder_t *b = ccvm_build_new(); ccvm_build_set_opt(b, CCVM_OPT_O1); graph_not_not_bool(b);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    TEST_ASSERT_EQUAL_UINT16(3, prog.header->instr_count);
    free(blob); ccvm_build_free(b);
}

static void graph_nonfinite(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t c0 = ccvm_build_const_f32(b, 0.0f);
    ccvm_build_output(b, 10, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_MUL, x, c0));
    ccvm_build_output(b, 11, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_DIV, c0, x));
    ccvm_build_output(b, 12, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_SUB, x, x));
    ccvm_build_output(b, 13, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_CMP_EQ, x, x));
    ccvm_build_output(b, 14, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_CMP_NE, x, x));
    ccvm_build_output(b, 15, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_CMP_LE, x, x));
    ccvm_build_output(b, 16, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_CMP_GE, x, x));
    ccvm_build_output(b, 17, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_CMP_LT, x, x));
    ccvm_build_output(b, 18, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_CMP_GT, x, x));
    ccvm_build_output(b, 19, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_XOR, x, x));
}
static void test_identities_match_o0_for_nan_and_inf(void) {
    const float in[] = { NAN, INFINITY, -INFINITY, 2.5f, 0.0f };
    for (size_t k = 0; k < sizeof(in)/sizeof(in[0]); k++) {
        for (uint32_t out = 0; out < 10; out++) {
            float want = build_eval(graph_nonfinite, CCVM_OPT_O0, val_f(in[k]), out).f;
            for (int opt = CCVM_OPT_O1; opt <= CCVM_OPT_O2; opt++) {
                float got = build_eval(graph_nonfinite, opt, val_f(in[k]), out).f;
                if (isnan(want)) TEST_ASSERT_TRUE(isnan(got));
                else TEST_ASSERT_EQUAL_FLOAT(want, got);
            }
        }
    }
}

static void graph_scale(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    /* consts and a spare node first, so slot numbers and const indices differ */
    ccvm_ref_t pad = ccvm_build_op2(b, CCVM_OP_ADD, x, ccvm_build_const_f32(b, 100.0f));
    ccvm_build_output(b, 10, CCVM_TYPE_F32, ccvm_build_scale(b, x, 2.0f, 10.0f));
    ccvm_build_output(b, 11, CCVM_TYPE_F32, ccvm_build_scale(b, x, 3.0f, 10.0f)); /* must not CSE with the first */
    ccvm_build_output(b, 12, CCVM_TYPE_F32, ccvm_build_scale(b, x, 2.0f, -1.0f));
    ccvm_build_output(b, 13, CCVM_TYPE_F32, pad);
}
static void test_builder_scale(void) {
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        TEST_ASSERT_EQUAL_FLOAT(18.0f,  build_eval(graph_scale, opt, val_f(4.0f), 0).f);
        TEST_ASSERT_EQUAL_FLOAT(22.0f,  build_eval(graph_scale, opt, val_f(4.0f), 1).f);
        TEST_ASSERT_EQUAL_FLOAT(7.0f,   build_eval(graph_scale, opt, val_f(4.0f), 2).f);
        TEST_ASSERT_EQUAL_FLOAT(104.0f, build_eval(graph_scale, opt, val_f(4.0f), 3).f);
    }
    /* the generic constructors pass node refs where SCALE reads constant indices */
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t r = ccvm_build_op3(b, CCVM_OP_SCALE, x, ccvm_build_const_f32(b, 2.0f), ccvm_build_const_f32(b, 10.0f));
    ccvm_build_output(b, 10, CCVM_TYPE_F32, r);
    uint8_t *blob=NULL; size_t sz=0;
    TEST_ASSERT_FALSE(ccvm_build_emit(b,&blob,&sz));
    TEST_ASSERT_NOT_NULL(strstr(ccvm_build_error(b), "ccvm_build_scale"));
    ccvm_build_free(b);
}

static void graph_i32_compares(ccvm_builder_t *b) {
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_I32);
    ccvm_ref_t m1 = ccvm_build_const_i32(b, -1);
    static const uint16_t ops[6] = { CCVM_OP_CMP_GT, CCVM_OP_CMP_GE, CCVM_OP_CMP_LT, CCVM_OP_CMP_LE, CCVM_OP_CMP_EQ, CCVM_OP_CMP_NE };
    for (uint32_t i = 0; i < 6; i++) ccvm_build_output(b, 10 + i, CCVM_TYPE_BOOL, ccvm_build_op2(b, ops[i], x, m1));
    /* the typed layer goes through the same constructor */
    ccvm_typed_ref_t tx = ccvm_typed(x, CCVM_TY_I32), tm1 = ccvm_typed(m1, CCVM_TY_I32);
    ccvm_typed_output(b, 20, ccvm_typed_gt(b, tx, tm1));
}
static void test_i32_compares(void) {
    /* against -1: as float bits -1 is a NaN and every float compare with it is false */
    static const int32_t xs[4] = { 3, -1, -7, 0 };
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        for (int k = 0; k < 4; k++) {
            ccvm_value_t in; in.i = xs[k];
            int32_t x = xs[k];
            float want[7] = { x > -1, x >= -1, x < -1, x <= -1, x == -1, x != -1, x > -1 };
            for (uint32_t out = 0; out < 7; out++)
                TEST_ASSERT_EQUAL_FLOAT(want[out], build_eval(graph_i32_compares, opt, in, out).f);
        }
    }
}

static void test_bad_refs_are_an_error(void) {
    uint8_t *blob=NULL; size_t sz=0;
    /* operand that does not exist */
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_build_output(b, 10, CCVM_TYPE_F32, ccvm_build_op2(b, CCVM_OP_ADD, x, CCVM_REF_NONE));
    TEST_ASSERT_FALSE(ccvm_build_emit(b,&blob,&sz));
    TEST_ASSERT_NULL(blob);
    TEST_ASSERT_NOT_NULL(strstr(ccvm_build_error(b), "operand"));
    ccvm_build_free(b);
    /* output with no source */
    b = ccvm_build_new();
    ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_build_output(b, 10, CCVM_TYPE_F32, CCVM_REF_NONE);
    TEST_ASSERT_FALSE(ccvm_build_emit(b,&blob,&sz));
    TEST_ASSERT_NOT_NULL(strstr(ccvm_build_error(b), "output id 10"));
    ccvm_build_free(b);
    /* a type error in the typed layer surfaces the same way */
    b = ccvm_build_new();
    ccvm_typed_ref_t f = ccvm_typed_input(b, 1, CCVM_TY_F32);
    ccvm_typed_ref_t i = ccvm_typed_input(b, 2, CCVM_TY_I32);
    ccvm_typed_output(b, 10, ccvm_typed_sub(b, f, i));
    TEST_ASSERT_FALSE(ccvm_build_emit(b,&blob,&sz));
    ccvm_build_free(b);
}

static void graph_i32_fold(ccvm_builder_t *b) {
    /* same shape as doc/src/typed_lowering.c: (x + y) * (2 + 3), through float and back */
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_I32);
    ccvm_ref_t y = ccvm_build_input(b, 2, CCVM_TYPE_I32);
    ccvm_ref_t sumc = ccvm_build_op2(b, CCVM_OP_ADD, ccvm_build_const_i32(b, 2), ccvm_build_const_i32(b, 3));
    ccvm_ref_t prod = ccvm_build_op2(b, CCVM_OP_MUL, ccvm_build_op2(b, CCVM_OP_ADD, x, y), sumc);
    ccvm_ref_t back = ccvm_build_op1(b, CCVM_OP_F32_TO_I32, ccvm_build_op1(b, CCVM_OP_I32_TO_F32, prod));
    ccvm_build_output(b, 10, CCVM_TYPE_I32, back);
    /* folds have to wrap and saturate the way the VM does */
    ccvm_ref_t max = ccvm_build_const_i32(b, INT32_MAX);
    ccvm_build_output(b, 11, CCVM_TYPE_I32, ccvm_build_op2(b, CCVM_OP_ADD, max, ccvm_build_const_i32(b, 1)));
    ccvm_build_output(b, 12, CCVM_TYPE_I32, ccvm_build_op2(b, CCVM_OP_MUL, max, ccvm_build_const_i32(b, 4)));
    ccvm_build_output(b, 13, CCVM_TYPE_I32, ccvm_build_op1(b, CCVM_OP_F32_TO_I32, ccvm_build_const_f32(b, 3e9f)));
    ccvm_build_output(b, 14, CCVM_TYPE_I32, ccvm_build_op1(b, CCVM_OP_F32_TO_I32, ccvm_build_const_f32(b, -3e9f)));
    ccvm_build_output(b, 15, CCVM_TYPE_I32, ccvm_build_op1(b, CCVM_OP_F32_TO_I32, ccvm_build_const_f32(b, NAN)));
    ccvm_build_output(b, 16, CCVM_TYPE_I32, ccvm_build_op1(b, CCVM_OP_F32_TO_I32, ccvm_build_const_f32(b, -2.9f)));
    ccvm_build_output(b, 17, CCVM_TYPE_F32, ccvm_build_op1(b, CCVM_OP_I32_TO_F32, ccvm_build_const_i32(b, -6)));
    ccvm_build_output(b, 18, CCVM_TYPE_BOOL, ccvm_build_op2(b, CCVM_OP_CMP_LT, ccvm_build_const_i32(b, -6), ccvm_build_const_i32(b, 2)));
}
static void test_i32_const_fold(void) {
    ccvm_value_t in; in.i = 4;
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        TEST_ASSERT_EQUAL_INT32(20, build_eval(graph_i32_fold, opt, in, 0).i);
        TEST_ASSERT_EQUAL_INT32(INT32_MIN, build_eval(graph_i32_fold, opt, in, 1).i);
        TEST_ASSERT_EQUAL_INT32(-4, build_eval(graph_i32_fold, opt, in, 2).i);
        TEST_ASSERT_EQUAL_INT32(INT32_MAX, build_eval(graph_i32_fold, opt, in, 3).i);
        TEST_ASSERT_EQUAL_INT32(INT32_MIN, build_eval(graph_i32_fold, opt, in, 4).i);
        TEST_ASSERT_EQUAL_INT32(0, build_eval(graph_i32_fold, opt, in, 5).i);
        TEST_ASSERT_EQUAL_INT32(-2, build_eval(graph_i32_fold, opt, in, 6).i);
        TEST_ASSERT_EQUAL_FLOAT(-6.0f, build_eval(graph_i32_fold, opt, in, 7).f);
        TEST_ASSERT_EQUAL_FLOAT(1.0f, build_eval(graph_i32_fold, opt, in, 8).f);
    }
    /* at O2 only the input-dependent chain is left besides the folded constants */
    int counts[3];
    for (int opt = CCVM_OPT_O0; opt <= CCVM_OPT_O2; opt++) {
        ccvm_builder_t *b = ccvm_build_new(); ccvm_build_set_opt(b, opt); graph_i32_fold(b);
        uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
        ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
        counts[opt] = prog.header->instr_count;
        int arith = 0;
        for (uint16_t i = 0; i < prog.header->instr_count; i++) {
            uint16_t op = prog.instrs[i].op;
            if (op != CCVM_OP_CONST && op != CCVM_OP_END) arith++;
        }
        if (opt == CCVM_OPT_O2) TEST_ASSERT_EQUAL_INT(4, arith); /* ADD_I32, MUL_I32, I32_TO_F32, F32_TO_I32 */
        free(blob); ccvm_build_free(b);
    }
    TEST_ASSERT_TRUE(counts[2] < counts[0]);
}

static void test_o0_keeps_dead_code(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O0);
    ccvm_ref_t c2 = ccvm_build_const_f32(b, 2.0f);
    ccvm_ref_t c3 = ccvm_build_const_f32(b, 3.0f);
    ccvm_ref_t sum = ccvm_build_op2(b, CCVM_OP_ADD, c2, c3);
    ccvm_ref_t dead = ccvm_build_const_f32(b, 99.0f); (void)dead;
    ccvm_build_output(b, 1, CCVM_TYPE_F32, sum);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    /* O0 should not DCE/fold: CONST 2, CONST 3, ADD, CONST 99, END = 5 */
    TEST_ASSERT_EQUAL_UINT16(5, prog.header->instr_count);
    ccvm_value_t slots[16]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.0f, ccvm_get_output(&vm,0).f);
    free(blob); ccvm_build_free(b);
}

static void test_const_fold_unary_binary(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t c4 = ccvm_build_const_f32(b, 4.0f);
    ccvm_ref_t c2 = ccvm_build_const_f32(b, 2.0f);
    ccvm_ref_t div = ccvm_build_op2(b, CCVM_OP_DIV, c4, c2);
    ccvm_ref_t neg = ccvm_build_op1(b, CCVM_OP_NEG, div);
    ccvm_ref_t abs = ccvm_build_op1(b, CCVM_OP_ABS, neg);
    ccvm_build_output(b, 1, CCVM_TYPE_F32, abs);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 2.0f, ccvm_get_output(&vm,0).f);
    TEST_ASSERT_TRUE(prog.header->instr_count <= 3);
    free(blob); ccvm_build_free(b);
}

static void test_golden_blob_size_stable(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t c = ccvm_build_const_f32(b, 2.0f);
    ccvm_ref_t m = ccvm_build_op2(b, CCVM_OP_MUL, x, c);
    ccvm_build_output(b, 2, CCVM_TYPE_F32, m);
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
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    float xs[] = {0,5,10}; float ys[] = {0,50,100};
    ccvm_ref_t t = ccvm_build_table1d(b, in, xs, ys, 3);
    ccvm_build_output(b, 2, CCVM_TYPE_F32, t);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=2.5f; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, ccvm_get_output(&vm,0).f);
    free(blob); ccvm_build_free(b);
}

static void test_commutative_cse_and_peephole(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t x = ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t y = ccvm_build_input(b,2,CCVM_TYPE_F32);
    ccvm_ref_t a1 = ccvm_build_op2(b,CCVM_OP_ADD,x,y);
    ccvm_ref_t a2 = ccvm_build_op2(b,CCVM_OP_ADD,y,x); /* commutative */
    ccvm_ref_t sum = ccvm_build_op2(b,CCVM_OP_MUL,a1,a2);
    /* double neg */
    ccvm_ref_t n1 = ccvm_build_op1(b,CCVM_OP_NEG,x);
    ccvm_ref_t n2 = ccvm_build_op1(b,CCVM_OP_NEG,n1);
    ccvm_ref_t out = ccvm_build_op2(b,CCVM_OP_ADD,sum,n2);
    ccvm_build_output(b,10,CCVM_TYPE_F32,out);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[32]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.f=2; ccvm_value_t vy; vy.f=3; ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    /* (2+3)*(3+2) + x = 25+2 = 27 */
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 27.0f, ccvm_get_output(&vm,0).f);
    /* should be small: add, mul, add, end */
    TEST_ASSERT_TRUE(prog.header->instr_count <= 5);
    free(blob); ccvm_build_free(b);
}

static void test_mux_const_fold(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_build_set_opt(b, CCVM_OPT_O2);
    ccvm_ref_t cond = ccvm_build_const_f32(b, 0.0f);
    ccvm_ref_t a = ccvm_build_const_f32(b, 11.0f);
    ccvm_ref_t c = ccvm_build_const_f32(b, 22.0f);
    ccvm_ref_t r = ccvm_build_op3(b,CCVM_OP_MUX,cond,a,c);
    ccvm_build_output(b,1,CCVM_TYPE_F32,r);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 11.0f, ccvm_get_output(&vm,0).f);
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
    ccvm_typed_ref_t y = ccvm_typed_input(b, 2, CCVM_TY_F32);
    ccvm_typed_ref_t sum = ccvm_typed_add(b, x, y); /* should auto-cast i32->f32 */
    TEST_ASSERT_EQUAL((int)CCVM_TY_F32, (int)sum.type);
    ccvm_typed_output(b, 10, sum);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[16]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.i=2; ccvm_value_t vy; vy.f=3.5f; ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 5.5f, ccvm_get_output(&vm,0).f);
    free(blob); ccvm_build_free(b);
}

static void test_typed_builder(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_typed_ref_t x = ccvm_typed_input(b, 1, CCVM_TY_F32);
    ccvm_typed_ref_t y = ccvm_typed_input(b, 2, CCVM_TY_F32);
    ccvm_typed_ref_t sum = ccvm_typed_add(b, x, y);
    ccvm_typed_ref_t cond = ccvm_typed_gt(b, sum, ccvm_typed_const_f32(b, 10.0f));
    ccvm_typed_ref_t out = ccvm_typed_select(b, cond, x, y);
    ccvm_typed_output(b, 10, out);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[32]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.f=20; ccvm_value_t vy; vy.f=1; ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy);
    ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, ccvm_get_output(&vm,0).f);
    free(blob); ccvm_build_free(b);
}

static void test_builder_timer_and_counter(void) {
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t run = ccvm_build_input(b,1,CCVM_TYPE_F32);
    ccvm_ref_t rst = ccvm_build_input(b,2,CCVM_TYPE_F32);
    ccvm_ref_t t = ccvm_build_timer_ms(b, run, rst);
    ccvm_build_output(b,10,CCVM_TYPE_F32,t);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t one; one.f=1; ccvm_value_t zero; zero.f=0;
    ccvm_set_input(&vm,0,one); ccvm_set_input(&vm,1,zero);
    ccvm_eval(&vm,10); ccvm_eval(&vm,5);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 15.0f, ccvm_get_output(&vm,0).f);
    ccvm_set_input(&vm,1,one); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, ccvm_get_output(&vm,0).f);
    free(blob); ccvm_build_free(b);
}

static void test_builder_stateful(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in = ccvm_build_input(b, 1, CCVM_TYPE_F32);
    ccvm_ref_t d = ccvm_build_delay_on(b, in, 10.0f);
    ccvm_build_output(b, 2, CCVM_TYPE_F32, d);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[8]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=1; ccvm_set_input(&vm,0,v);
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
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
            for (uint32_t i=0;i<ninputs && nrefs<64;i++) refs[nrefs++]=ccvm_build_input(b,i+1,CCVM_TYPE_F32);
            for (uint32_t i=0;i<nconsts && nrefs<64;i++) refs[nrefs++]=ccvm_build_const_f32(b,(float)((int)(rng_next(st)%9)-4));
            for (uint32_t i=0;i<nnodes && nrefs<64;i++) {
                uint16_t ops[] = {CCVM_OP_ADD,CCVM_OP_SUB,CCVM_OP_MUL,CCVM_OP_MIN,CCVM_OP_MAX,CCVM_OP_NEG,CCVM_OP_ABS};
                uint16_t op = ops[rng_next(st)%7];
                ccvm_ref_t a = refs[rng_next(st)%nrefs];
                ccvm_ref_t r;
                if (op==CCVM_OP_NEG || op==CCVM_OP_ABS) r = ccvm_build_op1(b,op,a);
                else { ccvm_ref_t bb = refs[rng_next(st)%nrefs]; r = ccvm_build_op2(b,op,a,bb); }
                refs[nrefs++]=r;
            }
            for (uint32_t i=0;i<nouts && nrefs>0;i++) ccvm_build_output(b,100+i,CCVM_TYPE_F32,refs[rng_next(st)%nrefs]);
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
        for (uint32_t i=0;i<ic;i++){ ccvm_value_t v; v.f=(float)i*1.25f-0.5f; ccvm_set_input(&v0,i,v); ccvm_set_input(&v2,i,v); }
        ccvm_eval(&v0,1.0f); ccvm_eval(&v2,1.0f);
        uint32_t oc = ccvm_program_output_count(&p0);
        TEST_ASSERT_EQUAL_UINT32(oc, ccvm_program_output_count(&p2));
        for (uint32_t i=0;i<oc;i++) {
            float a=ccvm_get_output(&v0,i).f, c=ccvm_get_output(&v2,i).f;
            if (a!=a && c!=c) continue;
            TEST_ASSERT_FLOAT_WITHIN(0.01f, a, c);
        }
        free(blob0); free(blob2);
    }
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
    RUN_TEST(test_bad_refs_are_an_error);
    RUN_TEST(test_algebraic_identities);
    RUN_TEST(test_cse_reuses_node);
    RUN_TEST(test_cse_keeps_distinct_i32_consts);
    RUN_TEST(test_cast_round_trip_is_kept);
    RUN_TEST(test_double_not_only_folds_for_bools);
    RUN_TEST(test_identities_match_o0_for_nan_and_inf);
    RUN_TEST(test_o0_keeps_dead_code);
    RUN_TEST(test_const_fold_unary_binary);
    RUN_TEST(test_golden_blob_size_stable);
    RUN_TEST(test_commutative_cse_and_peephole);
    RUN_TEST(test_mux_const_fold);
    RUN_TEST(test_typed_i32_ops);
    RUN_TEST(test_typed_i32_const);
    RUN_TEST(test_i32_compares);
    RUN_TEST(test_i32_const_fold);
    RUN_TEST(test_typed_auto_cast);
    RUN_TEST(test_typed_builder);
    RUN_TEST(test_builder_table1d);
    RUN_TEST(test_builder_scale);
    RUN_TEST(test_builder_timer_and_counter);
    RUN_TEST(test_builder_stateful);
    RUN_TEST(test_random_differential_o0_o2);
    return UNITY_END();
}
