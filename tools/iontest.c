typedef long i64; typedef int i32; typedef unsigned int u32; typedef unsigned long u64;
#define SYS_openat 56
#define SYS_ioctl 29
#define SYS_write 64
#define SYS_exit 93
#define SYS_mmap 222
static long sc6(long n,long a,long b,long c,long d,long e,long f){register long x8 __asm__("x8")=n;register long x0 __asm__("x0")=a;register long x1 __asm__("x1")=b;register long x2 __asm__("x2")=c;register long x3 __asm__("x3")=d;register long x4 __asm__("x4")=e;register long x5 __asm__("x5")=f;__asm__ volatile("svc 0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2),"r"(x3),"r"(x4),"r"(x5):"memory");return x0;}
static long sc3(long n,long a,long b,long c){return sc6(n,a,b,c,0,0,0);}
static long sc1(long n,long a){return sc6(n,a,0,0,0,0,0);}
static u64 sl(const char*s){u64 n=0;while(s[n])n++;return n;}
static void o(const char*s){sc3(SYS_write,1,(long)s,(long)sl(s));}
static void od(i64 v){char b[24];int i=24;int g=v<0;if(!v)b[--i]='0';if(g)v=-v;while(v>0)b[--i]=(char)('0'+v%10),v/=10;if(g)b[--i]='-';sc3(SYS_write,1,(long)(b+i),(long)(24-i));}
#define ION_IOC_ALLOC 0xc0184900
#define ION_A 0xc0184d03
#define ION_B 0xc0184d04
struct ion_alloc { u64 len; u32 heap_id_mask, flags, handle; };
struct ion_fd { u32 handle, fd; };
void _start(void){
  int ion=(int)sc3(SYS_openat,-100,(long)"/dev/ion",2);
  struct ion_alloc a; a.len=3104768; a.heap_id_mask=1u<<25; a.flags=0; a.handle=0;
  long r=sc3(SYS_ioctl,ion,ION_IOC_ALLOC,(long)&a);
  o("alloc r=");od(r);o(" handle=");od((i32)a.handle);o("\n");
  if(r){sc1(SYS_exit,1);}
  for(int which=0; which<2; which++){
    unsigned long cmd = which? ION_B : ION_A;
    struct ion_fd f; f.handle=a.handle; f.fd=-1;
    long q=sc3(SYS_ioctl,ion,cmd,(long)&f);
    o("cmd ");od(which?0x4d04:0x4d03);o(" -> ");od(q);o(" fd=");od((i32)f.fd);o("\n");
    if(q==0 && (i32)f.fd>=0){
      unsigned char*m=(unsigned char*)sc6(SYS_mmap,0,3104768,3,1,(long)f.fd,0);
      o("  mmap -> ");od((i64)m);o("\n");
      if((long)m>0){
        for(int i=0;i<16;i++) m[i]=(unsigned char)i;
        o("  wrote 16 bytes\n");
      }
      break;
    }
  }
  sc1(SYS_exit,0);
}
