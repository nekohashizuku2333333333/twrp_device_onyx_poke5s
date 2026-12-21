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
#define OBJPROPS 0xc02064b9
#define GETPROP 0xc08064aa
struct objprops { u64 props_ptr, values_ptr; u32 count_props, obj_id, obj_type; };
struct getprop { u64 values_ptr, enum_blob_ptr; u32 prop_id, flags; char name[32]; u32 count_values, count_enum_blobs; };
#define ATOMIC 0xc03864c0
struct atomic { u64 objs_ptr, counts_ptr, props_ptr, values_ptr; u32 count_objs, flags, pad; };
static int fd;
static u32 probe_prop(u32 objid,u32 type,const char*want){
  u32 ids[160]; u64 vals[160];
  struct objprops op; op.props_ptr=(u64)ids; op.values_ptr=(u64)vals; op.count_props=160; op.obj_id=objid; op.obj_type=type;
  if(sc3(SYS_ioctl,fd,OBJPROPS,(long)&op)<0) return 0;
  for(u32 i=0;i<op.count_props&&i<160;i++){
    struct getprop gp; for(unsigned k=0;k<sizeof(gp);k++)((unsigned char*)&gp)[k]=0; gp.prop_id=ids[i];
    if(sc3(SYS_ioctl,fd,GETPROP,(long)&gp)<0) continue;
    const char*a=gp.name,*b=want; while(*a&&*a==*b){a++;b++;}
    if(!*a&&!*b) return ids[i];
  }
  return 0;
}
__attribute__((used,noinline)) void real_main(int argc,char**argv){
  u32 wfb=0; int mode=0;
  if(argc>1) for(const char*p=argv[1];*p;p++) wfb=wfb*10+(*p-'0');
  if(argc>2) mode=(argv[2][0]=='w');
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("drm open fail\n");sc1(SYS_exit,1);}
  u32 p_crtc=probe_prop(49,0xeeeeeeee,"CRTC_ID");
  u32 p_fb=probe_prop(49,0xeeeeeeee,"FB_ID");
  u32 pc_crtc=probe_prop(112,0xcccccccc,"CRTC_ID");
  u32 pc_roi=probe_prop(112,0xcccccccc,"sde_drm_roi_v1");
  u32 pn_crtc=probe_prop(46,0xc0c0c0c0,"CRTC_ID");
  u32 pn_roi=probe_prop(46,0xc0c0c0c0,"sde_drm_roi_v1");
  o("plane49 crtc=");od(p_crtc);o(" fb=");od(p_fb);o(" | crtc112 crtc=");od(pc_crtc);o(" roi=");od(pc_roi);
  o(" | conn46 crtc=");od(pn_crtc);o(" roi=");od(pn_roi);o("\n");
  if(!p_crtc||!p_fb||!pc_roi||!pn_roi){o("missing props\n");sc1(SYS_exit,2);}
  u32 objs[6]; u32 cnts[6]; u32 props[6]; u64 vals[6]; int n=0;
  objs[n]=49; cnts[n]=2; props[n]=p_crtc; vals[n]=112; n++;
  objs[n]=49; cnts[n]=1; props[n]=p_fb; vals[n]=wfb; n++;
  objs[n]=112; cnts[n]=1; props[n]=pc_roi; vals[n]=0; n++;
  objs[n]=46; cnts[n]=1; props[n]=pn_roi; vals[n]=0; n++;
  struct atomic a; a.objs_ptr=(u64)objs; a.counts_ptr=(u64)cnts; a.props_ptr=(u64)props; a.values_ptr=(u64)vals; a.count_objs=n; a.flags=0x400; a.pad=0;
  long r=sc3(SYS_ioctl,fd,ATOMIC,(long)&a);
  o("atomic mode_set(plane49->fb");od(wfb);o(") = ");od(r);o("\n");
  if(r<0){sc1(SYS_exit,3);}
  struct getfb g; for(unsigned k=0;k<sizeof(g);k++)((unsigned char*)&g)[k]=0; g.fb_id=wfb;
  if(sc3(SYS_ioctl,fd,GETFB,(long)&g)<0){o("GETFB fail\n");sc1(SYS_exit,4);}
  struct mdumb md; for(unsigned k=0;k<sizeof(md);k++)((unsigned char*)&md)[k]=0; md.handle=g.handle;
  if(sc3(SYS_ioctl,fd,MAPDUMB,(long)&md)<0){o("MAP fail\n");sc1(SYS_exit,5);}
  u64 sz=(u64)g.pitch*g.height;
  long m=(long)sc6(SYS_mmap,0,(long)sz,3,1,fd,(long)md.offset);
  if(m<0){o("mmap fail\n");sc1(SYS_exit,6);}
  unsigned char*p=(unsigned char*)m; unsigned char v=mode?0xff:0x00;
  for(u64 i=0;i<sz;i++) p[i]=v;
  o("filled\n");
  int ef=(int)sc3(SYS_openat,-100,(long)"/dev/ebc",2);
  for(int k=0;k<4;k++){
    i32 u[10]; for(int j=0;j<10;j++)u[j]=0;
    u[2]=(i32)g.width; u[3]=(i32)g.height; u[4]=255; u[6]=400+k;
    long r1=sc3(SYS_ioctl,ef,0x700c,(long)u);
    long r2=sc3(SYS_ioctl,ef,0x701d,0);
    long r3=sc3(SYS_ioctl,ef,0x7010,0);
    if(k==0){o("700c=");od(r1);o(" 701d=");od(r2);o(" 7010=");od(r3);o("\n");}
    long ts[2]={0,400000000}; sc6(SYS_nanosleep,(long)ts,0,0,0,0,0);
  }
  sc1(SYS_exit,0);
}
__attribute__((naked)) void _start(void){
  __asm__ volatile("ldr x0,[sp]\n""add x1,sp,#8\n""bl real_main\n""mov x0,#0\n""mov x8,#93\n""svc #0\n");
}
