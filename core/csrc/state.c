#include "ps2rt.h"
u64 R[32],RH[32],HI,LO,HI1,LO1;u32 SA;float F[32],ACC;int FC;u32 FIr[32];u32 FCR31;u8*EE;u8 SPR[16384];volatile int irq_pending;
int ps2_call(u32 a){CALLX(a);return 0;}
