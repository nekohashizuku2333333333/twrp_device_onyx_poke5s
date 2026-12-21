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
#define GETPROP 0xc01864b0
#define OBJPROPS 0xc02064b9
struct prop { u32 prop_id, flags; u64 prop_value; };
struct objprops { u64 props_ptr, values_ptr; u32 count_props, obj_id, obj_type; };
static int fd;
static void dump(u32 objid,u32 type,const char*label){
  u32 ids[96]; u64 vals[96];
  struct objprops op; op.props_ptr=(u64)ids; op.values_ptr=(u64)vals; op.count_props=96; op.obj_id=objid; op.obj_type=type;
  long r=sc3(SYS_ioctl,fd,OBJPROPS,(long)&op);
  o(label);o(" obj=");od(objid);o(" r=");od(r);o(" n=");od(op.count_props);o("\n");
  if(r<0)return;
  char name[32];
  for(u32 i=0;i<op.count_props && i<96;i++){
    for(unsigned k=0;k<sizeof(name);k++) name[k]=0;
    struct { u32 prop_id; u32 flags; char *name; u32 count_enum_blobs, count_values; } pr;
    pr.prop_id=ids[i]; pr.name=name;
    if(sc3(SYS_ioctl,fd,GETPROP,(long)&pr)!=0) continue;
    const char*p=pr.name; u32 hash=0; while(*p)hash=hash*33+(u32)*p++;
    if(hash==0) continue;
    o("   ");od(ids[i]);o(" ");o(name);o("=");od((i64)vals[i]);o("\n");
  }
}
void _start(void){
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  dump(49,0xeeeeeeee,"plane49");
  dump(65,0xeeeeeeee,"plane65");
  o("done\n");
  sc1(SYS_exit,0);
}
