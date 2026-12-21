typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
#define SYS_mmap 222
static long sc6(long n,long a,long b,long c,long d,long e,long f){register long x8 __asm__("x8")=n;register long x0 __asm__("x0")=a;register long x1 __asm__("x1")=b;register long x2 __asm__("x2")=c;register long x3 __asm__("x3")=d;register long x4 __asm__("x4")=e;register long x5 __asm__("x5")=f;__asm__ volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5):"memory");return x0;}
static long sc3(long n,long a,long b,long c){return sc6(n,a,b,c,0,0,0);}
static long sc1(long n,long a){return sc6(n,a,0,0,0,0,0);}
static u64 sl(const char*s){u64 n=0;while(s[n])n++;return n;}
static void o(const char*s){sc3(SYS_write,1,(long)s,(long)sl(s));}
static void od(i64 v){char b[24];int i=24;int g=v<0;if(!v)b[--i]='0';if(g)v=-v;while(v>0)b[--i]=(char)('0'+v%10),v/=10;if(g)b[--i]='-';sc3(SYS_write,1,(long)(b+i),(long)(24-i));}
#define GETFB 0xc01c64ad
struct getfb { u32 fb_id,width,height,pitch,bpp,depth,handle; };
#define MAPDUMB 0xc01064b3
struct mdumb { u32 handle,pad; u64 offset; };
/* plane 49 current fb comes from argv */
__attribute__((used,noinline)) void real_main(int argc,char**argv){
  u32 fbid=0;
  if(argc>1) for(const char*p=argv[1];*p;p++) fbid=fbid*10+(*p-'0');
  int fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  o("GETFB fbid=");od(fbid);o("\n");
  struct getfb g; for(unsigned k=0;k<sizeof(g);k++)((unsigned char*)&g)[k]=0; g.fb_id=fbid;
  long r=sc3(SYS_ioctl,fd,GETFB,(long)&g);
  o("  r=");od(r);
  if(r==0) { o(" w=");od(g.width);o(" h=");od(g.height);o(" pitch=");od(g.pitch);o(" bpp=");od(g.bpp);o(" handle=");od(g.handle); }
  o("\n");
  if(r<0){sc1(SYS_exit,1);}
  struct mdumb md; for(unsigned k=0;k<sizeof(md);k++)((unsigned char*)&md)[k]=0; md.handle=g.handle;
  r=sc3(SYS_ioctl,fd,MAPDUMB,(long)&md);
  o("MAPDUMB r=");od(r);o(" off=");od(md.offset);o("\n");
  if(r==0){
    u64 sz=(u64)g.pitch*g.height;
    long m=(long)sc6(SYS_mmap,0,(long)sz,3,1,fd,(long)md.offset);
    o("mmap=");od(m);o(" size=");od(sz);o("\n");
  }
  sc1(SYS_exit,0);
}
__attribute__((naked)) void _start(void){
  __asm__ volatile(
    "ldr x0, [sp]\n"
    "add x1, sp, #8\n"
    "bl real_main\n"
    "mov x0, #0\n"
    "mov x8, #93\n"
    "svc #0\n");
}
