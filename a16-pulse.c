// Temporary 4x4 pulse to test idle refresh. No preferences or persistent hooks.
#define main metal_probe_main
#include "a16-metal.c"
#undef main
#include <stdlib.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/sysctl.h>
static int frames(uint64_t *value) {
    size_t size=sizeof(*value);
    return !sysctlbyname("debug.nmhybrid_frames",value,&size,NULL,0) && size==sizeof(*value);
}
typedef struct {double x,y,w,h;} Rect;
int main(int argc,char **argv) {
    int seconds = argc>1 ? atoi(argv[1]) : 90;
    if(seconds<0 || (seconds && seconds<5))return 4;
    uint64_t last;
    if(!frames(&last))return 5;
    void *rt=dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW);
    if(!rt||!dlopen("/System/Library/Frameworks/AppKit.framework/AppKit",RTLD_NOW))return 2;
    send=dlsym(rt,"objc_msgSend");
    sel=(Selector)dlsym(rt,"sel_registerName");
    cls=(Selector)dlsym(rt,"objc_getClass");
    Obj pool=GET(cls("NSAutoreleasePool"),"new");
    Obj app=GET(cls("NSApplication"),"sharedApplication");
    VAL(app,"setActivationPolicy:",1);
    RUN(app,"finishLaunching");
    Obj w=((Obj(*)(Obj,Obj,Rect,U,U,signed char))send)(GET(cls("NSWindow"),"alloc"),
        sel("initWithContentRect:styleMask:backing:defer:"),(Rect){0,0,4,4},0,2,0);
    if(!w)return 3;
    SET(w,"setBackgroundColor:",GET(cls("NSColor"),"darkGrayColor"));
    VAL(w,"setOpaque:",1);
    VAL(w,"setHasShadow:",0);
    VAL(w,"setIgnoresMouseEvents:",1);
    VAL(w,"setLevel:",25);
    RUN(w,"orderFrontRegardless");
    Obj loop=GET(cls("NSRunLoop"),"currentRunLoop");
    const double start=now();
    unsigned n=0;
    unsigned left=0;
    double lastChange=start, due=start, guard=start;
    int armed=1;
    while(!seconds || now()-start < seconds) {
        Obj sub=GET(cls("NSAutoreleasePool"),"new");
        uint64_t count;
        if(!frames(&count) || count<last){ RUN(sub,"drain");break; }
        double t=now();
        if(count!=last) {
            last=count;
            lastChange=t;
            if(t>=guard && !left)armed=1;
        }
        if(armed && !left && t-lastChange>=0.09) {
            left=4;
            armed=0;
            due=t;
        }
        if(left && t>=due) {
            SET(w,"setBackgroundColor:",GET(cls("NSColor"),(n++&1)?"blackColor":"darkGrayColor"));
            RUN(w,"display");
            --left;
            due=t+0.07;
            guard=t+0.24;
        }
        Obj end=((Obj(*)(Obj,Obj,double))send)(cls("NSDate"),sel("dateWithTimeIntervalSinceNow:"),0.025);
        SET(loop,"runUntilDate:",end);
        RUN(sub,"drain");
    }
    printf("Requested %u idle redraws in %.2f seconds\n",n,now()-start);
    SET(w,"orderOut:",NULL);
    RUN(pool,"drain"); return 0;
}
