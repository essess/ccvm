#ifndef CCVM_BYTECODE_H
/* .bb bytecode format (CCVM). Shared contract between builder and VM. */
#define CCVM_BYTECODE_H

#include <stdint.h>

#define CCVM_MAGIC   0x4343564Du /* "CCVM" */
/* 3: TIMER_MS takes two state words (was one). Blobs built for version 2 are rejected. */
#define CCVM_VERSION 3u

#define CCVM_TYPE_F32 0u
#define CCVM_TYPE_I32 1u
#define CCVM_TYPE_U32 2u
#define CCVM_TYPE_BOOL 3u

typedef enum {
    CCVM_OP_END = 0,
    CCVM_OP_CONST,        /* dst=slot, a=const_idx */
    CCVM_OP_LOAD_INPUT,   /* dst=slot, a=input_idx */
    CCVM_OP_STORE_OUTPUT, /* a=slot, b=output_idx */
    CCVM_OP_ADD,          /* dst, a, b */
    CCVM_OP_SUB,          /* dst, a, b */
    CCVM_OP_MUL,          /* dst, a, b */
    CCVM_OP_DIV,          /* dst, a, b */
    CCVM_OP_NEG,          /* dst, a */
    CCVM_OP_ABS,          /* dst, a */
    CCVM_OP_MIN,          /* dst, a, b */
    CCVM_OP_MAX,          /* dst, a, b */
    CCVM_OP_CLAMP,        /* dst, a=in, b=lo, c=hi */
    CCVM_OP_SCALE,        /* dst, a=in, b=factor_const, c=offset_const */
    CCVM_OP_CMP_EQ,       /* dst, a, b */
    CCVM_OP_CMP_NE,
    CCVM_OP_CMP_LT,
    CCVM_OP_CMP_LE,
    CCVM_OP_CMP_GT,
    CCVM_OP_CMP_GE,
    CCVM_OP_AND,          /* dst, a, b */
    CCVM_OP_OR,
    CCVM_OP_XOR,
    CCVM_OP_NOT,          /* dst, a */
    CCVM_OP_MUX,          /* dst, a=cond, b=a_val, c=b_val */
    /* stateful: a=state_idx, b/c/d=slots/consts as noted */
    CCVM_OP_HYST,         /* dst, a=state_idx, b=in_slot, c=upper_const, d=lower_const (flags: bit0=polarity) */
    CCVM_OP_EDGE_RISE,    /* dst, a=state_idx, b=in_slot */
    CCVM_OP_EDGE_FALL,    /* dst, a=state_idx, b=in_slot */
    CCVM_OP_DELAY_ON,     /* dst, a=state_idx, b=in_slot, c=time_const */
    CCVM_OP_DELAY_OFF,    /* dst, a=state_idx, b=in_slot, c=time_const */
    CCVM_OP_SR_LATCH,     /* dst, a=state_idx, b=set_slot, c=reset_slot */
    CCVM_OP_TOGGLE,       /* dst, a=state_idx, b=trig_slot, c=set_slot, d=reset_slot */
    CCVM_OP_PULSE,        /* dst, a=state_idx, b=trig_slot, c=params_const (count,time_on,time_off,flags packed index) */
    CCVM_OP_FLASH,        /* dst, a=state_idx, b=enable_slot, c=params_const */
    CCVM_OP_CHANGED,      /* dst, a=state_idx, b=in_slot, c=params_const */
    CCVM_OP_TABLE1D,      /* dst, a=in_slot, b=table_idx */
    CCVM_OP_TABLE2D,      /* dst, a=x_slot, b=y_slot, c=table_idx */
    CCVM_OP_ADD_I32,      /* dst, a, b (int32) */
    CCVM_OP_SUB_I32,      /* dst, a, b (int32) */
    CCVM_OP_MUL_I32,      /* dst, a, b (int32) */
    CCVM_OP_CMP_LT_I32,   /* dst, a, b (int32) */
    CCVM_OP_CMP_EQ_I32,   /* dst, a, b (int32) */
    CCVM_OP_I32_TO_F32,   /* dst, a */
    CCVM_OP_F32_TO_I32,   /* dst, a */
    CCVM_OP_MOD,          /* dst, a, b (fmodf) */
    CCVM_OP_DIV_I32,      /* dst, a, b */
    CCVM_OP_MOD_I32,      /* dst, a, b */
    CCVM_OP_SHL,          /* dst, a, b */
    CCVM_OP_SHR,          /* dst, a, b */
    CCVM_OP_BIT_AND,      /* dst, a, b */
    CCVM_OP_BIT_OR,       /* dst, a, b */
    CCVM_OP_BIT_XOR,      /* dst, a, b */
    CCVM_OP_BIT_NOT,      /* dst, a */
    CCVM_OP_CLAMP_I32,    /* dst, a, b(lo), c(hi) */
    CCVM_OP_IN_RANGE,     /* dst, a, b(lo), c(hi) -> bool */
    CCVM_OP_SLEW,         /* dst, state_idx, in_slot, rate_up_const, rate_down_const (per ms) */
    CCVM_OP_MIN_HOLD,     /* dst, state_idx, in_slot, reset_slot */
    CCVM_OP_MAX_HOLD,     /* dst, state_idx, in_slot, reset_slot */
    CCVM_OP_COUNTER,      /* dst, state_idx, inc_slot, dec_slot, reset_slot (i32 state) */
    CCVM_OP_TIMER_MS,     /* dst, state_idx (2 words), run_slot, reset_slot (accumulates dt_ms) */
    CCVM_OP_LPF_1P,       /* dst, state_idx, in_slot, alpha_const */
    CCVM_OP_COUNT
} ccvm_op_t;

typedef struct {
    uint16_t op;
    uint16_t dst;
    uint16_t a;
    uint16_t b;
    uint16_t c;   /* extra operand */
    uint16_t flags;
} ccvm_instr_t; /* 12 bytes */

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint16_t instr_count;
    uint16_t slot_count;
    uint16_t state_words;
    uint16_t const_count;
    uint16_t input_count;
    uint16_t output_count;
    uint16_t table_count;
    uint16_t reserved;
} ccvm_header_t;

/* I/O descriptor in blob (self-describing input/output) */
typedef struct {
    uint32_t id;      /* agreed-upon channel/function I/O id (or name hash) */
    uint16_t slot;    /* internal slot index */
    uint16_t type;    /* CCVM_TYPE_* */
} ccvm_io_desc_t;

/* Table descriptor in blob */
typedef struct {
    uint16_t kind;      /* 1=1D, 2=2D */
    uint16_t x_count;
    uint16_t y_count;   /* 1 for 1D */
    uint16_t z_offset;  /* index into table data floats (relative to table data start) */
    uint16_t x_offset;
    uint16_t y_offset;
} ccvm_table_desc_t;

#endif /* CCVM_BYTECODE_H */
