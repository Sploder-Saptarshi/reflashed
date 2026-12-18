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
static long zz0(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 0 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz1(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 1 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz2(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 2 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz3(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 3 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz4(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 4 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz5(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 5 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz6(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 6 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz7(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 7 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz8(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 8 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz9(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 9 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz10(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 10 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz11(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 11 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz12(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 12 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz13(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 13 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz14(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 14 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz15(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 15 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz16(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 16 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz17(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 17 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz18(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 18 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz19(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 19 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz20(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 20 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz21(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 21 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz22(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 22 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz23(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 23 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz24(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 24 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz25(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 25 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz26(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 26 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz27(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 27 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz28(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 28 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz29(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 29 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz30(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 30 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz31(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 31 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz32(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 32 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz33(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 33 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz34(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 34 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz35(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 35 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz36(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 36 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz37(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 37 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz38(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 38 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz39(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 39 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz40(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 40 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz41(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 41 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz42(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 42 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz43(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 43 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz44(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 44 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz45(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 45 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz46(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 46 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz47(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 47 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz48(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 48 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz49(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 49 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz50(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 50 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz51(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 51 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz52(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 52 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz53(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 53 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz54(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 54 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz55(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 55 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz56(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 56 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz57(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 57 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz58(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 58 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static long zz59(long a,long b,long c,long d){if(getenv("NPNTRACE"))fprintf(stderr,"NPN slot 59 args %lx %lx %lx %lx\n",a,b,c,d);return 0;}
static char pend_url[8][512]; static void*pend_n[8]; static int npend;
static long n_geturlnotify(long a,long b,long c,long d){ if(getenv("NPNTRACE"))fprintf(stderr,"NPN geturlnotify %s\n",(char*)b); if(npend<8){strncpy(pend_url[npend],(char*)b,511);pend_n[npend++]=(void*)d;} return 0;}
static void*zzt[60]={zz0,zz1,zz2,zz3,zz4,zz5,zz6,zz7,zz8,zz9,zz10,zz11,zz12,zz13,zz14,zz15,zz16,zz17,zz18,zz19,zz20,zz21,zz22,zz23,zz24,zz25,zz26,zz27,zz28,zz29,zz30,zz31,zz32,zz33,zz34,zz35,zz36,zz37,zz38,zz39,zz40,zz41,zz42,zz43,zz44,zz45,zz46,zz47,zz48,zz49,zz50,zz51,zz52,zz53,zz54,zz55,zz56,zz57,zz58,zz59};
static void* n_gsi(const char*s){return strdup(s);}
int main(int argc,char**argv){
 void*h=dlopen("/home/user/work/fp32/npapi/libflashplayer.so",RTLD_NOW|RTLD_GLOBAL); if(!h){fprintf(stderr,"%s\n",dlerror());return 1;}
 void*gtk=dlopen("libgtk-x11-2.0.so.0",RTLD_NOW|RTLD_GLOBAL);
 int ac=1;char*av[]={"h",0};char**avp=av; ((int(*)(int*,char***))g_h(gtk,"gtk_init_check"))(&ac,&avp);
 uint8_t NS[512]={0}; void**f=(void**)(NS+4); *(uint16_t*)NS=sizeof NS; *(uint16_t*)(NS+2)=0x1b;
 for(int i=0;i<60;i++)f[i]=zzt[i]; f[14]=n_geturlnotify;
 f[7]=n_ua; f[8]=n_mem; f[9]=n_free; f[16]=n_getvalue; f[21]=n_gsi;
 uint8_t PF[256]={0}; *(uint16_t*)PF=4+14*4;
 long(*init)(void*,void*)=g_h(h,"NP_Initialize"); fprintf(stderr,"init=%ld\n",init(NS,PF));
 void**pf=(void**)(PF+4);
 NPP_t npp={0,0}; char*an[]={"src","width","height","wmode"},*av2[]={argv[1],"320","240",getenv("WM")?getenv("WM"):"transparent"};
 long r=((long(*)(char*,void*,int,int,char**,char**,void*))pf[0])("application/x-shockwave-flash",&npp,1,4,an,av2,0);fprintf(stderr,"new=%ld\n",r);
 Display*d=((Display*(*)(void*))g_h(gtk,"gdk_x11_display_get_xdisplay"))(((void*(*)(void))g_h(gtk,"gdk_display_get_default"))()); Window rw=DefaultRootWindow(d); int scr=DefaultScreen(d);
 Window w=XCreateSimpleWindow(d,rw,0,0,320,240,0,0,0); XMapWindow(d,w); XSync(d,0);
 if(getenv("WM")&&strcmp(getenv("WM"),"opaque")&&strcmp(getenv("WM"),"transparent")){ /* windowed modes: host a GtkSocket the plugin's GtkPlug embeds into (as Firefox does) */
  void*top=((void*(*)(int))g_h(gtk,"gtk_window_new"))(0); void*sock=((void*(*)(void))g_h(gtk,"gtk_socket_new"))();
  ((void(*)(void*,int,int))g_h(gtk,"gtk_widget_set_size_request"))(sock,320,240); ((void(*)(void*,void*))g_h(gtk,"gtk_container_add"))(top,sock);
  ((void(*)(void*,int,int))g_h(gtk,"gtk_window_move"))(top,0,0);
  ((void(*)(void*))g_h(gtk,"gtk_widget_show_all"))(top); ((void(*)(void*))g_h(gtk,"gtk_widget_realize"))(sock);
  w=((unsigned long(*)(void*))g_h(gtk,"gtk_socket_get_id"))(sock); fprintf(stderr,"socket xid=%lx\n",w);
  for(int k=0;k<50;k++){((int(*)(void*,int))g_h(dlopen("libglib-2.0.so.0",RTLD_NOW),"g_main_context_iteration"))(0,0);usleep(10000);} }
 WSI ws={0,d,DefaultVisual(d,scr),DefaultColormap(d,scr),DefaultDepth(d,scr)};
 NPWindow win={(void*)w,0,0,320,240,0,0,240,320,&ws,(getenv("WM")&&strcmp(getenv("WM"),"opaque")&&strcmp(getenv("WM"),"transparent"))?1:2};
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
  while(npend){ /* serve URL requests (as the browser would) */
   char*url=strdup(pend_url[0]); void*nd=pend_n[0]; for(int k=1;k<npend;k++){memcpy(pend_url[k-1],pend_url[k],512);pend_n[k-1]=pend_n[k];} npend--;
   static char dbuf[1<<16]; int dn=0; const char*mime="application/x-shockwave-flash";
   if(!strncmp(url,"javascript:",11)){dn=snprintf(dbuf,sizeof dbuf,"file:///page.html__flashplugin_unique__");mime="text/plain";}
   else{char path[1024]; if(strchr(url,':'))snprintf(path,sizeof path,"%s",strncmp(url,"file://",7)?url:url+7); else{char sw[1024];strncpy(sw,argv[1],1023);char*sl=strrchr(sw,'/');if(sl)*sl=0;else strcpy(sw,".");snprintf(path,sizeof path,"%s/%s",sw,url);}
    FILE*f=fopen(path,"rb"); if(f){dn=fread(dbuf,1,sizeof dbuf,f);fclose(f);} else dn=-1;}
   if(getenv("NPNTRACE"))fprintf(stderr,"[serve] %s -> %d bytes\n",url,dn);
   if(dn<0){((void(*)(void*,const char*,int,void*))pf[10])(&npp,url,1,nd);continue;}
   NPStream s2={0,0,url,(uint32_t)dn,0,nd,0}; uint16_t st2=1;
   ((long(*)(void*,const char*,void*,int,uint16_t*))pf[3])(&npp,mime,&s2,0,&st2);
   int o2=0; while(o2<dn){int c=dn-o2>16384?16384:dn-o2; long k=((long(*)(void*,void*,int,int,void*))pf[7])(&npp,&s2,o2,c,dbuf+o2); if(k<=0)break; o2+=k;}
   ((long(*)(void*,void*,int))pf[4])(&npp,&s2,0); ((void(*)(void*,const char*,int,void*))pf[10])(&npp,url,0,nd);
  }
  { /* EVS="iter:type:detail:state,..." injects XEvents (type 2/3 key press/release: detail=keycode; 4/5 button: detail=button at 5,5; 6 motion) */
   static char evs[256]; static int init; if(!init){init=1; if(getenv("EVS")) strncpy(evs,getenv("EVS"),255);}
   char*q=evs; while(q&&*q){int it,t,dt,stt; if(sscanf(q,"%d:%d:%d:%d",&it,&t,&dt,&stt)==4&&it/10==i){XEvent e;memset(&e,0,sizeof e);e.xkey.type=t;e.xkey.display=d;e.xkey.window=w;e.xkey.root=rw;
     e.xkey.x=e.xkey.x_root=5;e.xkey.y=e.xkey.y_root=5;e.xkey.state=stt;e.xkey.time=i*10;e.xkey.same_screen=1; if(t==2||t==3)e.xkey.keycode=dt; else if(t==4||t==5)e.xbutton.button=dt;
     long rr=((short(*)(void*,void*))pf[9])(&npp,&e); fprintf(stderr,"[ev] iter %d type %d detail %d -> %ld\n",i,t,dt,rr);} q=strchr(q,','); if(q)q++;}
  }
  usleep(10000);}
 fprintf(stderr,"loop done\n");
 if(argc>2){XImage*im=XGetImage(d,getenv("DUMPROOT")?rw:w,0,0,320,240,AllPlanes,ZPixmap);FILE*o=fopen(argv[2],"wb");fprintf(o,"P6\n320 240\n255\n");
  for(int y=0;y<240;y++)for(int x=0;x<320;x++){unsigned long p=XGetPixel(im,x,y);fputc((p>>16)&255,o);fputc((p>>8)&255,o);fputc(p&255,o);}fclose(o);}
 return 0;}
