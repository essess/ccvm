#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "unity.h"
#include "ccvm.h"
#include "test_fx.h"

static unsigned char buf[512];

static void build_add_program(void) {
    memset(buf, 0, sizeof(buf));
    size_t off = 0;

    ccvm_header_t *h = (ccvm_header_t *)(buf + off);
    h->magic = CCVM_MAGIC;
    h->version = CCVM_VERSION;
    h->instr_count = 2;
    h->slot_count = 3;
    h->state_words = 0;
    h->const_count = 0;
    h->input_count = 2;
    h->output_count = 1;
    h->table_count = 0;
    h->reserved = 0;
    off += sizeof(ccvm_header_t);

    ccvm_instr_t *ins = (ccvm_instr_t *)(buf + off);
    ins[0].op = CCVM_OP_ADD; ins[0].dst = 2; ins[0].a = 0; ins[0].b = 1; ins[0].c = 0; ins[0].flags = 0;
    ins[1].op = CCVM_OP_END; ins[1].dst = 0; ins[1].a = 0; ins[1].b = 0; ins[1].c = 0; ins[1].flags = 0;
    off += 2 * sizeof(ccvm_instr_t);
    off = (off + 3) & ~3;

    ccvm_io_desc_t *inmap = (ccvm_io_desc_t *)(buf + off);
    inmap[0].id = 10; inmap[0].slot = 0; inmap[0].type = CCVM_TYPE_FX;
    inmap[1].id = 11; inmap[1].slot = 1; inmap[1].type = CCVM_TYPE_FX;
    off += 2 * sizeof(ccvm_io_desc_t);
    off = (off + 3) & ~3;

    ccvm_io_desc_t *outmap = (ccvm_io_desc_t *)(buf + off);
    outmap[0].id = 20; outmap[0].slot = 2; outmap[0].type = CCVM_TYPE_FX;
    off += 1 * sizeof(ccvm_io_desc_t);
    off = (off + 3) & ~3;
    (void)off;
}

static uint32_t program_size(void) {
    size_t off = sizeof(ccvm_header_t);
    off += 2 * sizeof(ccvm_instr_t);
    off = (off + 3) & ~3;
    off += 2 * sizeof(ccvm_io_desc_t);
    off = (off + 3) & ~3;
    off += 1 * sizeof(ccvm_io_desc_t);
    off = (off + 3) & ~3;
    return (uint32_t)off;
}

void setUp(void) {}
void tearDown(void) {}

void test_program_loads(void) {
    build_add_program();
    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(buf, program_size(), &prog));
    TEST_ASSERT_EQUAL_UINT32(3, ccvm_program_slot_count(&prog));
    TEST_ASSERT_EQUAL_UINT32(2, ccvm_program_input_count(&prog));
    TEST_ASSERT_EQUAL_UINT32(1, ccvm_program_output_count(&prog));
}

void test_add_eval(void) {
    build_add_program();
    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(buf, program_size(), &prog));

    ccvm_value_t slots[3];
    uint32_t state[1] = {0};
    ccvm_t vm;
    ccvm_init(&vm, &prog, slots, state);

    ccvm_value_t v; v.i = FX(3500);
    ccvm_set_input(&vm, 0, v);
    v.i = FX(2250);
    ccvm_set_input(&vm, 1, v);
    ccvm_eval(&vm, 16000);

    TEST_ASSERT_INT32_WITHIN(1, FX(5750), ccvm_get_output(&vm, 0).i);
}

void test_find_io_by_id(void) {
    build_add_program();
    ccvm_program_t prog;
    TEST_ASSERT_TRUE(ccvm_program_load(buf, program_size(), &prog));
    TEST_ASSERT_EQUAL_INT(0, ccvm_find_input(&prog, 10));
    TEST_ASSERT_EQUAL_INT(1, ccvm_find_input(&prog, 11));
    TEST_ASSERT_EQUAL_INT(-1, ccvm_find_input(&prog, 999));
    TEST_ASSERT_EQUAL_INT(0, ccvm_find_output(&prog, 20));
}


void test_rejects_bad_header(void) {
    ccvm_program_t prog;
    uint8_t buf[64]; memset(buf,0,sizeof(buf));
    ccvm_header_t *h=(ccvm_header_t*)buf;
    h->magic = 0xDEADBEEF; h->version = CCVM_VERSION;
    TEST_ASSERT_FALSE(ccvm_program_load(buf,sizeof(buf),&prog));
    h->magic = CCVM_MAGIC; h->version = 99;
    TEST_ASSERT_FALSE(ccvm_program_load(buf,sizeof(buf),&prog));
}

void test_rejects_truncated(void) {
    build_add_program();
    ccvm_program_t prog;
    TEST_ASSERT_FALSE(ccvm_program_load(buf, 8, &prog));
}

void test_rejects_corrupt_counts(void) {
    build_add_program();
    ccvm_program_t prog;
    ccvm_header_t *h = (ccvm_header_t*)buf;
    uint16_t saved = h->instr_count;
    h->instr_count = 999;
    TEST_ASSERT_FALSE(ccvm_program_load(buf, program_size(), &prog));
    h->instr_count = saved;
}

void test_rejects_oversized_sections(void) {
    build_add_program();
    ccvm_program_t prog;
    ccvm_header_t *h = (ccvm_header_t*)buf;
    uint16_t saved;
    saved = h->const_count; h->const_count = 500; TEST_ASSERT_FALSE(ccvm_program_load(buf, program_size(), &prog)); h->const_count = saved;
    build_add_program(); h = (ccvm_header_t*)buf;
    saved = h->input_count; h->input_count = 500; TEST_ASSERT_FALSE(ccvm_program_load(buf, program_size(), &prog)); h->input_count = saved;
    build_add_program(); h = (ccvm_header_t*)buf;
    saved = h->output_count; h->output_count = 500; TEST_ASSERT_FALSE(ccvm_program_load(buf, program_size(), &prog)); h->output_count = saved;
    build_add_program(); h = (ccvm_header_t*)buf;
    saved = h->state_words; h->state_words = 500; TEST_ASSERT_FALSE(ccvm_program_load(buf, program_size(), &prog)); h->state_words = saved;
    build_add_program(); h = (ccvm_header_t*)buf;
    saved = h->table_count; h->table_count = 500; TEST_ASSERT_FALSE(ccvm_program_load(buf, program_size(), &prog)); h->table_count = saved;
}

void test_rejects_bad_table_desc(void) {
    uint8_t buf[256]; memset(buf,0,sizeof(buf));
    ccvm_header_t *h=(ccvm_header_t*)buf;
    h->magic=CCVM_MAGIC; h->version=CCVM_VERSION;
    h->instr_count=1; h->slot_count=1; h->state_words=0; h->const_count=0; h->input_count=0; h->output_count=0; h->table_count=1;
    uint32_t off=sizeof(*h);
    /* END instr */
    uint8_t *p=buf+off; p[0]=CCVM_OP_END; off = (off + 12 + 3) & ~3u;
    /* table desc with out of range offsets */
    buf[off+0]=1; buf[off+1]=0; /* kind=1 */
    buf[off+2]=10; buf[off+3]=0; /* x_count=10 */
    buf[off+4]=1; buf[off+5]=0;
    buf[off+6]=50; buf[off+7]=0; /* z_offset big */
    buf[off+8]=0; buf[off+9]=0;
    buf[off+10]=0; buf[off+11]=0;
    off += 12;
    /* no table data */
    ccvm_program_t prog;
    TEST_ASSERT_FALSE(ccvm_program_load(buf, off, &prog));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_program_loads);
    RUN_TEST(test_add_eval);
    RUN_TEST(test_find_io_by_id);
    RUN_TEST(test_rejects_bad_header);
    RUN_TEST(test_rejects_truncated);
    RUN_TEST(test_rejects_corrupt_counts);
    RUN_TEST(test_rejects_oversized_sections);
    RUN_TEST(test_rejects_bad_table_desc);
    return UNITY_END();
}
