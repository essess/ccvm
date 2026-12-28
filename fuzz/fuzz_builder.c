#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "ccvm.h"
#include "ccvm_build.h"

static uint8_t pick(const uint8_t *data, size_t size, size_t *off) {
    if (*off >= size) return 0;
    return data[(*off)++];
}

static uint32_t pick_u32(const uint8_t *data, size_t size, size_t *off) {
    uint32_t v = 0;
    for (int i=0;i<4;i++) v |= ((uint32_t)pick(data,size,off)) << (8*i);
    return v;
}


static uint16_t pick_op(uint8_t b) {
    uint16_t ops[] = {CCVM_OP_ADD,CCVM_OP_SUB,CCVM_OP_MUL,CCVM_OP_MIN,CCVM_OP_MAX,CCVM_OP_NEG,CCVM_OP_ABS};
    return ops[b % (sizeof(ops)/sizeof(ops[0]))];
}

static void run_graph(const uint8_t *data, size_t size, int opt_level) {
    size_t off = 0;
    uint8_t ninputs = (pick(data,size,&off) % 4) + 1;
    uint8_t nconsts = (pick(data,size,&off) % 8);
    uint8_t nnodes = (pick(data,size,&off) % 32);
    uint8_t nouts = (pick(data,size,&off) % 4) + 1;

    ccvm_builder_t *b = ccvm_build_new();
    if (!b) return;
    ccvm_build_set_opt(b, opt_level);

    ccvm_ref_t refs[128];
    uint32_t nrefs = 0;

    for (uint8_t i=0;i<ninputs && nrefs<128;i++) {
        refs[nrefs++] = ccvm_build_input(b, (uint32_t)i+1, CCVM_TYPE_FX);
    }
    for (uint8_t i=0;i<nconsts && nrefs<128;i++) {
        ccvm_fx_t v = (ccvm_fx_t)pick_u32(data,size,&off);
        refs[nrefs++] = ccvm_build_const_fx(b, v);
    }
    for (uint8_t i=0;i<nnodes && nrefs<128;i++) {
        uint16_t op = pick_op(pick(data,size,&off));
        uint32_t a = refs[pick(data,size,&off) % nrefs];
        ccvm_ref_t r;
        if (op == CCVM_OP_NEG || op == CCVM_OP_ABS) {
            r = ccvm_build_op1(b, op, a);
        } else {
            uint32_t bb = refs[pick(data,size,&off) % nrefs];
            r = ccvm_build_op2(b, op, a, bb);
        }
        refs[nrefs++] = r;
    }
    for (uint8_t i=0;i<nouts && nrefs>0;i++) {
        uint32_t src = refs[pick(data,size,&off) % nrefs];
        ccvm_build_output(b, (uint32_t)100+i, CCVM_TYPE_FX, src);
    }

    uint8_t *blob=NULL; size_t blob_size=0;
    if (!ccvm_build_emit(b, &blob, &blob_size)) { ccvm_build_free(b); return; }
    ccvm_build_debug_t dbg;
    if (ccvm_build_get_debug(b, &dbg)) {
        ccvm_build_debug_free(&dbg);
    }
    ccvm_build_free(b);

    ccvm_program_t prog;
    if (!ccvm_program_load(blob, (uint32_t)blob_size, &prog)) { free(blob); return; }
    uint32_t sc = ccvm_program_slot_count(&prog);
    uint32_t sw = ccvm_program_state_words(&prog);
    if (sc > 1024 || sw > 1024) { free(blob); return; }

    ccvm_value_t slots[1024];
    uint32_t state[1024];
    ccvm_t vm;
    ccvm_init(&vm, &prog, slots, state);
    /* fixed test inputs */
    uint32_t ic = ccvm_program_input_count(&prog);
    for (uint32_t i=0;i<ic;i++) { ccvm_value_t v; v.i = (ccvm_fx_t)(((int32_t)i * 5 - 2) * CCVM_FX_ONE / 4); ccvm_set_input(&vm, i, v); }
    ccvm_eval(&vm, 1000);
    uint32_t oc = ccvm_program_output_count(&prog);
    for (uint32_t i=0;i<oc;i++) { volatile int32_t f = ccvm_get_output(&vm,i).i; (void)f; }
    free(blob);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size < 8) return 0;

    /* build and eval at O0 and O2, compare results */
    size_t off = 0;
    uint8_t ninputs = (pick(data,size,&off) % 4) + 1;
    uint8_t nconsts = (pick(data,size,&off) % 8);
    uint8_t nnodes = (pick(data,size,&off) % 32);
    uint8_t nouts = (pick(data,size,&off) % 4) + 1;

    uint8_t *blob0=NULL,*blob2=NULL; size_t sz0=0,sz2=0;
    for (int level=0; level<=2; level+=2) {
        size_t off2 = 0;
        /* rebuild same graph */
        (void)off2;
        ccvm_builder_t *b = ccvm_build_new();
        if (!b) return 0;
        ccvm_build_set_opt(b, level);
        ccvm_ref_t refs[128]; uint32_t nrefs=0;
        size_t o = 0;
        pick(data,size,&o); pick(data,size,&o); pick(data,size,&o); pick(data,size,&o); /* consume header bytes */
        o = 4;
        for (uint8_t i=0;i<ninputs && nrefs<128;i++) refs[nrefs++] = ccvm_build_input(b, (uint32_t)i+1, CCVM_TYPE_FX);
        for (uint8_t i=0;i<nconsts && nrefs<128;i++) {
            ccvm_fx_t v = (ccvm_fx_t)pick_u32(data,size,&o);
            refs[nrefs++] = ccvm_build_const_fx(b, v);
        }
        /* exercise const_i32 + typed i32 ops in the O0 vs O2 differential */
        if (nrefs + 4 < 128) {
            int32_t ia = (int32_t)(pick_u32(data, size, &o) % 1000);
            int32_t ib = (int32_t)(pick_u32(data, size, &o) % 1000);
            ccvm_ref_t ri1 = ccvm_build_const_i32(b, ia);
            ccvm_ref_t ri2 = ccvm_build_const_i32(b, ib);
            uint16_t iops[4] = { CCVM_OP_SUB_I32, CCVM_OP_ADD_I32, CCVM_OP_MUL_I32, CCVM_OP_MOD_I32 };
            uint16_t iop = iops[pick(data, size, &o) % 4];
            ccvm_ref_t ir = ccvm_build_op2(b, iop, ri1, ri2);
            refs[nrefs++] = ir;
        }
        /* exercise u32 opcodes too */
        if (nrefs + 4 < 128) {
            int32_t ua = (int32_t)pick_u32(data, size, &o);
            int32_t ub = (int32_t)pick_u32(data, size, &o);
            ccvm_ref_t ru1 = ccvm_build_const_i32(b, ua);
            ccvm_ref_t ru2 = ccvm_build_const_i32(b, ub);
            uint8_t usel = pick(data, size, &o) % 6;
            ccvm_ref_t ur;
            if (usel == 0) ur = ccvm_build_op2(b, CCVM_OP_DIV_U32, ru1, ru2);
            else if (usel == 1) ur = ccvm_build_op2(b, CCVM_OP_MOD_U32, ru1, ru2);
            else if (usel == 2) ur = ccvm_build_op2(b, CCVM_OP_SHR_U32, ru1, ru2);
            else if (usel == 3) ur = ccvm_build_op2(b, CCVM_OP_CMP_LT_U32, ru1, ru2);
            else if (usel == 4) ur = ccvm_build_op1(b, CCVM_OP_U32_TO_FX, ru1);
            else ur = ccvm_build_op1(b, CCVM_OP_FX_TO_U32, ru2);
            refs[nrefs++] = ur;
        }
        for (uint8_t i=0;i<nnodes && nrefs<128;i++) {
            uint16_t op = pick_op(pick(data,size,&o));
            uint32_t a = refs[pick(data,size,&o) % nrefs];
            ccvm_ref_t r;
            if (op == CCVM_OP_NEG || op == CCVM_OP_ABS) r = ccvm_build_op1(b, op, a);
            else { uint32_t bb = refs[pick(data,size,&o) % nrefs]; r = ccvm_build_op2(b, op, a, bb); }
            refs[nrefs++] = r;
        }
        for (uint8_t i=0;i<nouts && nrefs>0;i++) {
            uint32_t src = refs[pick(data,size,&o) % nrefs];
            ccvm_build_output(b, (uint32_t)100+i, CCVM_TYPE_FX, src);
        }
        uint8_t **bp = (level==0)?&blob0:&blob2; size_t *sp=(level==0)?&sz0:&sz2;
        if (!ccvm_build_emit(b,bp,sp)) { ccvm_build_free(b); if(blob0)free(blob0); if(blob2)free(blob2); return 0; }
        ccvm_build_free(b);
    }

    ccvm_program_t p0,p2;
    if (!ccvm_program_load(blob0,(uint32_t)sz0,&p0) || !ccvm_program_load(blob2,(uint32_t)sz2,&p2)) { free(blob0); free(blob2); return 0; }
    uint32_t sc0=ccvm_program_slot_count(&p0), sc2=ccvm_program_slot_count(&p2);
    uint32_t sw0=ccvm_program_state_words(&p0), sw2=ccvm_program_state_words(&p2);
    uint32_t ic=ccvm_program_input_count(&p0), oc=ccvm_program_output_count(&p0);
    if (sc0>1024||sc2>1024||sw0>1024||sw2>1024) { free(blob0); free(blob2); return 0; }
    if (ic!=ccvm_program_input_count(&p2) || oc!=ccvm_program_output_count(&p2)) { free(blob0); free(blob2); abort(); }

    ccvm_value_t s0[1024], s2v[1024]; uint32_t st0[1024]={0}, st2[1024]={0};
    ccvm_t v0,v2; ccvm_init(&v0,&p0,s0,st0); ccvm_init(&v2,&p2,s2v,st2);
    for (uint32_t i=0;i<ic;i++) { ccvm_value_t v; v.i = (ccvm_fx_t)(((int32_t)i * 5 - 2) * CCVM_FX_ONE / 4); ccvm_set_input(&v0,i,v); ccvm_set_input(&v2,i,v); }
    ccvm_eval(&v0,1000); ccvm_eval(&v2,1000);
    for (uint32_t i=0;i<oc;i++) {
        uint32_t a=ccvm_get_output(&v0,i).u, c=ccvm_get_output(&v2,i).u;
        if (a != c) {
            fprintf(stderr, "O0/O2 mismatch out=%u a=0x%08x c=0x%08x\n", i, a, c);
            abort(); /* differential mismatch */
        }
    }
    free(blob0); free(blob2);
    return 0;
}
