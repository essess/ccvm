#include <string.h>
#include <stdint.h>
#include <stdlib.h>
#include "unity.h"
#include "ccvm.h"
#include "ccvm_build.h"
#include "ccvm_profile.h"
#include "test_fx.h"

void setUp(void) {}
void tearDown(void) {}

typedef struct { int begin; int end; int instrs; uint16_t last_pc; uint16_t last_op; } HookLog;

static void on_begin(void *user, ccvm_t *vm, uint32_t dt_us) { (void)vm; (void)dt_us; ((HookLog*)user)->begin++; }
static void on_instr(void *user, ccvm_t *vm, uint16_t pc, const ccvm_instr_t *ins) {
    (void)vm;
    HookLog *l = (HookLog*)user;
    l->instrs++;
    l->last_pc = pc;
    l->last_op = ins->op;
}
static void on_end(void *user, ccvm_t *vm) { (void)vm; ((HookLog*)user)->end++; }

static void test_hooks_fire(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t c = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t m = ccvm_build_op2(b,CCVM_OP_MUL,in,c);
    ccvm_build_output(b,2,CCVM_TYPE_FX,m);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);

    HookLog log; memset(&log,0,sizeof(log));
    ccvm_hooks_t hooks; memset(&hooks,0,sizeof(hooks));
    hooks.user = &log;
    hooks.on_eval_begin = on_begin;
    hooks.on_instr = on_instr;
    hooks.on_eval_end = on_end;
    ccvm_set_hooks(&vm, &hooks);

    ccvm_value_t v; v.i = FXF(3.0f); ccvm_set_input(&vm,0,v);
    ccvm_eval(&vm,1000);
    TEST_ASSERT_EQUAL_INT(1, log.begin);
    TEST_ASSERT_EQUAL_INT(1, log.end);
    TEST_ASSERT_TRUE(log.instrs >= 2); /* CONST/MUL + END */
    TEST_ASSERT_EQUAL_UINT16(CCVM_OP_END, log.last_op);
    TEST_ASSERT_INT32_WITHIN(2, FXF(6.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

static void test_hooks_can_be_null(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_build_output(b,2,CCVM_TYPE_FX,in);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_set_hooks(&vm, NULL);
    ccvm_value_t v; v.i = FXF(7.0f); ccvm_set_input(&vm,0,v);
    ccvm_eval(&vm,1000);
    TEST_ASSERT_INT32_WITHIN(2, FXF(7.0f), ccvm_get_output(&vm,0).i);
    free(blob); ccvm_build_free(b);
}

typedef struct { uint16_t ops[64]; int n; } Trace;
static void on_instr_trace(void *user, ccvm_t *vm, uint16_t pc, const ccvm_instr_t *ins) {
    (void)vm; (void)pc;
    Trace *t=(Trace*)user; if (t->n < 64) t->ops[t->n++] = ins->op;
}

static void test_hook_trace_o0_vs_o2(void) {
    uint8_t *b0=NULL,*b2=NULL; size_t s0=0,s2=0;
    for (int level=0; level<=2; level+=2) {
        ccvm_builder_t *b = ccvm_build_new();
        ccvm_build_set_opt(b, level);
        ccvm_ref_t x = ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t c2 = ccvm_build_const_fx(b, FXF(2.0f));
        ccvm_ref_t c3 = ccvm_build_const_fx(b, FXF(3.0f));
        ccvm_ref_t sum = ccvm_build_op2(b,CCVM_OP_ADD,c2,c3); /* foldable */
        ccvm_ref_t r = ccvm_build_op2(b,CCVM_OP_MUL,x,sum);
        ccvm_ref_t dead = ccvm_build_const_fx(b, FXF(99.0f)); (void)dead;
        ccvm_build_output(b,2,CCVM_TYPE_FX,r);
        TEST_ASSERT_TRUE(ccvm_build_emit(b, level==0?&b0:&b2, level==0?&s0:&s2));
        ccvm_build_free(b);
    }
    ccvm_program_t p0,p2; TEST_ASSERT_TRUE(ccvm_program_load(b0,(uint32_t)s0,&p0)); TEST_ASSERT_TRUE(ccvm_program_load(b2,(uint32_t)s2,&p2));
    ccvm_value_t sl0[16], sl2[16]; uint32_t st0[1]={0}, st2[1]={0};
    ccvm_t v0,v2; ccvm_init(&v0,&p0,sl0,st0); ccvm_init(&v2,&p2,sl2,st2);
    Trace t0; memset(&t0,0,sizeof(t0)); Trace t2; memset(&t2,0,sizeof(t2));
    ccvm_hooks_t h0; memset(&h0,0,sizeof(h0)); h0.user=&t0; h0.on_instr=on_instr_trace;
    ccvm_hooks_t h2; memset(&h2,0,sizeof(h2)); h2.user=&t2; h2.on_instr=on_instr_trace;
    ccvm_set_hooks(&v0,&h0); ccvm_set_hooks(&v2,&h2);
    ccvm_value_t in; in.i = FXF(4.0f); ccvm_set_input(&v0,0,in); ccvm_set_input(&v2,0,in);
    ccvm_eval(&v0,1000); ccvm_eval(&v2,1000);
    TEST_ASSERT_EQUAL_INT32(ccvm_get_output(&v0,0).i, ccvm_get_output(&v2,0).i);
    TEST_ASSERT_TRUE(t2.n < t0.n); /* O2 should execute fewer instructions */
    TEST_ASSERT_EQUAL_UINT16(CCVM_OP_END, t0.ops[t0.n-1]);
    TEST_ASSERT_EQUAL_UINT16(CCVM_OP_END, t2.ops[t2.n-1]);
    free(b0); free(b2);
}

static void test_typed_lowering_trace(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t a = ccvm_build_input(b,1,CCVM_TYPE_I32);
    ccvm_ref_t c = ccvm_build_input(b,2,CCVM_TYPE_I32);
    ccvm_ref_t s = ccvm_build_op2(b,CCVM_OP_ADD,a,c); /* generic add, should lower to ADD_I32 */
    ccvm_build_output(b,10,CCVM_TYPE_I32,s);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    Trace t; memset(&t,0,sizeof(t)); ccvm_hooks_t h; memset(&h,0,sizeof(h)); h.user=&t; h.on_instr=on_instr_trace; ccvm_set_hooks(&vm,&h);
    ccvm_value_t va; va.i=2; ccvm_value_t vc; vc.i=3; ccvm_set_input(&vm,0,va); ccvm_set_input(&vm,1,vc);
    ccvm_eval(&vm,0);
    TEST_ASSERT_EQUAL_INT32(5, ccvm_get_output(&vm,0).i);
    /* expect ADD_I32 opcode present */
    int saw=0; for(int i=0;i<t.n;i++) if (t.ops[i]==CCVM_OP_ADD_I32) saw=1;
    TEST_ASSERT_TRUE(saw);
    free(blob); ccvm_build_free(b);
}

static void test_profile_counts(void) {
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t c=ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t m=ccvm_build_op2(b,CCVM_OP_MUL,a,c);
    ccvm_build_output(b,10,CCVM_TYPE_FX,m);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_profile_t prof; ccvm_profile_reset(&prof); ccvm_hooks_t hooks; ccvm_profile_attach(&vm,&hooks,&prof);
    ccvm_value_t v; v.i = FXF(3); ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0);
    TEST_ASSERT_EQUAL_UINT64(1, prof.eval_count);
    TEST_ASSERT_TRUE(prof.op_count[CCVM_OP_MUL] >= 1);
    free(blob); ccvm_build_free(b);
}



static void test_resumable_step_api(void) {
    ccvm_builder_t *b = ccvm_build_new();
    ccvm_ref_t in = ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t c = ccvm_build_const_fx(b, FXF(2.0f));
    ccvm_ref_t m = ccvm_build_op2(b,CCVM_OP_MUL,in,c);
    ccvm_build_output(b,2,CCVM_TYPE_FX,m);
    uint8_t *blob=NULL; size_t sz=0; TEST_ASSERT_TRUE(ccvm_build_emit(b,&blob,&sz));
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(blob,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);

    HookLog log; memset(&log,0,sizeof(log));
    ccvm_hooks_t hooks; memset(&hooks,0,sizeof(hooks));
    hooks.user = &log;
    hooks.on_eval_begin = on_begin;
    hooks.on_instr = on_instr;
    hooks.on_eval_end = on_end;
    ccvm_set_hooks(&vm, &hooks);

    ccvm_value_t v; v.i = FXF(3.0f); ccvm_set_input(&vm,0,v);
    TEST_ASSERT_TRUE(ccvm_eval_begin(&vm, 1000));
    int r = CCVM_STEP_RUNNING;
    int steps = 0;
    while (r == CCVM_STEP_RUNNING) {
        r = ccvm_eval_step(&vm);
        steps++;
    }
    TEST_ASSERT_EQUAL_INT(CCVM_STEP_DONE, r);
    TEST_ASSERT_TRUE(steps >= 2);
    TEST_ASSERT_EQUAL_INT(1, log.begin);
    TEST_ASSERT_EQUAL_INT(1, log.end);
    TEST_ASSERT_EQUAL_INT(steps, log.instrs);
    TEST_ASSERT_INT32_WITHIN(2, FXF(6.0f), ccvm_get_output(&vm,0).i);

    /* Step API can be used again for the next eval */
    TEST_ASSERT_TRUE(ccvm_eval_begin(&vm, 1000));
    TEST_ASSERT_EQUAL_INT(CCVM_STEP_RUNNING, ccvm_eval_step(&vm));
    TEST_ASSERT_TRUE(ccvm_eval_step(&vm) != CCVM_STEP_ERROR);
    ccvm_eval_abort(&vm);
    TEST_ASSERT_EQUAL_INT(2, log.end);

    /* Slot/state inspection accessors */
    TEST_ASSERT_EQUAL_UINT32((uint32_t)FXF(3.0f), ccvm_get_slot_bits(&vm, prog.inputs[0].slot));
    TEST_ASSERT_EQUAL_UINT32(0, ccvm_get_state_bits(&vm, 0));

    free(blob); ccvm_build_free(b);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_hooks_fire);
    RUN_TEST(test_hooks_can_be_null);
    RUN_TEST(test_hook_trace_o0_vs_o2);
    RUN_TEST(test_typed_lowering_trace);
    RUN_TEST(test_profile_counts);
    RUN_TEST(test_resumable_step_api);
    return UNITY_END();
}
