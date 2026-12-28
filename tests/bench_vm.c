#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include "ccvm.h"
#include "ccvm_build.h"
#include "test_fx.h"
#ifdef CCVM_ENABLE_HOOKS
#include "ccvm_profile.h"
#endif

static double now_ns(void){
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    return (double)ts.tv_sec*1e9 + (double)ts.tv_nsec;
}

typedef struct { const char *name; double ns; } R;

static double bench_blob(uint8_t *blob,size_t sz, uint32_t dt_us, int iters){
    ccvm_program_t prog; if(!ccvm_program_load(blob,(uint32_t)sz,&prog)) return -1;
    ccvm_value_t slots[16]; uint32_t state[16];
    ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
#ifdef CCVM_ENABLE_HOOKS
    /* Example: hook-based profiling (counts). Disabled in normal builds. */
    ccvm_profile_t prof; ccvm_hooks_t hooks; ccvm_profile_reset(&prof); ccvm_profile_attach(&vm,&hooks,&prof);
#endif
    for(uint32_t i=0;i<ccvm_program_input_count(&prog);i++){ ccvm_value_t v; v.i=FXF(1.0f); ccvm_set_input(&vm,i,v);}
    for(int i=0;i<2000;i++) ccvm_eval(&vm,dt_us); /* warmup */
#ifdef CCVM_ENABLE_HOOKS
    ccvm_profile_reset(&prof);
#endif
    double samples[7]; int batches=7;
    for(int b=0;b<batches;b++){
        double t0=now_ns();
        for(int i=0;i<iters;i++) ccvm_eval(&vm,dt_us);
        double t1=now_ns();
        samples[b]=(t1-t0)/(double)iters;
    }
    for(int i=0;i<batches;i++) for(int j=i+1;j<batches;j++) if(samples[j]<samples[i]){ double t=samples[i]; samples[i]=samples[j]; samples[j]=t; }
#ifdef CCVM_ENABLE_HOOKS
    (void)prof; /* prof.op_count/instr_count available for inspection */
#endif
    return samples[batches/2]; /* median */
}

static double bench_op2(uint16_t op, int iters){
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX);
    ccvm_ref_t r=ccvm_build_op2(b,op,a,c);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
    double ns=bench_blob(blob,sz,1000u,iters); free(blob); return ns;
}
static double bench_op1(uint16_t op, int iters){
    ccvm_builder_t *b=ccvm_build_new();
    ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX);
    ccvm_ref_t r=ccvm_build_op1(b,op,a);
    ccvm_build_output(b,10,CCVM_TYPE_FX,r);
    uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
    double ns=bench_blob(blob,sz,1000u,iters); free(blob); return ns;
}

int main(void){
    int iters=2000000;
    R r[64]; int n=0;
    r[n++] = (R){"ADD", bench_op2(CCVM_OP_ADD,iters)};
    r[n++] = (R){"SUB", bench_op2(CCVM_OP_SUB,iters)};
    r[n++] = (R){"MUL", bench_op2(CCVM_OP_MUL,iters)};
    r[n++] = (R){"DIV", bench_op2(CCVM_OP_DIV,iters)};
    r[n++] = (R){"MIN", bench_op2(CCVM_OP_MIN,iters)};
    r[n++] = (R){"MAX", bench_op2(CCVM_OP_MAX,iters)};
    r[n++] = (R){"MOD", bench_op2(CCVM_OP_MOD,iters)};
    r[n++] = (R){"CMP_GT", bench_op2(CCVM_OP_CMP_GT,iters)};
    r[n++] = (R){"AND", bench_op2(CCVM_OP_AND,iters)};
    r[n++] = (R){"XOR", bench_op2(CCVM_OP_XOR,iters)};
    r[n++] = (R){"NEG", bench_op1(CCVM_OP_NEG,iters)};
    r[n++] = (R){"ABS", bench_op1(CCVM_OP_ABS,iters)};
    r[n++] = (R){"NOT", bench_op1(CCVM_OP_NOT,iters)};
    /* stateful */
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_edge_rise(b,in); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"EDGE_RISE", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_delay_on(b,in,10000u); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"DELAY_ON", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_lpf_1p(b,in,250000u); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"LPF_1P", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32);
        ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_ADD_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"ADD_I32", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32);
        ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_BIT_AND,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"BIT_AND", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t x=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t lo=ccvm_build_const_fx(b, FXF(0.0f)); ccvm_ref_t hi=ccvm_build_const_fx(b, FXF(10.0f));
        ccvm_ref_t o=ccvm_build_op3(b,CCVM_OP_CLAMP,x,lo,hi); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"CLAMP", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t x=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t lo=ccvm_build_const_fx(b, FXF(0.0f)); ccvm_ref_t hi=ccvm_build_const_fx(b, FXF(10.0f));
        ccvm_ref_t o=ccvm_build_in_range(b,x,lo,hi); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"IN_RANGE", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t rst=ccvm_build_input(b,2,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_timer_us(b,in,rst); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"TIMER_US", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t inc=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t dec=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t rst=ccvm_build_input(b,3,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_counter(b,inc,dec,rst); ccvm_build_output(b,10,CCVM_TYPE_I32,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"COUNTER", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32);
        ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_SHL,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"SHL", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32);
        ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_MOD_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"MOD_I32", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t rst=ccvm_build_input(b,2,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_min_hold(b,in,rst); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"MIN_HOLD", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_slew(b,in, FXF(0.1f), FXF(0.1f)); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"SLEW", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_hysteresis(b,in, FXF(7.0f), FXF(3.0f), true); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"HYST", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t s=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t r0=ccvm_build_input(b,2,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_sr_latch(b,s,r0); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"SR_LATCH", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX);
        ccvm_ref_t o=ccvm_build_changed(b,in, FXF(1.0f), 10000u); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"CHANGED", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32);
        ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_DIV_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"DIV_I32", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_SHR,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++] = (R){"SHR", bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_BIT_OR,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++] = (R){"BIT_OR", bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op1(b,CCVM_OP_BIT_NOT,a); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++] = (R){"BIT_NOT", bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_EQ,a,c); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_EQ",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_NE,a,c); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_NE",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_LT,a,c); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_LT",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_LE,a,c); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_LE",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_GE,a,c); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_GE",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_OR,a,c); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"OR",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t d=ccvm_build_input(b,3,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op3(b,CCVM_OP_MUX,a,c,d); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"MUX",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_SUB_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"SUB_I32",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_MUL_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"MUL_I32",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_LT_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_LT_I32",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_CMP_EQ_I32,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CMP_EQ_I32",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op1(b,CCVM_OP_I32_TO_FX,a); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"I32_TO_FX",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_op1(b,CCVM_OP_FX_TO_I32,a); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"FX_TO_I32",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op2(b,CCVM_OP_BIT_XOR,a,c); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"BIT_XOR",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t a=ccvm_build_input(b,1,CCVM_TYPE_I32); ccvm_ref_t c=ccvm_build_input(b,2,CCVM_TYPE_I32); ccvm_ref_t d=ccvm_build_input(b,3,CCVM_TYPE_I32); ccvm_ref_t o=ccvm_build_op3(b,CCVM_OP_CLAMP_I32,a,c,d); ccvm_build_output(b,10,CCVM_TYPE_I32,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"CLAMP_I32",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_edge_fall(b,in); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"EDGE_FALL",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_delay_off(b,in,10000u); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"DELAY_OFF",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t rst=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_max_hold(b,in,rst); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"MAX_HOLD",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_flash(b,in, 5000u, 5000u); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"FLASH",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t in=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_pulse(b,in, 2u, 5000u, 5000u, true, true); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"PULSE",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    { ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t t=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_ref_t s=ccvm_build_input(b,2,CCVM_TYPE_FX); ccvm_ref_t r0=ccvm_build_input(b,3,CCVM_TYPE_FX); ccvm_ref_t o=ccvm_build_toggle(b,t,s,r0); ccvm_build_output(b,10,CCVM_TYPE_FX,o); uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b); r[n++]=(R){"TOGGLE",bench_blob(blob,sz,1000u,iters)}; free(blob); }
    {
        ccvm_builder_t *b=ccvm_build_new(); ccvm_ref_t x=ccvm_build_input(b,1,CCVM_TYPE_FX); ccvm_fx_t xs[]={FXF(0.0f),FXF(1.0f),FXF(2.0f),FXF(3.0f)}; ccvm_fx_t ys[]={FXF(0.0f),FXF(10.0f),FXF(20.0f),FXF(30.0f)};
        ccvm_ref_t o=ccvm_build_table1d(b,x,xs,ys,4); ccvm_build_output(b,10,CCVM_TYPE_FX,o);
        uint8_t *blob=NULL; size_t sz=0; ccvm_build_emit(b,&blob,&sz); ccvm_build_free(b);
        r[n++] = (R){"TABLE1D", bench_blob(blob,sz,1000u,iters)}; free(blob);
    }
    /* TABLE2D manual */
    {
        uint8_t buf[512]; memset(buf,0,sizeof(buf));
        ccvm_header_t *h=(ccvm_header_t*)buf; h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
        h->instr_count=2; h->slot_count=3; h->const_count=0; h->input_count=2; h->output_count=1; h->table_count=1;
        uint32_t off=sizeof(*h); uint8_t *p=buf+off;
        p[0]=CCVM_OP_TABLE2D; p[2]=2; p[4]=0; p[6]=1; p[8]=0; p+=12; p[0]=CCVM_OP_END; p+=12;
        off=(uint32_t)(sizeof(*h)+24); off=(off+3)&~3u;
        /* inputs */
        uint8_t *q=buf+off; q[0]=1;q[4]=0;q[6]=0; q[8]=2;q[12]=1;q[14]=0; off+=16; off=(off+3)&~3u;
        /* output */
        q=buf+off; q[0]=3;q[4]=2;q[6]=0; off+=8; off=(off+3)&~3u;
        /* table desc */
        uint16_t tdsc[6]={2,2,2,4,0,2}; memcpy(buf+off,tdsc,sizeof(tdsc)); off+=12;
        ccvm_fx_t td[]={FXF(0.0f),FXF(10.0f),FXF(0.0f),FXF(10.0f),FXF(0.0f),FXF(10.0f),FXF(100.0f),FXF(110.0f)}; memcpy(buf+off,td,sizeof(td)); off+=sizeof(td);
        r[n++] = (R){"TABLE2D", bench_blob(buf,off,1.0f,iters)};
    }
    /* SCALE manual */
    {
        uint8_t buf[256]; memset(buf,0,sizeof(buf));
        ccvm_header_t *h=(ccvm_header_t*)buf; h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
        h->instr_count=2; h->slot_count=2; h->const_count=2; h->input_count=1; h->output_count=1;
        uint32_t off=sizeof(*h); uint8_t *p=buf+off;
        p[0]=CCVM_OP_SCALE; p[1]=0; p[2]=1; p[3]=0; p[4]=0; p[5]=0; p[6]=0; p[7]=0; p[8]=1; p[9]=0; p+=12;
        p[0]=CCVM_OP_END; p+=12; off=(uint32_t)(sizeof(*h)+24); off=(off+3)&~3u;
        ccvm_fx_t c0=FXF(2.0f),c1=FXF(3.0f); memcpy(buf+off,&c0,4); off+=4; memcpy(buf+off,&c1,4); off+=4;
        buf[off]=1; buf[off+4]=0; buf[off+6]=0; off+=8; off=(off+3)&~3u;
        buf[off]=2; buf[off+4]=1; buf[off+6]=0; off+=8; off=(off+3)&~3u;
        r[n++] = (R){"SCALE", bench_blob(buf,off,1.0f,iters)};
    }
    /* sort */
    for(int i=0;i<n;i++) for(int j=i+1;j<n;j++) if(r[j].ns<r[i].ns){ R t=r[i]; r[i]=r[j]; r[j]=t; }
    double base = r[0].ns > 0 ? r[0].ns : 1.0;
    printf("| Rank | Opcode | ns/eval (approx, PC) | Relative |\n|---:|---|---:|---:|\n");
    for(int i=0;i<n;i++) printf("| %d | %s | %.2f | %.2fx |\n", i+1, r[i].name, r[i].ns, r[i].ns/base);
    return 0;
}
