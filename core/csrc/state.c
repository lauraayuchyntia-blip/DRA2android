#include "ps2rt.h"
u64 R[32],RH[32],HI,LO,HI1,LO1;u32 SA;float F[32],ACC;int FC;u32 FIr[32];u32 FCR31;u8*EE;u8 SPR[16384];volatile int irq_pending;
int ps2_call(u32 a){CALLX(a);return 0;}

/* host-side setjmp registry: guest jmp_buf address -> host jmp_buf */
static struct{u32 a;jmp_buf*j;}sjt[256];static int sjn;
void* sj_reg(u32 buf){int i;for(i=0;i<256;i++)if(sjt[i].j&&sjt[i].a==buf)return sjt[i].j;i=sjn++&255;if(!sjt[i].j)sjt[i].j=(jmp_buf*)malloc(sizeof(jmp_buf));sjt[i].a=buf;return sjt[i].j;}
void sj_long(u32 buf){int i;for(i=0;i<256;i++)if(sjt[i].j&&sjt[i].a==buf){_longjmp(*sjt[i].j,1);}}

#ifdef PS2_WATCH
u32 WLO=0x565f00,WHI=0x565f80; void watch_hit(u32 a,int sz,const char*fn){static u32 seen[512];static int n=0;u32 k=a*31+(u32)(size_t)fn;for(int i=0;i<n;i++)if(seen[i]==k)return;if(n<512)seen[n++]=k;fprintf(stderr,"[watch] read %x sz%d in %s\n",a,sz,fn);}
#endif

#ifdef PS2_WATCH
static unsigned hist[0xD0000];
void dump_hist(void){{unsigned a[]={0x395828,0x396f68,0x396988,0x3958a4,0x312ae4,0x31103c};for(int i=0;i<6;i++)fprintf(stderr,"[hist-sel] %x %u\n",a[i],hist[(a[i]-0x100000)>>2]);}for(int k=0;k<25;k++){unsigned best=0,bi=0;for(unsigned i=0;i<0xD0000;i++)if(hist[i]>best){best=hist[i];bi=i;}if(!best)break;fprintf(stderr,"[hist] %x %u\n",0x100000+bi*4,best);hist[bi]=0;}}
void ctrace(u32 t,int post){static u32 rb;if(t==0x3f2f18){if(!post)rb=(u32)R[6];else{static int m=0;if(m++<400&&(m%40==1)){fprintf(stderr,"[padread] ret=%llx buf=%x:",(unsigned long long)R[2],rb);for(int i=0;i<12;i++)fprintf(stderr," %02x",EE[(rb&0x1ffffff)+i]);fprintf(stderr,"\n");}}}{static long cnt;++cnt;if(cnt==3000000)dump_hist();if(cnt%2000000==0){unsigned a[]={0x395828,0x396f68,0x396988,0x312ae4,0x31103c,0x3e2da0};fprintf(stderr,"[hs] cnt=%ld",cnt);for(int i=0;i<6;i++)fprintf(stderr," %x:%u",a[i],hist[(a[i]-0x100000)>>2]);fprintf(stderr,"\n");}}if(!post&&t>=0x100000&&t<0x429380)hist[(t-0x100000)>>2]++;if(t==0x3f3080||t==0x3f3298||t==0x3f3858||t==0x3f33d0||t==0x3ed390||t==0x3f2f18){static int n=0;if(n<300){n++;if(t==0x3f3080&&post)fprintf(stderr,"[pad] h0 st=%02x rq=%02x ok=%02x fr0=%x fr1=%x h1 st=%02x\n",EE[0x565f70],EE[0x565f71],EE[0x565f72],*(u32*)(EE+0x565f58),*(u32*)(EE+0x565fd8),EE[0x565ff0]);fprintf(stderr,"[ct] %x %s a0=%llx a1=%llx a2=%llx a3=%llx v0=%llx\n",t,post?"ret":"call",(unsigned long long)R[4],(unsigned long long)R[5],(unsigned long long)R[6],(unsigned long long)R[7],(unsigned long long)R[2]);}}}
#endif
