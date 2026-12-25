#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <setjmp.h>
typedef uint8_t u8;typedef int8_t s8;typedef uint16_t u16;typedef int16_t s16;typedef uint32_t u32;typedef int32_t s32;typedef uint64_t u64;typedef int64_t s64;
extern u64 R[32],RH[32],HI,LO,HI1,LO1;extern u32 SA;extern float F[32],ACC;extern int FC;
extern u8*EE;extern u8 SPR[16384];
u32 hw_r(u32 a,int sz);void hw_w(u32 a,u64 v,int sz);void hw_w128(u32 a,u64 lo,u64 hi);
static inline u8*mp(u32 a){u32 p=a&0x1fffffff;if(p<0x2000000)return EE+p;if((a>>28)==7)return SPR+(a&0x3fff);return 0;}
#ifdef PS2_WATCH
extern u32 WLO,WHI; void watch_hit(u32 a,int sz,const char*fn);
#define WCHK(a_,sz) if((a_)>=WLO&&(a_)<WHI) watch_hit(a_,sz,__func__);
#else
#define WCHK(a_,sz)
#endif
#define LDX(T,a,sz) ({u32 a_=(a);WCHK(a_,sz) u8*p_=mp(a_);T v_;if(p_)memcpy(&v_,p_,sizeof v_);else v_=(T)hw_r(a_,sz);v_;})
#define LB(a) LDX(u8,a,1)
#define LH(a) LDX(u16,a,2)
#define LW(a) LDX(u32,a,4)
#define LD(a) ({u32 a2_=(a);WCHK(a2_,8)u8*p2_=mp(a2_);u64 v2_;if(p2_)memcpy(&v2_,p2_,8);else v2_=((u64)hw_r(a2_+4,4)<<32)|hw_r(a2_,4);v2_;})
#define STX(T,a,v,sz) do{u32 a_=(a);u8*p_=mp(a_);T v_=(T)(v);if(p_)memcpy(p_,&v_,sizeof v_);else hw_w(a_,v_,sz);}while(0)
#define SB(a,v) STX(u8,a,v,1)
#define SH(a,v) STX(u16,a,v,2)
#define SW(a,v) STX(u32,a,v,4)
#define SD(a,v) STX(u64,a,v,8)
static inline void LQ(u32 a,u64*lo,u64*hi){WCHK(a,16)u8*p=mp(a&~15u);if(p){memcpy(lo,p,8);memcpy(hi,p+8,8);}else{*lo=hw_r(a,4);*hi=0;}}
static inline void SQ(u32 a,u64 lo,u64 hi){u8*p=mp(a&~15u);if(p){memcpy(p,&lo,8);memcpy(p+8,&hi,8);}else hw_w128(a&~15u,lo,hi);}
static inline u64 LWL(u32 a,u64 old){u32 s=(a&3)*8,w=LW(a&~3u);u32 o=(u32)old;u32 m=0xffffffffu>>(32-s-8+8*0);(void)m;u32 r=(w<<(24-s))|(o&(0x00ffffffu>>s));return (s64)(s32)r;}
static inline u64 LWR(u32 a,u64 old){u32 s=(a&3)*8,w=LW(a&~3u);u32 o=(u32)old;u32 r=(w>>s)|(o&(s?0xffffffffu<<(32-s):0));return (s64)(s32)r;}
static inline void SWL(u32 a,u64 v){u32 s=(a&3)*8,w=LW(a&~3u);u32 m=0xffffffffu>>(24-s);w=(w&~m)|((u32)v>>(24-s));SW(a&~3u,w);}
static inline void SWR(u32 a,u64 v){u32 s=(a&3)*8,w=LW(a&~3u);u32 m=0xffffffffu<<s;w=(w&~m)|((u32)v<<s);SW(a&~3u,w);}
static inline u64 LDL(u32 a,u64 old){u32 s=(a&7)*8;u64 w=LD(a&~7u);return (w<<(56-s))|(old&(0x00ffffffffffffffull>>s));}
static inline u64 LDR(u32 a,u64 old){u32 s=(a&7)*8;u64 w=LD(a&~7u);return (w>>s)|(old&(s?0xffffffffffffffffull<<(64-s):0));}
static inline void SDL(u32 a,u64 v){u32 s=(a&7)*8;u64 w=LD(a&~7u);u64 m=0xffffffffffffffffull>>(56-s);w=(w&~m)|(v>>(56-s));SD(a&~7u,w);}
static inline void SDR(u32 a,u64 v){u32 s=(a&7)*8;u64 w=LD(a&~7u);u64 m=0xffffffffffffffffull<<s;w=(w&~m)|(v<<s);SD(a&~7u,w);}
static inline float LF(u32 a){u32 v=LW(a);float f;memcpy(&f,&v,4);return f;}
static inline void SF(u32 a,float f){u32 v;memcpy(&v,&f,4);SW(a,v);}
// FPU (R5900: no NaN/Inf, flush denormals; approximated)
static inline float fcl(float x){u32 v;memcpy(&v,&x,4);if((v&0x7f800000)==0)v&=0x80000000;else if((v&0x7f800000)==0x7f800000){v=(v&0x80000000)|0x7f7fffff;}memcpy(&x,&v,4);return x;}
#define FADD(a,b) fcl((a)+(b))
#define FSUB(a,b) fcl((a)-(b))
#define FMUL(a,b) fcl((a)*(b))
#define FDIV(a,b) fcl((b)==0?((a)<0?-3.4028235e38f:3.4028235e38f):(a)/(b))
#define FSQRT(a) fcl(sqrtf(fabsf(a)))
#define FRSQRT(a,b) fcl((b)==0?3.4028235e38f:(a)/sqrtf(fabsf(b)))
#define FMAX(a,b) ((a)>(b)?(a):(b))
#define FMIN(a,b) ((a)<(b)?(a):(b))
static inline u32 FCVTW(float f){if(f>=2147483648.f)return 0x7fffffff;if(f<=-2147483648.f)return 0x80000000u;return (u32)(s32)f;}
extern u32 FIr[32];extern u32 FCR31;
static inline u32 FIget(int i){u32 v;memcpy(&v,&F[i],4);return v;}
#define FI(i) FIget(i)
static inline void SETFI(int i,u32 v){memcpy(&F[i],&v,4);}
static inline u32 CFC1(int i){return i==31?FCR31:(i==0?0x2e00:0);}
static inline void CTC1(int i,u32 v){if(i==31)FCR31=v;}
// control / dispatch
extern void (*ftab[])(void);
void ps2_trap(u32 pc);void ps2_syscall(u32 pc);void ps2_dispatch(u32 target);void ps2_poll(void);
extern volatile int irq_pending;
#define TRAP(pc) ps2_trap(pc)
#define TRAPCOND(pc) ps2_trap(pc)
#define BREAK(pc) ps2_trap(pc)
#define SYSCALL(pc) ps2_syscall(pc)
#define POLL() do{if(__builtin_expect(irq_pending,0))ps2_poll();}while(0)
#ifdef PS2_WATCH
void ctrace(u32 t,int post);
#define CALLX(t) do{u32 t__=(t);ctrace(t__,0);if(t__>=0x100000&&t__<0x429380&&ftab[(t__-0x100000)>>2])ftab[(t__-0x100000)>>2]();else ps2_dispatch(t__);ctrace(t__,1);}while(0)
#else
#define CALLX(t) do{u32 t__=(t);if(t__>=0x100000&&t__<0x429380&&ftab[(t__-0x100000)>>2])ftab[(t__-0x100000)>>2]();else ps2_dispatch(t__);}while(0)
#endif
#define JUMPX(t) CALLX(t)
void mmi_op(u32 x,int rs,int rt,int rd,int sa,int fn);
#define MMI(x,rs,rt,rd,sa,fn) mmi_op(x,rs,rt,rd,sa,fn)
void cop2_op(u32 x);void lqc2(u32 a,int rt);void sqc2(u32 a,int rt);
#define COP2(x) cop2_op(x)
#define LQC2(a,rt) lqc2(a,rt)
#define SQC2(a,rt) sqc2(a,rt)
u32 mfc0(int r);void mtc0(int r,u32 v);
#define MFC0(r) mfc0(r)
#define MTC0(r,v) mtc0(r,v)
#define EI() ps2_ei(1)
#define DI() ps2_ei(0)
u32 cop0_epc(void);
int cop0_eret_err(void);
#define ERET() do{if(!cop0_eret_err())CALLX(cop0_epc());return;}while(0)
void ps2_ei(int on);
void ftab_init(void);

void* sj_reg(u32 buf);void sj_long(u32 buf);void f_3fdad0(void);
#define SETJMP_CALL() do{jmp_buf*jb_=(jmp_buf*)sj_reg((u32)R[4]);if(!_setjmp(*jb_)){f_3fdad0();}}while(0)
