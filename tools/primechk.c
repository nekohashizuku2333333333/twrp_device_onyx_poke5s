typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
static long sc6(long n,long a,long b,long c,long d,long e,long f){register long x8 __asm__("x8")=n;register long x0 __asm__("x0")=a;register long x1 __asm__("x1")=b;register long x2 __asm__("x2")=c;register long x3 __asm__("x3")=d;register long x4 __asm__("x4")=e;register long x5 __asm__("x5")=f;__asm__ volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5):"memory");return x0;}
static long sc3(long n,long a,long b,long c){return sc6(n,a,b,c,0,0,0);}
static long sc1(long n,long a){return sc6(n,a,0,0,0,0,0);}
static u64 sl(const char*s){u64 n=0;while(s[n])n++;return n;}
static void o(const char*s){sc3(SYS_write,1,(long)s,(long)sl(s));}
static void od(i64 v){char b[24];int i=24;int g=v<0;if(!v)b[--i]='0';if(g)v=-v;while(v>0)b[--i]=(char)('0'+v%10),v/=10;if(g)b[--i]='-';sc3(SYS_write,1,(long)(b+i),(long)(24-i));}
/* DRM_IOCTL_MODE_CREATE_DUMB 0xc01464b2 ; DRM_IOCTL_PRIME_HANDLE_TO_FD 0xc00c642d ; MAP_DUMB 0xc01064b3 */
struct dumb { u32 height,width,bpp,flags,handle,pitch; u64 size; };
struct prime { u32 handle, flags, fd; };
struct mapdumb { u32 handle, pad; u64 offset; };
void _start(void){
  int fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  struct dumb d; d.width=301; d.height=769; d.bpp=32; d.flags=0; d.handle=0; d.pitch=0; d.size=0;
  long r=sc3(SYS_ioctl,fd,0xc01464b2,(long)&d);
  o("create_dumb r=");od(r);o(" handle=");od((i32)d.handle);o(" pitch=");od((i32)d.pitch);o(" size=");od((i64)d.size);o("\n");
  if(r) sc1(SYS_exit,1);
  struct prime p; p.handle=d.handle; p.flags=0; p.fd=-1;
  r=sc3(SYS_ioctl,fd,0xc00c642d,(long)&p);
  o("prime_handle_to_fd r=");od(r);o(" dmabuf_fd=");od((i32)p.fd);o("\n");
  sc1(SYS_exit,0);
}
