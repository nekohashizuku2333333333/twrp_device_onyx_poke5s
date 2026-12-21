typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
static long sc6(long n,long a,long b,long c,long d,long e,long f){register long x8 __asm__("x8")=n;register long x0 __asm__("x0")=a;register long x1 __asm__("x1")=b;register long x2 __asm__("x2")=c;register long x3 __asm__("x3")=d;register long x4 __asm__("x4")=e;register long x5 __asm__("x5")=f;__asm__ volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5):"memory");return x0;}
static long sc3(long n,long a,long b,long c){return sc6(n,a,b,c,0,0,0);}
static long sc1(long n,long a){return sc6(n,a,0,0,0,0,0);}
static u64 sl(const char*s){u64 n=0;while(s[n])n++;;return n;}
static void o(const char*s){sc3(SYS_write,1,(long)s,(long)sl(s));}
static void od(i64 v){char b[24];int i=24;int g=v<0;if(!v)b[--i]='0';if(g)v=-v;while(v>0)b[--i]=(char)('0'+v%10),v/=10;if(g)b[--i]='-';sc3(SYS_write,1,(long)(b+i),(long)(24-i));}
/* GETFB2 = 0xc06464ce ; GETPLANE 0xc01864b6 ; PRIME_HANDLE_TO_FD 0xc00c642d */
struct getfb2 { u32 fb_id,w,h,pixfmt,flags; u32 handles[4],pitches[4],offsets[4]; u64 modifier[4]; };
struct plane { u32 plane_id,crtc_id,fb_id,possible_crtcs,gamma_size,count_fmt,fmt_ptr; };
struct prime { u32 handle, flags, fd; };
void _start(void){
  int fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  for(u32 id=45; id<=80; id++){
    struct plane p; for(unsigned i=0;i<sizeof(p);i++)((unsigned char*)&p)[i]=0;
    p.plane_id=id;
    if(sc3(SYS_ioctl,fd,0xc01864b6,(long)&p)==0 && p.crtc_id!=0){
      o("plane ");od(id);o(" crtc=");od(p.crtc_id);o(" fb=");od(p.fb_id);o("\n");
      struct getfb2 g; for(unsigned i=0;i<sizeof(g);i++)((unsigned char*)&g)[i]=0;
      g.fb_id=p.fb_id;
      long r=sc3(SYS_ioctl,fd,0xc06464ce,(long)&g);
      o("  GETFB2 r=");od(r);o(" w=");od((i32)g.w);o(" h=");od((i32)g.h);o(" pitch=");od((i32)g.pitches[0]);o(" handle=");od((i32)g.handles[0]);o("\n");
      if(r==0 && g.handles[0]){
        struct prime pr; pr.handle=g.handles[0]; pr.flags=0; pr.fd=-1;
        long q=sc3(SYS_ioctl,fd,0xc00c642d,(long)&pr);
        o("  PRIME -> r=");od(q);o(" fd=");od((i32)pr.fd);o("\n");
      }
    }
  }
  sc1(SYS_exit,0);
}
