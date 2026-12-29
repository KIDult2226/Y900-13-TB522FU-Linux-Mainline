/*
 * y900_dap_helper.c - self-contained Bionic ARM64 helper for y900_dap_bridge.
 *
 * Loads the stock Android libswdapaidl.so Dap2Process with the flags used by
 * DapSwEffectContext (content processing on, license bit on), applies a DMS
 * parameter dump (pid count values...), then processes stereo F32LE 48 kHz
 * blocks of 512 frames on stdin/stdout.
 *
 * Runtime controls:
 * - fd 3 is a non-blocking control pipe; each 4-byte int is a signed Q4 dB
 *   pregain value forwarded to Dap2Process::setParam('preg'), which calls
 *   dap_cpdp_pregain_set (mirrors Android libdlbpreg/libdlbvolaidl).
 * - SIGHUP reloads the parameter file path in argv[1] live (profile switch).
 *   The handler is installed with sigaction() and no SA_RESTART so SIGHUP
 *   interrupts a blocked read(0,...) immediately even while idle.
 * - argv[5], if present, names a PID file read by y900-dolby-switch.
 *
 * Build (outside Y900, e.g. with Android NDK/AOSP clang + lld):
 *   clang --target=aarch64-linux-android35 -O2 -fPIE ... crtbegin_dynamic.o
 *   helper.o crtend_android.o -nostdlib -lc -ldl -lm builtins.a
 * The built ELF's PT_INTERP is patched to the absolute installed linker path
 * (/usr/lib/y900-dolby/bin/linker64) so it can run under the Arch userland.
 * The proprietary runtime libraries and linker are shipped only in the
 * private y900-local-pkgs build-inputs archive.
 */
typedef unsigned long size_t; typedef unsigned int u32; typedef unsigned long long u64;
extern void *dlopen(const char*,int); extern void *dlsym(void*,const char*); extern char *dlerror(void); extern int write(int,const void*,size_t); extern int read(int,void*,size_t); extern int open(const char*,int,...); extern int close(int); extern void *malloc(size_t); extern void *memset(void*,int,size_t);
extern int fcntl(int,int,...); extern int getpid(void); extern int unlink(const char*);
typedef struct { unsigned long __bits[1]; } y_sigset_t;
struct y_sigaction { int sa_flags; int __pad; union { void (*sa_handler)(int); void (*sa_sigaction)(int,void*,void*); } u; y_sigset_t sa_mask; void (*sa_restorer)(void); };
/* Must match Bionic LP64 bionic/libc/include/bits/signal_types.h. */
_Static_assert(sizeof(y_sigset_t)==8,"bionic sigset_t size");
_Static_assert(sizeof(struct y_sigaction)==32,"bionic sigaction size");
_Static_assert(__builtin_offsetof(struct y_sigaction,u)==8,"handler offset");
_Static_assert(__builtin_offsetof(struct y_sigaction,sa_mask)==16,"mask offset");
_Static_assert(__builtin_offsetof(struct y_sigaction,sa_restorer)==24,"restorer offset");
extern int sigaction(int,const struct y_sigaction*,struct y_sigaction*);
static int sl(const char*s){int n=0;while(s[n])n++;return n;}
static void li(const char*l,int v){char b[128];int n=0;while(*l)b[n++]=*l++;b[n++]='=';if(v<0){b[n++]='-';v=-v;}char t[16];int m=0;do{t[m++]='0'+v%10;v/=10;}while(v);while(m)b[n++]=t[--m];b[n++]='\n';write(2,b,n);}
typedef void (*cp_t)(void*,int,int,int,const char*); typedef int (*pi_t)(void*); typedef int (*cfg_t)(void*,int,int,int,int,int); typedef int (*pp_t)(void*,void*,void*); typedef void (*cb_t)(void*); typedef void (*bc_t)(void*,int,int,int); typedef int (*sp_t)(void*,int,const int*,int);
static volatile int reload_flag;
static void on_hup(int sig){(void)sig; reload_flag=1;}
static int load_params(const char*fn, void*dap, sp_t sp, int*fails){
 int fd=open(fn,0); if(fd<0){write(2,"params open fail\n",17);return -1;}
 static char buf[1<<20]; int n=0; for(;;){int r=read(fd,buf+n,(int)sizeof(buf)-1-n); if(r<=0)break; n+=r; if(n>=(int)sizeof(buf)-1)break;} close(fd); buf[n]=0;
 int ok=0,bad=0; int i=0;
 while(i<n){
  while(i<n && (buf[i]==' '||buf[i]=='\n'||buf[i]=='\r'||buf[i]=='\t'))i++;
  if(i>=n) break;
  if(buf[i]=='#'){while(i<n&&buf[i]!='\n')i++;continue;}
  int nums[4096]; int cnt=0;
  while(i<n && cnt<4096){
   while(i<n && (buf[i]==' '||buf[i]=='\t'))i++;
   if(i>=n || buf[i]=='\n'||buf[i]=='\r'){ i++; break; }
   int neg=0; if(buf[i]=='-'){neg=1;i++;}
   int v=0,any=0; while(i<n && buf[i]>='0'&&buf[i]<='9'){v=v*10+(buf[i++]-'0');any=1;}
   if(!any){while(i<n&&buf[i]!='\n')i++;break;}
   nums[cnt++]=neg?-v:v;
  }
  if(cnt>=2){
   int pid=nums[0], vc=nums[1]; if(vc<0)vc=0; if(vc>cnt-2) vc=cnt-2;
   int rc=sp(dap,pid,nums+2,vc);
   if(rc==0)ok++; else {bad++; if(bad<20){li("failpid",pid);li("failrc",rc);}}
  }
 }
 *fails=bad; return ok;
}
static void handle_reload(const char*pf, void*d, sp_t sp){
 if(!reload_flag)return;
 reload_flag=0; int rfails=0; int rok=load_params(pf,d,sp,&rfails);
 li("reload_ok",rok); li("reload_fail",rfails);
}
static void write_pidfile(const char*fn){
 if(!fn||!*fn)return;
 int fd=open(fn,577,0644); /* O_WRONLY|O_CREAT|O_TRUNC */
 if(fd<0)return;
 int v=getpid(); char t[16]; int m=0; do{t[m++]='0'+v%10;v/=10;}while(v);
 char b[18]; int n=0; while(m)b[n++]=t[--m]; b[n++]='\n'; write(fd,b,n); close(fd);
}
int main(int argc,char**argv){
 const char*pf=argc>1?argv[1]:"params.txt"; int flags1=argc>2?argv[2][0]-'0':1; int flags3=argc>3?argv[3][0]-'0':1; int override=argc>4?argv[4][0]-'0':0; const char*pidfile=argc>5?argv[5]:0;
 (void)override;
 struct y_sigaction sa; memset(&sa,0,sizeof(sa)); sa.sa_flags=0; /* no SA_RESTART: interrupt read(0) */ sa.u.sa_handler=on_hup; sigaction(1,&sa,0);
 fcntl(3, 4, 0x800); /* F_SETFL, O_NONBLOCK on control pipe */
 write_pidfile(pidfile);
 void*h=dlopen("libswdapaidl.so",2); if(!h){write(2,dlerror(),sl(dlerror()));return 1;}
 cp_t pc=dlsym(h,"_ZN5dolby11Dap2ProcessC1EbbbPKc"); pi_t pi=dlsym(h,"_ZN5dolby11Dap2Process4initEv"); cfg_t pcfg=dlsym(h,"_ZN5dolby11Dap2Process9configureEii14audio_format_t20audio_channel_mask_tS2_"); pp_t pp=dlsym(h,"_ZN5dolby11Dap2Process7processEPNS_14BufferProviderES2_"); cb_t bc=dlsym(h,"_ZN5dolby17DlbBufferProviderC1Ev"); bc_t bcfg=dlsym(h,"_ZN5dolby17DlbBufferProvider9configureEi14audio_format_t20audio_channel_mask_t"); sp_t sp=dlsym(h,"_ZN5dolby11Dap2Process8setParamEiPKii");
 if(!pc||!pi||!pcfg||!pp||!bc||!bcfg||!sp){write(2,"sym fail\n",9);return 2;}
 unsigned char*d=malloc(0x400);memset(d,0,0x400);pc(d,flags1,0,flags3,"Dap2Process");li("init",pi(d));li("cfg",pcfg(d,0,48000,5,3,3));
 int fails=0; int ok=load_params(pf,d,sp,&fails); li("apply_ok",ok); li("apply_fail",fails);
 if(ok<0) return 3;
 static float inbuf[512*2];
 unsigned char*in=malloc(0x80);memset(in,0,0x80);bc(in);bcfg(in,512,5,3);unsigned char*out=malloc(0x80);memset(out,0,0x80);bc(out);bcfg(out,512,5,3);
 u64 ib=*(u64*)(in+0x38), ob=*(u64*)(out+0x38);
 int have_pregain=0, last_pregain=0;
 for(;;){
  handle_reload(pf,d,sp);
  int need=512*2*4, got=0;
  while(got<need){
   int r=read(0,(char*)inbuf+got,need-got);
   if(r<0){
    if(reload_flag){ handle_reload(pf,d,sp); continue; }
    break;
   }
   if(r==0)break; got+=r;
  }
  if(got<=0)break;
  handle_reload(pf,d,sp);
  int pg;
  while(read(3,&pg,4)==4){ have_pregain=1; last_pregain=pg; }
  if(have_pregain){
   int rc=sp(d,0x67657270,&last_pregain,1); /* 'preg' -> dap_cpdp_pregain_set */
   if(rc) li("pregain_fail",rc);
   have_pregain=0;
  }
  int frames=got/(2*4); if(frames<=0)break;
  if(frames<512){for(int i=frames*2;i<512*2;i++)inbuf[i]=0;}
  for(int i=0;i<512*2;i++)((float*)ib)[i]=inbuf[i];
  memset((void*)ob,0,512*2*4);
  pp(d,in,out);
  write(1,(void*)ob,frames*2*4);
  if(frames<512)break;
 }
 if(pidfile) unlink(pidfile);
 return 0;
}
