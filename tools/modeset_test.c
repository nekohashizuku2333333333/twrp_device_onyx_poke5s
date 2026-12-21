typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
#define SYS_mmap 222
#define SYS_close 57
static long sc6(long n,long a,long b,long c,long d,long e,long f){register long x8 __asm__("x8")=n;register long x0 __asm__("x0")=a;register long x1 __asm__("x1")=b;register long x2 __asm__("x2")=c;register long x3 __asm__("x3")=d;register long x4 __asm__("x4")=e;register long x5 __asm__("x5")=f;__asm__ volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5):"memory");return x0;}
static long sc3(long n,long a,long b,long c){return sc6(n,a,b,c,0,0,0);}
static long sc1(long n,long a){return sc6(n,a,0,0,0,0,0);}
static u64 sl(const char*s){u64 n=0;while(s[n])n++;return n;}
static void o(const char*s){sc3(SYS_write,1,(long)s,(long)sl(s));}
static void od(i64 v){char b[24];int i=24;int g=v<0;if(!v)b[--i]='0';if(g)v=-v;while(v>0)b[--i]=(char)('0'+v%10),v/=10;if(g)b[--i]='-';sc3(SYS_write,1,(long)(b+i),(long)(24-i));}
#define GETCONN 0xc05064a7
struct conn { u64 encs, modes, props, propvals; u32 cmodes, cprops, cenc, enc_id, conn_id, conn_type, conn_type_id, connection, mmw, mmh, subpix, pad; };
struct modeinfo { u32 clock; unsigned short hd,hs,he,ht,hskew, vd,vs,ve,vt,vscan; u32 vrefresh, flags, type; char name[32]; };
#define CREATEDUMB 0xc02064b2
struct cdumb { u32 height,width,bpp,flags,handle,pitch; u64 size; };
#define MAPDUMB 0xc01064b3
struct mdumb { u32 handle,pad; u64 offset; };
#define ADDFB 0xc01c64ae
struct addfb { u32 fb_id,width,height,pitch,bpp,depth,handle; };
#define SETMASTER 0x0000641e
#define DROPMASTER 0x0000641f
#define SETCRTC 0xc06864a2
struct setcrtc { u64 set_conn; u32 cconn,crtc_id,fb_id,x,y,gamma_size,mode_valid; struct modeinfo mode; };
static int fd;
void _start(int argc, char**argv){
  int w=301,h=769,conn=46,crtc=112;
  if(argc>3){ w=0;h=0;
    for(const char*p=argv[1];*p;p++) w=w*10+(*p-'0');
    for(const char*p=argv[2];*p;p++) h=h*10+(*p-'0');
  }
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open failed\n");sc1(SYS_exit,1);}
  { long mr=sc3(SYS_ioctl,fd,SETMASTER,0); o("SETMASTER ");od(mr);o("\n"); if(mr<0){o("cannot become master\n");} }
  struct conn c; for(unsigned k=0;k<sizeof(c);k++)((unsigned char*)&c)[k]=0; c.conn_id=conn; c.cmodes=8;
  struct modeinfo modes[8]; c.modes=(u64)modes;
  long r=sc3(SYS_ioctl,fd,GETCONN,(long)&c);
  o("GETCONN ");od(r);o(" modes=");od(c.cmodes);o("\n");
  if(r<0||c.cmodes<1){o("no modes\n");sc1(SYS_exit,1);}
  for(u32 i=0;i<c.cmodes&&i<8;i++){o("  mode");od(i);o("=");od(modes[i].hd);o("x");od(modes[i].vd);o(" clk=");od(modes[i].clock);o("\n");}
  struct cdumb cd; for(unsigned k=0;k<sizeof(cd);k++)((unsigned char*)&cd)[k]=0;
  cd.width=modes[0].hd; cd.height=modes[0].vd; cd.bpp=32;
  r=sc3(SYS_ioctl,fd,CREATEDUMB,(long)&cd);
  o("CREATEDUMB ");od(r);o(" h=");od(cd.handle);o(" pitch=");od(cd.pitch);o(" size=");od(cd.size);o("\n");
  if(r<0){sc1(SYS_exit,1);}
  struct addfb af; for(unsigned k=0;k<sizeof(af);k++)((unsigned char*)&af)[k]=0;
  af.width=cd.width; af.height=cd.height; af.pitch=cd.pitch; af.bpp=32; af.depth=24; af.handle=cd.handle;
  r=sc3(SYS_ioctl,fd,ADDFB,(long)&af);
  o("ADDFB ");od(r);o(" fb=");od(af.fb_id);o("\n");
  if(r<0){sc1(SYS_exit,1);}
  struct mdumb md; for(unsigned k=0;k<sizeof(md);k++)((unsigned char*)&md)[k]=0; md.handle=cd.handle;
  r=sc3(SYS_ioctl,fd,MAPDUMB,(long)&md);
  o("MAPDUMB ");od(r);o(" off=");od(md.offset);o("\n");
  if(r==0){
    long m=(long)sc6(SYS_mmap,0,(long)cd.size,3,1,fd,(long)md.offset);
    o("mmap=");od(m);o("\n");
    if(m>0){ unsigned char*p=(unsigned char*)m; for(u64 i=0;i<cd.size;i++) p[i]=(i/cd.pitch%2)?0x00:0xff; }
  }
  u32 cs[1]={ (u32)conn };
  struct setcrtc sc; for(unsigned k=0;k<sizeof(sc);k++)((unsigned char*)&sc)[k]=0;
  sc.set_conn=(u64)cs; sc.cconn=1; sc.crtc_id=(u32)crtc; sc.fb_id=af.fb_id; sc.mode_valid=1; sc.mode=modes[0];
  r=sc3(SYS_ioctl,fd,SETCRTC,(long)&sc);
  o("SETCRTC ");od(r);o("\n");
  sc1(SYS_exit, r<0?1:0);
}
