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
/* DRM atomic: drmModeAtomicAddProperty/Commit via ioctls
   DRM_IOCTL_MODE_ATOMIC = 0xc03864bc (struct drm_mode_atomic_req, 0x38) */
#define DRM_MODE_ATOMIC_TEST_ONLY 0x0100
#define DRM_MODE_ATOMIC_NONBLOCK  0x0200
#define DRM_MODE_ATOMIC_ALLOW_MODESET 0x0400
struct atomic_req { u64 objs_ptr, counts_ptr, props_ptr, values_ptr; u32 count_objs, flags; u32 pad; };
/* use libdrm-free approach: raw atomic ioctl with arrays */
static int fd;
static u32 objs[8]; u32 cnts[8]; u32 props[8]; u64 vals[8];
static long atomic_commit(u32 nobj, u32 flags){
  struct atomic_req r; r.objs_ptr=(u64)objs; r.counts_ptr=(u64)cnts; r.props_ptr=(u64)props; r.values_ptr=(u64)vals;
  r.count_objs=nobj; r.flags=flags; r.pad=0;
  return sc3(SYS_ioctl,fd,0xc03864bc,(long)&r);
}
void _start(void){
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  /* set client caps: ATOMIC=3, UNIVERSAL_PLANES=2 via DRM_IOCTL_SET_CLIENT_CAP 0x4010640d */
  struct { u32 cap, val; u32 pad; } cc; cc.cap=2; cc.val=1; cc.pad=0;
  sc3(SYS_ioctl,fd,0x4010640d,(long)&cc);
  cc.cap=3; sc3(SYS_ioctl,fd,0x4010640d,(long)&cc);
  o("caps set\n");
  /* Build a 144-byte update parms blob: l,t,w,h fixed point + mode etc */
  static u64 parms[18];
  for(int i=0;i<18;i++) parms[i]=0;
  parms[0]=(u64)0<<16; parms[1]=(u64)0<<16; parms[2]=(u64)301<<16; parms[3]=(u64)769<<16;
  parms[4]=255; parms[5]=0; parms[6]=1;  /* waveform_mode=255, upd_mode=0, marker=1 */
  /* plane 49 props: EPDC_UPDATE_PARMS_ADDR=63, EPDC_UPDATE_CNT=64 */
  objs[0]=49; cnts[0]=2; props[0]=63; vals[0]=(u64)parms; props[1]=64; vals[1]=1;
  long r=atomic_commit(1, DRM_MODE_ATOMIC_NONBLOCK|DRM_MODE_ATOMIC_ALLOW_MODESET);
  o("atomic plane49 EPDC upd -> ");od(r);o("\n");
  o("done\n");
  sc1(SYS_exit,0);
}
