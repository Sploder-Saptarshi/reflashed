#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <stdint.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
typedef struct { void*pdata,*ndata; } NPP_t;
typedef struct { void*window; int32_t x,y; uint32_t w,h; uint16_t ct,cl,cb,cr; void*ws; int type; } NPWindow;
typedef struct { uint32_t type; Display*display; Visual*visual; Colormap cmap; unsigned depth; } WSI;
typedef struct { void*pdata,*ndata; const char*url; uint32_t end,lastmod; void*notify; const char*headers; } NPStream;
static void *V(const char*n){fprintf(stderr,"NPN unimplemented ref\n");return 0;}
static void* g_h(void*h,const char*n){void*p=dlsym(h,n);if(!p){fprintf(stderr,"nosym %s\n",n);exit(1);}return p;}
static int log_n; 
#define NPNF(name) static long name(long a,long b,long c,long d){fprintf(stderr,"NPN %s\n",#name);return 0;}
static long n_getvalue(void*npp,int var0,void*p){int var=var0&0xffffff;fprintf(stderr,"NPN getvalue %d\n",var);
 if(var==17)*(int*)p=1; else if(var==14)*(int*)p=1; else if(var==13)*(int*)p=2; else return 1; return 0;}
static void* n_mem(unsigned s){return calloc(1,s);} static void n_free(void*p){free(p);}
static const char* n_ua(void*p){return "Mozilla/5.0 (X11; Linux i686)";}
static long z(){return 0;}
static void* n_gsi(const char*s){return strdup(s);}
int main(int argc,char**argv){
 void*h=dlopen("/home/user/work/fp32/npapi/libflashplayer.so",RTLD_NOW|RTLD_GLOBAL); if(!h){fprintf(stderr,"%s\n",dlerror());return 1;}
 void*gtk=dlopen("libgtk-x11-2.0.so.0",RTLD_NOW|RTLD_GLOBAL);
 int ac=1;char*av[]={"h",0};char**avp=av; ((int(*)(int*,char***))g_h(gtk,"gtk_init_check"))(&ac,&avp);
 uint8_t NS[512]={0}; void**f=(void**)(NS+4); *(uint16_t*)NS=sizeof NS; *(uint16_t*)(NS+2)=0x1b;
 for(int i=0;i<60;i++)f[i]=z;
 f[7]=n_ua; f[8]=n_mem; f[9]=n_free; f[16]=n_getvalue; f[21]=n_gsi;
 uint8_t PF[256]={0}; *(uint16_t*)PF=4+14*4;
 long(*init)(void*,void*)=g_h(h,"NP_Initialize"); fprintf(stderr,"init=%ld\n",init(NS,PF));
 void**pf=(void**)(PF+4);
 NPP_t npp={0,0}; char*an[]={"src","width","height","wmode"},*av2[]={argv[1],"320","240",getenv("WM")?getenv("WM"):"transparent"};
 long r=((long(*)(char*,void*,int,int,char**,char**,void*))pf[0])("application/x-shockwave-flash",&npp,1,4,an,av2,0);fprintf(stderr,"new=%ld\n",r);
 Display*d=((Display*(*)(void*))g_h(gtk,"gdk_x11_display_get_xdisplay"))(((void*(*)(void))g_h(gtk,"gdk_display_get_default"))()); Window rw=DefaultRootWindow(d); int scr=DefaultScreen(d);
 Window w=XCreateSimpleWindow(d,rw,0,0,320,240,0,0,0); XMapWindow(d,w); XSync(d,0);
 WSI ws={0,d,DefaultVisual(d,scr),DefaultColormap(d,scr),DefaultDepth(d,scr)};
 NPWindow win={(void*)w,0,0,320,240,0,0,240,320,&ws,2};
 r=((long(*)(void*,void*))pf[2])(&npp,&win);fprintf(stderr,"setwin=%ld\n",r);
 FILE*fp=fopen(argv[1],"rb");static char buf[1<<20];int n=fread(buf,1,sizeof buf,fp);
 NPStream s={0,0,"file:///x.swf",n,0,0,0}; uint16_t st=1;
 r=((long(*)(void*,const char*,void*,int,uint16_t*))pf[3])(&npp,"application/x-shockwave-flash",&s,0,&st); /*unused arg order below*/
 fprintf(stderr,"newstream=%ld\n",r);
 int off=0; while(off<n){int c=n-off>16384?16384:n-off; long k=((long(*)(void*,void*,int,int,void*))pf[7])(&npp,&s,off,c,buf+off); if(k<=0)break; off+=k;}
 ((long(*)(void*,void*,int))pf[4])(&npp,&s,0);
 void*gl=dlopen("libglib-2.0.so.0",RTLD_NOW); void*iter=g_h(gl,"g_main_context_iteration");
 for(int i=0;i<(getenv("NITER")?atoi(getenv("NITER")):1000);i++){ ((int(*)(void*,int))iter)(0,0);
  if(i%5==0){XEvent e;memset(&e,0,sizeof e);e.type=GraphicsExpose;e.xgraphicsexpose.display=d;e.xgraphicsexpose.drawable=w;e.xgraphicsexpose.width=320;e.xgraphicsexpose.height=240;
   ((short(*)(void*,void*))pf[9])(&npp,&e);}
  { /* EVS="iter:type:detail:state,..." injects XEvents (type 2/3 key press/release: detail=keycode; 4/5 button: detail=button at 5,5; 6 motion) */
   static char evs[256]; static int init; if(!init){init=1; if(getenv("EVS")) strncpy(evs,getenv("EVS"),255);}
   char*q=evs; while(q&&*q){int it,t,dt,stt; if(sscanf(q,"%d:%d:%d:%d",&it,&t,&dt,&stt)==4&&it/10==i){XEvent e;memset(&e,0,sizeof e);e.xkey.type=t;e.xkey.display=d;e.xkey.window=w;e.xkey.root=rw;
     e.xkey.x=e.xkey.x_root=5;e.xkey.y=e.xkey.y_root=5;e.xkey.state=stt;e.xkey.time=i*10;e.xkey.same_screen=1; if(t==2||t==3)e.xkey.keycode=dt; else if(t==4||t==5)e.xbutton.button=dt;
     long rr=((short(*)(void*,void*))pf[9])(&npp,&e); fprintf(stderr,"[ev] iter %d type %d detail %d -> %ld\n",i,t,dt,rr);} q=strchr(q,','); if(q)q++;}
  }
  usleep(10000);}
 fprintf(stderr,"loop done\n");
 if(argc>2){XImage*im=XGetImage(d,w,0,0,320,240,AllPlanes,ZPixmap);FILE*o=fopen(argv[2],"wb");fprintf(o,"P6\n320 240\n255\n");
  for(int y=0;y<240;y++)for(int x=0;x<320;x++){unsigned long p=XGetPixel(im,x,y);fputc((p>>16)&255,o);fputc((p>>8)&255,o);fputc(p&255,o);}fclose(o);}
 return 0;}
