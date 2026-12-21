// WindowServer test. Run from a logged-in GUI session. No external dependencies.
#define main metal_probe_main
#include "a16-metal.c"
#undef main
#include <unistd.h>
typedef struct {double x,y,w,h;} Rect;
static void place(Obj w,double x,double y) {
    ((void(*)(Obj,Obj,Rect,signed char))send)(w,sel("setFrame:display:"),(Rect){x,y,512,320},1);
}
#include <stdlib.h>
#include <string.h>
// Optional CoreVideo pacing. Only signal the main thread from the callback.
#include <pthread.h>
static pthread_mutex_t mx=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv=PTHREAD_COND_INITIALIZER;
static unsigned ticks;
typedef int (*LinkCallback)(Obj,const void *,const void *,uint64_t,uint64_t *,void *);
static int tick(Obj link,const void *a,const void *b,uint64_t f,uint64_t *o,void *ctx) {
    (void)link;(void)a;(void)b;(void)f;(void)o;(void)ctx;
    pthread_mutex_lock(&mx);
    ++ticks;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mx);
    return 0;
}
int main(int argc, char **argv) {
    int duration=argc>1 ? atoi(argv[1]) : 70;
    int plain=argc>2 && !strcmp(argv[2],"plain");
    if(duration<5 || duration>600)return 4;
    void *rt=dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW);
    if(!rt||!dlopen("/System/Library/Frameworks/AppKit.framework/AppKit",RTLD_NOW))return 2;
    send=dlsym(rt,"objc_msgSend");
    sel=(Selector)dlsym(rt,"sel_registerName");
    cls=(Selector)dlsym(rt,"objc_getClass");
    Obj pool=GET(cls("NSAutoreleasePool"),"new");
    Obj app=GET(cls("NSApplication"),"sharedApplication");
    RUN(app,"finishLaunching");
    Obj w=((Obj(*)(Obj,Obj,Rect,U,U,signed char))send)(GET(cls("NSWindow"),"alloc"),
        sel("initWithContentRect:styleMask:backing:defer:"),(Rect){100,100,512,320},plain?0:1,2,0);
    if(!w)return 3;
    SET(w,"setBackgroundColor:",GET(cls("NSColor"),"systemBlueColor"));
    if(plain) { VAL(w,"setHasShadow:",0); VAL(w,"setOpaque:",1); }
    VAL(w,"setLevel:",3);
    RUN(w,"orderFrontRegardless");
    Obj loop=GET(cls("NSRunLoop"),"currentRunLoop");
    Obj link=NULL;
    int (*stop)(Obj)=NULL;
    void (*release)(Obj)=NULL;
    unsigned consumed=0;
    if(getenv("A16_DISPLAYLINK") && !strcmp(getenv("A16_DISPLAYLINK"),"1")){
        void *lib=dlopen("/System/Library/Frameworks/CoreVideo.framework/CoreVideo",RTLD_NOW);
        if(!lib)return 5;
        int (*create)(Obj*)=dlsym(lib,"CVDisplayLinkCreateWithActiveCGDisplays");
        int (*callback)(Obj,LinkCallback,void*)=dlsym(lib,"CVDisplayLinkSetOutputCallback");
        int (*begin)(Obj)=dlsym(lib,"CVDisplayLinkStart");
        stop=dlsym(lib,"CVDisplayLinkStop");
        release=dlsym(lib,"CVDisplayLinkRelease");
        if(!create||!callback||!begin||!stop||!release||create(&link)||callback(link,tick,NULL)||begin(link))return 6;
    }
    double start=now(); unsigned n=0;
    while(now()-start<duration) {
        if(link){
            struct timespec limit;
            clock_gettime(CLOCK_REALTIME,&limit);
            ++limit.tv_sec;
            pthread_mutex_lock(&mx);
            while(ticks==consumed && !pthread_cond_timedwait(&cv,&mx,&limit)){}
            int stalled=ticks==consumed;
            consumed=ticks;
            pthread_mutex_unlock(&mx);
            if(stalled){fprintf(stderr,"No display callback for one second\n");return 7;}
        }
        Obj sub=GET(cls("NSAutoreleasePool"),"new");
        char label[80]; snprintf(label,sizeof label,"A16   /   VirtIO    %06u",n);
        if(!plain) SET(w,"setTitle:",ns(label));
        unsigned phase=n%360;
        place(w,100+10*(phase<180?phase:360-phase),350+(n/360%2)*120);
        ++n;
        double delay=start+n/60.0-now();
        if(link){
            SET(loop,"runUntilDate:",GET(cls("NSDate"),"distantPast"));
        }else if(delay>0){
            Obj end=((Obj(*)(Obj,Obj,double))send)(cls("NSDate"),sel("dateWithTimeIntervalSinceNow:"),delay);
            SET(loop,"runUntilDate:",end);
        }
        RUN(sub,"drain");
    }
    if(link){stop(link); release(link);printf("%u display ticks consumed\n",consumed);}
    printf("%u window updates requested in %.2f seconds\n",n,now()-start);
    SET(w,"orderOut:",NULL);
    RUN(pool,"drain"); return 0;
}
