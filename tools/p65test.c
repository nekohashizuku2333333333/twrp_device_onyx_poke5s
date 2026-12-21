typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
#define SYS_nanosleep 101
static long sc6(long n,long a,long b,long c,long d,long e,long f){register long x8 __asm__("x8")=n;register long x0 __asm__("x0")=a;register long x1 __asm__("x1")=b;register long x2 __asm__("x2")=c;register long x3 __asm__("x3")=d;register long x4 __asm__("x4")=e;register long x5 __asm__("x5")=f;__asm__ volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5):"memory");return x0;}
static long sc3(long n,long a,long b,long c){return sc6(n,a,b,c,0,0,0);}
static long sc1(long n,long a){return sc6(n,a,0,0,0,0,0);}
static u64 sl(const char*s){u64 n=0;while(s[n])n++;return n;}
static void o(const char*s){sc3(SYS_write,1,(long)s,(long)sl(s));}
static void od(i64 v){char b[24];int i=24;int g=v<0;if(!v)b[--i]='0';if(g)v=-v;while(v>0)b[--i]=(char)('0'+v%10),v/=10;if(g)b[--i]='-';sc3(SYS_write,1,(long)(b+i),(long)(24-i));}
#define OBJPROPS 0xc02064b9
#define GETPROP 0xc08064aa
struct objprops { u64 props_ptr, values_ptr; u32 count_props, obj_id, obj_type; };
struct getprop { u64 values_ptr, enum_blob_ptr; u32 prop_id, flags; char name[32]; u32 count_values, count_enum_blobs; };
static int fd;
static u32 pp(u32 id,u32 type,const char*w){u32 ids[160];u64 vals[160];struct objprops op;op.props_ptr=(u64)ids;op.values_ptr=(u64)vals;op.count_props=160;op.obj_id=id;op.obj_type=type;if(sc3(SYS_ioctl,fd,OBJPROPS,(long)&op)<0)return 0;for(u32 i=0;i<op.count_props&&i<160;i++){struct getprop g;for(unsigned k=0;k<sizeof(g);k++)((unsigned char*)&g)[k]=0;g.prop_id=ids[i];if(sc3(SYS_ioctl,fd,GETPROP,(long)&g)<0)continue;const char*a=g.name,*b=w;while(*a&&*a==*b){a++;b++;}if(!*a&&!*b)return ids[i];}return 0;}
#define ATOMIC 0xc03864c0
struct atomic { u64 objs_ptr, counts_ptr, props_ptr, values_ptr; u32 count_objs, flags, pad; };
__attribute__((used,noinline)) void real_main(int argc,char**argv){
  u32 plane=65, fbid=0, crtc=112, conn=46;
  if(argc>1) plane=0,plane=0; if(argc>1){plane=0;for(const char*p=argv[1];*p;p++)plane=plane*10+(*p-'0');}
  if(argc>2){fbid=0;for(const char*p=argv[2];*p;p++)fbid=fbid*10+(*p-'0');}
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("drm fail\n");sc1(SYS_exit,1);}
  u32 p_crtc=pp(plane,0xeeeeeeee,"CRTC_ID");
  u32 p_fb=pp(plane,0xeeeeeeee,"FB_ID");
  u32 pc_roi=pp(crtc,0xcccccccc,"sde_drm_roi_v1");
  u32 pn_roi=pp(conn,0xc0c0c0c0,"sde_drm_roi_v1");
  o("plane");od(plane);o(" crtc_prop=");od(p_crtc);o(" fb_prop=");od(p_fb);o(" crtc_roi=");od(pc_roi);o(" conn_roi=");od(pn_roi);o("\n");
  if(!p_crtc||!p_fb){o("no atomic props on plane\n");sc1(SYS_exit,2);}
  u32 objs[8],cnts[8],props[8];u64 vals[8];int n=0;
  objs[n]=plane;cnts[n]=2;props[n]=p_crtc;vals[n]=crtc;n++;
  objs[n]=plane;cnts[n]=1;props[n]=p_fb;vals[n]=fbid;n++;
  if(pc_roi){objs[n]=crtc;cnts[n]=1;props[n]=pc_roi;vals[n]=0;n++;}
  if(pn_roi){objs[n]=conn;cnts[n]=1;props[n]=pn_roi;vals[n]=0;n++;}
  struct atomic a;a.objs_ptr=(u64)objs;a.counts_ptr=(u64)cnts;a.props_ptr=(u64)props;a.values_ptr=(u64)vals;a.count_objs=n;a.flags=0x400;a.pad=0;
  long r=sc3(SYS_ioctl,fd,ATOMIC,(long)&a);
  o("atomic(plane");od(plane);o(" fb");od(fbid);o(")=");od(r);o("\n");
  long ts[2]={0,300000000};sc6(SYS_nanosleep,(long)ts,0,0,0,0,0);
  int ef=(int)sc3(SYS_openat,-100,(long)"/dev/ebc",2);
  i32 u[10];for(int j=0;j<10;j++)u[j]=0;u[2]=301;u[3]=769;u[4]=255;u[6]=600;
  o("700c=");od(sc3(SYS_ioctl,ef,0x700c,(long)u));o(" 701d=");od(sc3(SYS_ioctl,ef,0x701d,0));o(" 7010=");od(sc3(SYS_ioctl,ef,0x7010,0));o("\n");
  sc1(SYS_exit,0);
}
__attribute__((naked)) void _start(void){__asm__ volatile("ldr x0,[sp]\n""add x1,sp,#8\n""bl real_main\n""mov x0,#0\n""mov x8,#93\n""svc #0\n");}
