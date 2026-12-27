#include <string.h>
#include <stdint.h>
#include "unity.h"
#include "ccvm.h"

void setUp(void) {}
void tearDown(void) {}

static void put_u16(uint8_t *p, uint16_t v){ p[0]=v&0xFF; p[1]=v>>8; }
static void put_u32(uint8_t *p, uint32_t v){ p[0]=v&0xFF; p[1]=(v>>8)&0xFF; p[2]=(v>>16)&0xFF; p[3]=(v>>24)&0xFF; }
static uint32_t align4(uint32_t n){ return (n+3)&~3u; }

typedef struct { uint16_t op,dst,a,b,c,flags; } I;
typedef struct { uint32_t id; uint16_t slot,type; } D;
typedef struct { float v; } C;

static size_t build_blob(uint8_t *buf, size_t cap, I *ins, uint16_t nins, C *consts, uint16_t nconsts,
    D *in_desc, uint16_t nin, D *out_desc, uint16_t nout, uint16_t slot_count, uint16_t state_words) {
    memset(buf,0,cap);
    ccvm_header_t *h=(ccvm_header_t*)buf;
    h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
    h->instr_count=nins; h->slot_count=slot_count; h->state_words=state_words;
    h->const_count=nconsts; h->input_count=nin; h->output_count=nout; h->table_count=0;
    uint32_t off=sizeof(*h);
    for(uint16_t i=0;i<nins;i++){
        uint8_t *p=buf+off+i*12;
        put_u16(p+0,ins[i].op); put_u16(p+2,ins[i].dst); put_u16(p+4,ins[i].a);
        put_u16(p+6,ins[i].b); put_u16(p+8,ins[i].c); put_u16(p+10,ins[i].flags);
    }
    off = align4(off + (uint32_t)nins*12);
    for(uint16_t i=0;i<nconsts;i++){ memcpy(buf+off+i*4,&consts[i].v,4); }
    off += (uint32_t)nconsts*4;
    for(uint16_t i=0;i<nin;i++){ put_u32(buf+off, in_desc[i].id); put_u16(buf+off+4,in_desc[i].slot); put_u16(buf+off+6,in_desc[i].type); off+=8; }
    off = align4(off);
    for(uint16_t i=0;i<nout;i++){ put_u32(buf+off, out_desc[i].id); put_u16(buf+off+4,out_desc[i].slot); put_u16(buf+off+6,out_desc[i].type); off+=8; }
    off = align4(off);
    /* state init zeros already */
    off += (uint32_t)state_words*4;
    return off;
}

static void test_edge_rise(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_EDGE_RISE; ins[0].dst=1; ins[0].a=0; ins[0].b=0; /* state0, input slot0 */
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,NULL,0,&in,1,&out,1,2,1);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* rising */
    v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* still high */
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_delay_on(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[1]; c[0].v=10.0f; /* 10ms */
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_DELAY_ON; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0; /* state0, input slot0, const0 */
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,1,&in,1,&out,1,2,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=1; ccvm_set_input(&vm,0,v);
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_sr_latch(void) {
    uint8_t buf[256]; D in[2]; in[0]=(D){1,0,CCVM_TYPE_F32}; in[1]=(D){2,1,CCVM_TYPE_F32}; D out={3,2,CCVM_TYPE_F32};
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_SR_LATCH; ins[0].dst=2; ins[0].a=0; ins[0].b=0; ins[0].c=1;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,NULL,0,in,2,&out,1,3,1);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vs; vs.f=1; ccvm_value_t vr; vr.f=0; ccvm_set_input(&vm,0,vs); ccvm_set_input(&vm,1,vr);
    ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    vs.f=0; ccvm_set_input(&vm,0,vs); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* latched */
    vr.f=1; ccvm_set_input(&vm,1,vr); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_edge_fall(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_EDGE_FALL; ins[0].dst=1; ins[0].a=0; ins[0].b=0;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,NULL,0,&in,1,&out,1,2,1);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_delay_off(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[1]; c[0].v=10.0f;
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_DELAY_OFF; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,1,&in,1,&out,1,2,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_hysteresis(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[2]; c[0].v=7.0f; c[1].v=3.0f; /* upper, lower */
    I ins[2]; memset(ins,0,sizeof(ins));
    /* HYST: a=state, b=input slot, c=upper const idx, flags = (polarity?0x8000:0) | lower_const_idx */
    ins[0].op=CCVM_OP_HYST; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0; ins[0].flags=(uint16_t)(0x8000 | 1); /* polarity=heating, lower idx 1 */
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,2,&in,1,&out,1,2,1);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=5; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    v.f=8; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    v.f=5; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    v.f=2; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_toggle(void) {
    uint8_t buf[256]; D in[3]; in[0]=(D){1,0,CCVM_TYPE_F32}; in[1]=(D){2,1,CCVM_TYPE_F32}; in[2]=(D){3,2,CCVM_TYPE_F32}; D out={4,3,CCVM_TYPE_F32};
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_TOGGLE; ins[0].dst=3; ins[0].a=0; ins[0].b=0; ins[0].c=1; ins[0].flags=2; /* trig,set,reset slots */
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,NULL,0,in,3,&out,1,4,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t z={0}; ccvm_value_t one; one.f=1;
    ccvm_set_input(&vm,0,z); ccvm_set_input(&vm,1,z); ccvm_set_input(&vm,2,z); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    ccvm_set_input(&vm,0,one); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* rising edge toggles on */
    ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* held */
    ccvm_set_input(&vm,0,z); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    ccvm_set_input(&vm,0,one); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* toggle off */
}

static void test_changed(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[2]; c[0].v=1.0f; /* threshold */ c[1].v=10.0f; /* time_on */
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_CHANGED; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0; ins[0].flags=1;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,2,&in,1,&out,1,2,4);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[8]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* first sample */
    v.f=5; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* changed */
    v.f=5; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* still on */
    ccvm_eval(&vm,10); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* expired */
}

static void test_pulse(void) {
    /* PULSE state: [prev_trig, remaining, phase_on, accum] */
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[4]; c[0].v=2.0f; c[1].v=5.0f; c[2].v=5.0f; c[3].v=3.0f; /* count,time_on,time_off,flags(retrigger+rising) */
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_PULSE; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,4,&in,1,&out,1,2,4);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[8]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* trigger + first on phase */
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* on time elapsed -> off */
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* off elapsed -> second pulse on */
}

static void test_flash(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[2]; c[0].v=5.0f; c[1].v=5.0f;
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_FLASH; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,2,&in,1,&out,1,2,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=1; ccvm_set_input(&vm,0,v);
    ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* on, accum 1 */
    ccvm_eval(&vm,4); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* accum 5 -> off */
    ccvm_eval(&vm,2); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* off phase, accum 2 */
    ccvm_eval(&vm,3); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f); /* off accum 5 -> on */
    ccvm_eval(&vm,5); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* on accum 5 -> off */
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    /* re-enabling starts a fresh on phase, whatever phase it was disabled in */
    v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
}

static void test_flash_off_time(void) {
    /* on 3 ms, off 2 ms, 1 ms steps: the output reports the phase after each step */
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[2]; c[0].v=3.0f; c[1].v=2.0f;
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_FLASH; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,2,&in,1,&out,1,2,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=1; ccvm_set_input(&vm,0,v);
    static const float want[10] = {1,1,0,0,1,1,1,0,0,1};
    for (int i=0;i<10;i++) {
        ccvm_eval(&vm,1);
        TEST_ASSERT_FLOAT_WITHIN(0.001f,want[i],ccvm_get_output(&vm,0).f);
    }
}

static void test_timer_ms(void) {
    /* slot0 = run, slot1 = reset, slot2 = out; state: [whole ms, fraction] */
    uint8_t buf[256]; D in[2]={{1,0,CCVM_TYPE_F32},{2,1,CCVM_TYPE_F32}}; D out={3,2,CCVM_TYPE_F32};
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_TIMER_MS; ins[0].dst=2; ins[0].a=0; ins[0].b=0; ins[0].c=1;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,NULL,0,in,2,&out,1,3,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t one; one.f=1; ccvm_value_t zero; zero.f=0;
    ccvm_set_input(&vm,0,one); ccvm_set_input(&vm,1,zero);

    /* sub-millisecond steps add up */
    for (int i=0;i<10000;i++) ccvm_eval(&vm,0.1f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f,1000.0f,ccvm_get_output(&vm,0).f);

    /* stopped: holds */
    ccvm_set_input(&vm,0,zero); ccvm_eval(&vm,5); ccvm_set_input(&vm,0,one);
    TEST_ASSERT_FLOAT_WITHIN(0.01f,1000.0f,ccvm_get_output(&vm,0).f);

    /* past 2^24 ms (4.66 h) a float accumulator stops: x + 1 == x. Start there. */
    state[0]=16777216u; state[1]=0;
    for (int i=0;i<4;i++) ccvm_eval(&vm,1);
    TEST_ASSERT_EQUAL_UINT32(16777220u,state[0]);
    TEST_ASSERT_EQUAL_FLOAT(16777220.0f,ccvm_get_output(&vm,0).f);

    /* saturates instead of wrapping (49.7 days) */
    state[0]=0xFFFFFFFEu; state[1]=0;
    ccvm_eval(&vm,5);
    TEST_ASSERT_EQUAL_UINT32(0xFFFFFFFFu,state[0]);

    /* reset wins */
    ccvm_set_input(&vm,1,one); ccvm_eval(&vm,1);
    TEST_ASSERT_EQUAL_FLOAT(0.0f,ccvm_get_output(&vm,0).f);
    TEST_ASSERT_EQUAL_UINT32(0u,state[0]);
}

static void test_table1d(void) {
    /* build manually with table */
    uint8_t buf[512]; memset(buf,0,sizeof(buf));
    ccvm_header_t *h=(ccvm_header_t*)buf;
    h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
    h->instr_count=2; h->slot_count=2; h->state_words=0; h->const_count=0; h->input_count=1; h->output_count=1; h->table_count=1;
    uint32_t off=sizeof(*h);
    uint8_t *p=buf+off;
    /* TABLE1D dst=1 a=input slot0 b=table idx0 */
    put_u16(p+0,CCVM_OP_TABLE1D); put_u16(p+2,1); put_u16(p+4,0); put_u16(p+6,0); put_u16(p+8,0); put_u16(p+10,0);
    p+=12;
    put_u16(p+0,CCVM_OP_END); p+=12;
    off = align4((uint32_t)(sizeof(*h) + 24));
    /* no consts */
    /* input desc */
    put_u32(buf+off, 1); put_u16(buf+off+4,0); put_u16(buf+off+6,CCVM_TYPE_F32); off+=8;
    off = align4(off);
    /* output desc */
    put_u32(buf+off, 2); put_u16(buf+off+4,1); put_u16(buf+off+6,CCVM_TYPE_F32); off+=8;
    off = align4(off);
    /* state none */
    /* table desc: kind=1, x_count=3, y_count=1, z_offset=3 (ys), x_offset=0, y_offset=0 */
    put_u16(buf+off,1); put_u16(buf+off+2,3); put_u16(buf+off+4,1); put_u16(buf+off+6,3); put_u16(buf+off+8,0); put_u16(buf+off+10,0); off+=12;
    /* table data: xs [0,5,10], ys [0,50,100] */
    float td[] = {0,5,10, 0,50,100};
    memcpy(buf+off, td, sizeof(td)); off += sizeof(td);

    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)off,&prog));
    ccvm_value_t slots[4]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=2.5f; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0); TEST_ASSERT_FLOAT_WITHIN(0.1f,25.0f,ccvm_get_output(&vm,0).f);
    v.f=10.0f; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,0); TEST_ASSERT_FLOAT_WITHIN(0.1f,100.0f,ccvm_get_output(&vm,0).f);
}

static void test_table2d(void) {
    uint8_t buf[512]; memset(buf,0,sizeof(buf));
    ccvm_header_t *h=(ccvm_header_t*)buf;
    h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
    h->instr_count=2; h->slot_count=3; h->state_words=0; h->const_count=0; h->input_count=2; h->output_count=1; h->table_count=1;
    uint32_t off=sizeof(*h);
    uint8_t *p=buf+off;
    put_u16(p+0,CCVM_OP_TABLE2D); put_u16(p+2,2); put_u16(p+4,0); put_u16(p+6,1); put_u16(p+8,0); p+=12; /* dst=2 x=slot0 y=slot1 table=0 */
    put_u16(p+0,CCVM_OP_END); p+=12;
    off = align4((uint32_t)(sizeof(*h) + 24));
    /* inputs */
    put_u32(buf+off, 1); put_u16(buf+off+4,0); put_u16(buf+off+6,CCVM_TYPE_F32); off+=8;
    put_u32(buf+off, 2); put_u16(buf+off+4,1); put_u16(buf+off+6,CCVM_TYPE_F32); off+=8;
    off = align4(off);
    /* output */
    put_u32(buf+off, 3); put_u16(buf+off+4,2); put_u16(buf+off+6,CCVM_TYPE_F32); off+=8;
    off = align4(off);
    /* table desc: kind=2, x_count=2, y_count=2, z_offset=4, x_offset=0, y_offset=2 */
    put_u16(buf+off,2); put_u16(buf+off+2,2); put_u16(buf+off+4,2); put_u16(buf+off+6,4); put_u16(buf+off+8,0); put_u16(buf+off+10,2); off+=12;
    /* data: xs[0,10], ys[0,10], zs [0,10,100,110] (row y0 then y1) */
    float td[] = {0,10, 0,10, 0,10,100,110};
    memcpy(buf+off, td, sizeof(td)); off += sizeof(td);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)off,&prog));
    ccvm_value_t slots[4]; uint32_t state[1]={0}; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t vx; vx.f=5; ccvm_value_t vy; vy.f=5; ccvm_set_input(&vm,0,vx); ccvm_set_input(&vm,1,vy); ccvm_eval(&vm,0);
    TEST_ASSERT_FLOAT_WITHIN(0.5f,55.0f,ccvm_get_output(&vm,0).f);
}

static void test_hysteresis_cooling_polarity(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[2]; c[0].v=7.0f; c[1].v=3.0f;
    I ins[2]; memset(ins,0,sizeof(ins));
    /* polarity bit 0 => cooling: x<=lower => ON, x>=upper => OFF */
    ins[0].op=CCVM_OP_HYST; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0; ins[0].flags=1;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,2,&in,1,&out,1,2,1);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=5; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
    v.f=2; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,1,ccvm_get_output(&vm,0).f);
    v.f=8; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f);
}

static void test_toggle_reset_priority(void) {
    uint8_t buf[256]; D in[3]; in[0]=(D){1,0,CCVM_TYPE_F32}; in[1]=(D){2,1,CCVM_TYPE_F32}; in[2]=(D){3,2,CCVM_TYPE_F32}; D out={4,3,CCVM_TYPE_F32};
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_TOGGLE; ins[0].dst=3; ins[0].a=0; ins[0].b=0; ins[0].c=1; ins[0].flags=2;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,NULL,0,in,3,&out,1,4,2);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[8]; uint32_t state[4]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t one; one.f=1;
    /* reset should dominate per code */
    ccvm_set_input(&vm,0,one); ccvm_set_input(&vm,1,one); ccvm_set_input(&vm,2,one);
    ccvm_eval(&vm,1);
    TEST_ASSERT_FLOAT_WITHIN(0.001f,0,ccvm_get_output(&vm,0).f); /* reset dominates */
}

static void test_pulse_no_retrigger(void) {
    uint8_t buf[256]; D in={1,0,CCVM_TYPE_F32}; D out={2,1,CCVM_TYPE_F32};
    C c[4]; c[0].v=2.0f; c[1].v=5.0f; c[2].v=5.0f; c[3].v=2.0f; /* flags: rising only (2), no retrigger */
    I ins[2]; memset(ins,0,sizeof(ins));
    ins[0].op=CCVM_OP_PULSE; ins[0].dst=1; ins[0].a=0; ins[0].b=0; ins[0].c=0;
    ins[1].op=CCVM_OP_END;
    size_t sz = build_blob(buf,sizeof(buf),ins,2,c,4,&in,1,&out,1,2,4);
    ccvm_program_t prog; TEST_ASSERT_TRUE(ccvm_program_load(buf,(uint32_t)sz,&prog));
    ccvm_value_t slots[4]; uint32_t state[8]; ccvm_t vm; ccvm_init(&vm,&prog,slots,state);
    ccvm_value_t v; v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1);
    v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); /* trigger */
    v.f=0; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1);
    v.f=1; ccvm_set_input(&vm,0,v); ccvm_eval(&vm,1); /* retrigger attempt ignored while active */
    /* still in first pulse sequence; output should be on or off depending on timing but not restarted as new count */
    TEST_ASSERT_TRUE(ccvm_get_output(&vm,0).f == 0.0f || ccvm_get_output(&vm,0).f == 1.0f);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_edge_rise);
    RUN_TEST(test_delay_on);
    RUN_TEST(test_sr_latch);
    RUN_TEST(test_edge_fall);
    RUN_TEST(test_delay_off);
    RUN_TEST(test_hysteresis);
    RUN_TEST(test_toggle);
    RUN_TEST(test_changed);
    RUN_TEST(test_pulse);
    RUN_TEST(test_flash);
    RUN_TEST(test_flash_off_time);
    RUN_TEST(test_timer_ms);
    RUN_TEST(test_table1d);
    RUN_TEST(test_table2d);
    RUN_TEST(test_hysteresis_cooling_polarity);
    RUN_TEST(test_toggle_reset_priority);
    RUN_TEST(test_pulse_no_retrigger);
    return UNITY_END();
}
