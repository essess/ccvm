#ifndef CCVM_TYPED_H
#define CCVM_TYPED_H

#include "ccvm_build.h"

/* Minimal typed builder layer over the fixed-point / integer VM.
 * Types: FX (Q16.16), I32, U32, BOOL. Mixed numeric operands promote to FX.
 */
typedef enum {
    CCVM_TY_FX   = CCVM_TYPE_FX,
    CCVM_TY_I32  = CCVM_TYPE_I32,
    CCVM_TY_U32  = CCVM_TYPE_U32,
    CCVM_TY_BOOL = CCVM_TYPE_BOOL,
} ccvm_type_t;

typedef struct { ccvm_ref_t ref; ccvm_type_t type; } ccvm_typed_ref_t;

static inline ccvm_typed_ref_t ccvm_typed(ccvm_ref_t ref, ccvm_type_t type) {
    ccvm_typed_ref_t t; t.ref = ref; t.type = type; return t;
}

static inline ccvm_typed_ref_t ccvm_typed_input(ccvm_builder_t *b, uint32_t io_id, ccvm_type_t type) {
    return ccvm_typed(ccvm_build_input(b, io_id, (uint16_t)type), type);
}
static inline ccvm_typed_ref_t ccvm_typed_const_fx(ccvm_builder_t *b, ccvm_fx_t v) {
    return ccvm_typed(ccvm_build_const_fx(b, v), CCVM_TY_FX);
}
static inline ccvm_typed_ref_t ccvm_typed_const_i32(ccvm_builder_t *b, int32_t v) {
    return ccvm_typed(ccvm_build_const_i32(b, v), CCVM_TY_I32);
}
static inline ccvm_typed_ref_t ccvm_typed_const_u32(ccvm_builder_t *b, uint32_t v) {
    return ccvm_typed(ccvm_build_const_u32(b, v), CCVM_TY_U32);
}

static inline ccvm_typed_ref_t ccvm_typed_i32_to_fx(ccvm_builder_t *b, ccvm_typed_ref_t a) {
    if (a.type == CCVM_TY_FX) return a;
    if (a.type != CCVM_TY_I32) return ccvm_typed(CCVM_REF_NONE, CCVM_TY_FX);
    return ccvm_typed(ccvm_build_op1(b, CCVM_OP_I32_TO_FX, a.ref), CCVM_TY_FX);
}
static inline ccvm_typed_ref_t ccvm_typed_fx_to_i32(ccvm_builder_t *b, ccvm_typed_ref_t a) {
    if (a.type == CCVM_TY_I32) return a;
    if (a.type != CCVM_TY_FX) return ccvm_typed(CCVM_REF_NONE, CCVM_TY_I32);
    return ccvm_typed(ccvm_build_op1(b, CCVM_OP_FX_TO_I32, a.ref), CCVM_TY_I32);
}
static inline ccvm_typed_ref_t ccvm_typed_cast(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_type_t to) {
    if (a.type == to) return a;
    if (a.type == CCVM_TY_I32 && to == CCVM_TY_FX) return ccvm_typed_i32_to_fx(b, a);
    if (a.type == CCVM_TY_FX && to == CCVM_TY_I32) return ccvm_typed_fx_to_i32(b, a);
    return ccvm_typed(CCVM_REF_NONE, to);
}

static inline ccvm_typed_ref_t ccvm_typed_add(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) {
        if ((a.type == CCVM_TY_FX && (c.type == CCVM_TY_I32 || c.type == CCVM_TY_U32)) ||
            (c.type == CCVM_TY_FX && (a.type == CCVM_TY_I32 || a.type == CCVM_TY_U32))) {
            a = ccvm_typed_cast(b, a, CCVM_TY_FX); c = ccvm_typed_cast(b, c, CCVM_TY_FX);
        } else if (a.type == CCVM_TY_I32 && c.type == CCVM_TY_U32) {
            a = ccvm_typed_cast(b, a, CCVM_TY_FX); c = ccvm_typed_cast(b, c, CCVM_TY_FX);
        } else if (a.type == CCVM_TY_U32 && c.type == CCVM_TY_I32) {
            a = ccvm_typed_cast(b, a, CCVM_TY_FX); c = ccvm_typed_cast(b, c, CCVM_TY_FX);
        } else {
            return ccvm_typed(CCVM_REF_NONE, CCVM_TY_FX);
        }
    }
    uint16_t op = (a.type == CCVM_TY_I32 || a.type == CCVM_TY_U32) ? CCVM_OP_ADD_I32 : CCVM_OP_ADD;
    return ccvm_typed(ccvm_build_op2(b, op, a.ref, c.ref), a.type);
}
static inline ccvm_typed_ref_t ccvm_typed_sub(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) return ccvm_typed(CCVM_REF_NONE, a.type);
    uint16_t op = (a.type == CCVM_TY_I32 || a.type == CCVM_TY_U32) ? CCVM_OP_SUB_I32 : CCVM_OP_SUB;
    return ccvm_typed(ccvm_build_op2(b, op, a.ref, c.ref), a.type);
}
static inline ccvm_typed_ref_t ccvm_typed_mul(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) return ccvm_typed(CCVM_REF_NONE, a.type);
    uint16_t op = (a.type == CCVM_TY_I32 || a.type == CCVM_TY_U32) ? CCVM_OP_MUL_I32 : CCVM_OP_MUL;
    return ccvm_typed(ccvm_build_op2(b, op, a.ref, c.ref), a.type);
}
static inline ccvm_typed_ref_t ccvm_typed_div(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) {
        if ((a.type == CCVM_TY_FX && (c.type == CCVM_TY_I32 || c.type == CCVM_TY_U32)) ||
            (c.type == CCVM_TY_FX && (a.type == CCVM_TY_I32 || a.type == CCVM_TY_U32))) {
            a = ccvm_typed_cast(b, a, CCVM_TY_FX); c = ccvm_typed_cast(b, c, CCVM_TY_FX);
        } else {
            return ccvm_typed(CCVM_REF_NONE, CCVM_TY_FX);
        }
    }
    if (a.type == CCVM_TY_I32) return ccvm_typed(ccvm_build_op2(b, CCVM_OP_DIV_I32, a.ref, c.ref), CCVM_TY_I32);
    if (a.type == CCVM_TY_U32) return ccvm_typed(ccvm_build_op2(b, CCVM_OP_DIV_U32, a.ref, c.ref), CCVM_TY_U32);
    return ccvm_typed(ccvm_build_op2(b, CCVM_OP_DIV, a.ref, c.ref), CCVM_TY_FX);
}

static inline ccvm_typed_ref_t ccvm_typed_gt(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) return ccvm_typed(CCVM_REF_NONE, CCVM_TY_BOOL);
    if (a.type == CCVM_TY_I32) return ccvm_typed(ccvm_build_op2(b, CCVM_OP_CMP_LT_I32, c.ref, a.ref), CCVM_TY_BOOL);
    if (a.type == CCVM_TY_U32) return ccvm_typed(ccvm_build_op2(b, CCVM_OP_CMP_LT_U32, c.ref, a.ref), CCVM_TY_BOOL);
    return ccvm_typed(ccvm_build_op2(b, CCVM_OP_CMP_GT, a.ref, c.ref), CCVM_TY_BOOL);
}
static inline ccvm_typed_ref_t ccvm_typed_lt(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) return ccvm_typed(CCVM_REF_NONE, CCVM_TY_BOOL);
    if (a.type == CCVM_TY_I32) return ccvm_typed(ccvm_build_op2(b, CCVM_OP_CMP_LT_I32, a.ref, c.ref), CCVM_TY_BOOL);
    if (a.type == CCVM_TY_U32) return ccvm_typed(ccvm_build_op2(b, CCVM_OP_CMP_LT_U32, a.ref, c.ref), CCVM_TY_BOOL);
    return ccvm_typed(ccvm_build_op2(b, CCVM_OP_CMP_LT, a.ref, c.ref), CCVM_TY_BOOL);
}
static inline ccvm_typed_ref_t ccvm_typed_eq(ccvm_builder_t *b, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (a.type != c.type) return ccvm_typed(CCVM_REF_NONE, CCVM_TY_BOOL);
    uint16_t op = (a.type == CCVM_TY_I32 || a.type == CCVM_TY_U32 || a.type == CCVM_TY_BOOL) ? CCVM_OP_CMP_EQ_I32 : CCVM_OP_CMP_EQ;
    return ccvm_typed(ccvm_build_op2(b, op, a.ref, c.ref), CCVM_TY_BOOL);
}

static inline ccvm_typed_ref_t ccvm_typed_select(ccvm_builder_t *b, ccvm_typed_ref_t cond, ccvm_typed_ref_t a, ccvm_typed_ref_t c) {
    if (cond.type != CCVM_TY_BOOL || a.type != c.type) return ccvm_typed(CCVM_REF_NONE, a.type);
    return ccvm_typed(ccvm_build_op3(b, CCVM_OP_MUX, cond.ref, a.ref, c.ref), a.type);
}

static inline void ccvm_typed_output(ccvm_builder_t *b, uint32_t io_id, ccvm_typed_ref_t v) {
    ccvm_build_output(b, io_id, (uint16_t)v.type, v.ref);
}

#endif /* CCVM_TYPED_H */
