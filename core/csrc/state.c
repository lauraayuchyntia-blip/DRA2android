#include "ps2rt.h"
u64 R[32],RH[32],HI,LO,HI1,LO1;u32 SA;float F[32],ACC;int FC;u32 FIr[32];u32 FCR31;u8*EE;u8 SPR[16384];volatile int irq_pending;
int ps2_call(u32 a){CALLX(a);return 0;}

/* host-side setjmp registry: guest jmp_buf address -> host jmp_buf */
static struct{u32 a;jmp_buf*j;}sjt[256];static int sjn;
void* sj_reg(u32 buf){int i;for(i=0;i<256;i++)if(sjt[i].j&&sjt[i].a==buf)return sjt[i].j;i=sjn++&255;if(!sjt[i].j)sjt[i].j=(jmp_buf*)malloc(sizeof(jmp_buf));sjt[i].a=buf;return sjt[i].j;}
void sj_long(u32 buf){int i;for(i=0;i<256;i++)if(sjt[i].j&&sjt[i].a==buf){_longjmp(*sjt[i].j,1);}}
