typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
#define SYS_mmap 222
#define SYS_nanosleep 101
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
#define SETPLANE 0xc03064b8
struct setplane { u32 plane_id,crtc_id,fb_id,flags,crtc_x,crtc_y,crtc_w,crtc_h,src_x,src_y,src_w,src_h; };
__attribute__((used,noinline)) void real_main(int argc,char**argv){
  u32 fbid=0; int mode=0;
  if(argc>1) for(const char*p=argv[1];*p;p++) fbid=fbid*10+(*p-'0');
  if(argc>2) mode=(argv[2][0]=='w');
  int fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("drm fail\n");sc1(SYS_exit,1);}
  struct setplane sp; for(unsigned k=0;k<sizeof(sp);k++)((unsigned char*)&sp)[k]=0;
  sp.plane_id=49; sp.crtc_id=112; sp.fb_id=fbid;
  sp.crtc_w=301; sp.crtc_h=769; sp.src_w=301<<16; sp.src_h=769<<16;
  long r=sc3(SYS_ioctl,fd,SETPLANE,(long)&sp);
  o("SETPLANE(49,112,fb");od(fbid);o(")=");od(r);o("\n");
  struct getfb g; for(unsigned k=0;k<sizeof(g);k++)((unsigned char*)&g)[k]=0; g.fb_id=fbid;
  if(sc3(SYS_ioctl,fd,GETFB,(long)&g)==0){
    struct mdumb md; for(unsigned k=0;k<sizeof(md);k++)((unsigned char*)&md)[k]=0; md.handle=g.handle;
    if(sc3(SYS_ioctl,fd,MAPDUMB,(long)&md)==0){
      u64 sz=(u64)g.pitch*g.height;
      long m=(long)sc6(SYS_mmap,0,(long)sz,3,1,fd,(long)md.offset);
      if(m>0){unsigned char*p=(unsigned char*)m;unsigned char v=mode?0xff:0x00;for(u64 i=0;i<sz;i++)p[i]=v;o("filled ");od(g.pitch*g.height);o("\n");}
    }
  }
  long ts[2]={0,300000000}; sc6(SYS_nanosleep,(long)ts,0,0,0,0,0);
  int ef=(int)sc3(SYS_openat,-100,(long)"/dev/ebc",2);
  i32 u[10]; for(int j=0;j<10;j++)u[j]=0; u[2]=301;u[3]=769;u[4]=255;u[6]=500;
  o("700c=");od(sc3(SYS_ioctl,ef,0x700c,(long)u));
  o(" 701d=");od(sc3(SYS_ioctl,ef,0x701d,0));
  o(" 7010=");od(sc3(SYS_ioctl,ef,0x7010,0));o("\n");
  sc1(SYS_exit,0);
}
__attribute__((naked)) void _start(void){__asm__ volatile("ldr x0,[sp]\n""add x1,sp,#8\n""bl real_main\n""mov x0,#0\n""mov x8,#93\n""svc #0\n");}
