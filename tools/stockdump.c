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
#define RES 0xc04064a0
struct res { u64 fbs, crtcs, conns, encs; u32 cfb, ccrtc, cconn, cenc, minw, maxw, minh, maxh; };
#define GETCRTC 0xc06864a1
struct modeinfo { u32 clock; unsigned short hd,hs,he,ht,hskew, vd,vs,ve,vt,vscan; u32 vrefresh, flags, type; char name[32]; };
struct crtc { u64 set_conn; u32 cconn, crtc_id, fb_id, x, y, gamma_size, mode_valid; struct modeinfo mode; };
#define GETCONN 0xc05064a7
struct conn { u64 encs, modes, props, propvals; u32 cmodes, cprops, cenc, enc_id, conn_id, conn_type, conn_type_id, connection, mmw, mmh, subpix, pad; };
#define GETENC 0xc01464a6
struct enc { u32 enc_id, enc_type, crtc_id, possible_crtcs, possible_clones; };
#define GETPLANE 0xc02064b6
struct plane { u32 plane_id, crtc_id, fb_id, possible_crtcs, gamma_size, cfmt; u64 fmts; };
static int fd;
void _start(void){
  fd=(int)sc3(SYS_openat,-100,(long)"/dev/dri/card0",2);
  if(fd<0){o("open /dev/dri/card0 failed\n");sc1(SYS_exit,1);}
  struct res r; for(unsigned k=0;k<sizeof(r);k++)((unsigned char*)&r)[k]=0;
  if(sc3(SYS_ioctl,fd,RES,(long)&r)<0){o("GETRES failed\n");sc1(SYS_exit,1);}
  o("crtcs=");od(r.ccrtc);o(" conns=");od(r.cconn);o(" encs=");od(r.cenc);o(" fbs=");od(r.cfb);o("\n");
  u32 crtcs[32]; r.crtcs=(u64)crtcs; r.ccrtc=32;
  u32 conns[32]; r.conns=(u64)conns; r.cconn=32;
  u32 encs[32]; r.encs=(u64)encs; r.cenc=32;
  if(sc3(SYS_ioctl,fd,RES,(long)&r)<0){o("GETRES2 failed\n");sc1(SYS_exit,1);}
  u32 connset[8];
  for(u32 i=0;i<r.ccrtc&&i<32;i++){
    struct crtc c; for(unsigned k=0;k<sizeof(c);k++)((unsigned char*)&c)[k]=0;
    c.crtc_id=crtcs[i]; c.set_conn=(u64)connset; c.cconn=8;
    if(sc3(SYS_ioctl,fd,GETCRTC,(long)&c)<0){o("CRTC? ");od(crtcs[i]);o(" err\n");continue;}
    o("CRTC ");od(c.crtc_id);o(" fb=");od(c.fb_id);o(" modevalid=");od(c.mode_valid);
    if(c.mode_valid){o(" ");od(c.mode.hd);o("x");od(c.mode.vd);o(" clk=");od(c.mode.clock);o(" vref=");od(c.mode.vrefresh);o(" name=");o(c.mode.name);}
    o(" conns=");od(c.cconn);o(" [");for(u32 j=0;j<c.cconn&&j<8;j++){o(" ");od(connset[j]);}o(" ]\n");
  }
  for(u32 i=0;i<r.cenc&&i<32;i++){
    struct enc e; for(unsigned k=0;k<sizeof(e);k++)((unsigned char*)&e)[k]=0; e.enc_id=encs[i];
    if(sc3(SYS_ioctl,fd,GETENC,(long)&e)<0)continue;
    o("ENC ");od(e.enc_id);o(" type=");od(e.enc_type);o(" crtc=");od(e.crtc_id);o(" poss=");od(e.possible_crtcs);o("\n");
  }
  for(u32 i=0;i<r.cconn&&i<32;i++){
    struct conn c; for(unsigned k=0;k<sizeof(c);k++)((unsigned char*)&c)[k]=0; c.conn_id=conns[i];
    if(sc3(SYS_ioctl,fd,GETCONN,(long)&c)<0){o("CONN? err\n");continue;}
    o("CONN ");od(c.conn_id);o(" type=");od(c.conn_type);o("-");od(c.conn_type_id);o(" enc=");od(c.enc_id);
    o(" modes=");od(c.cmodes);o(" mm=");od(c.mmw);o("x");od(c.mmh);o(" state=");od(c.connection);o("\n");
  }
  for(u32 p=1;p<200;p++){
    struct plane pl; for(unsigned k=0;k<sizeof(pl);k++)((unsigned char*)&pl)[k]=0; pl.plane_id=p;
    if(sc3(SYS_ioctl,fd,GETPLANE,(long)&pl)<0)continue;
    o("PLANE ");od(pl.plane_id);o(" crtc=");od(pl.crtc_id);o(" fb=");od(pl.fb_id);o(" poss=");od(pl.possible_crtcs);o(" nfmt=");od(pl.cfmt);o("\n");
  }
  o("done\n");
  sc1(SYS_exit,0);
}
