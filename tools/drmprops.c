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
#define OBJPROPS 0xc02064b9
#define GETPROP  0xc08064aa
struct objprops { u64 props_ptr, values_ptr; u32 count_props, obj_id, obj_type; };
struct getprop { u64 values_ptr, enum_blob_ptr; u32 prop_id, flags; char name[32]; u32 count_values, count_enum_blobs; };
static int fd;
static void dump(u32 id,u32 type,const char*label){
  u32 ids[128]; u64 vals[128];
  struct objprops op; op.props_ptr=(u64)ids; op.values_ptr=(u64)vals; op.count_props=128; op.obj_id=id; op.obj_type=type;
  long r=sc3(SYS_ioctl,fd,OBJPROPS,(long)&op);
  o("== ");o(label);o(" obj=");od(id);o(" n=");od(op.count_props);o("\n");
  if(r<0)return;
  for(u32 i=0;i<op.count_props && i<128;i++){
    struct getprop gp; for(unsigned k=0;k<sizeof(gp);k++)((unsigned char*)&gp)[k]=0;
    gp.prop_id=ids[i];
    if(sc3(SYS_ioctl,fd,GETPROP,(long)&gp)<0)continue;
    o("  ");od(ids[i]);o(" ");o(gp.name);o(" flags=");od((i32)gp.flags);o(" val=");od((i64)vals[i]);o("\n");
  }
}
void _start(void){
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  dump(29,0xc0c0c0c0u,"CONN29");
  dump(46,0xc0c0c0c0u,"CONN46");
  dump(49,0xeeeeeeeeu,"PLANE49");
  dump(112,0xccccccccu,"CRTC112");
  sc1(SYS_exit,0);
}
