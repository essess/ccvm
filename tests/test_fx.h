#ifndef CCVM_TEST_FX_H
#define CCVM_TEST_FX_H
#include "ccvm_fx.h"
/* Convert thousandths to Q16.16 for test literals (integer math only). */
#define FX(n) ((ccvm_fx_t)(((int64_t)(n) * (int64_t)CCVM_FX_ONE) / 1000))
/* Host-side literal conversion for test code only. */
#define FXF(v) ((ccvm_fx_t)((int64_t)((v) * 65536.0)))
#endif
