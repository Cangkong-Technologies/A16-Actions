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
    double start=now(); unsigned n=0;
    while(now()-start<duration) {
        Obj sub=GET(cls("NSAutoreleasePool"),"new");
        char label[80]; snprintf(label,sizeof label,"A16   /   VirtIO    %06u",n);
        if(!plain) SET(w,"setTitle:",ns(label));
        unsigned phase=n%360;
        place(w,100+10*(phase<180?phase:360-phase),350+(n/360%2)*120);
        ++n;
        double delay=start+n/60.0-now();
        if(delay>0){
            Obj end=((Obj(*)(Obj,Obj,double))send)(cls("NSDate"),sel("dateWithTimeIntervalSinceNow:"),delay);
            SET(loop,"runUntilDate:",end);
        }
        RUN(sub,"drain");
    }
    printf("%u window updates requested in %.2f seconds\n",n,now()-start);
    SET(w,"orderOut:",NULL);
    RUN(pool,"drain"); return 0;
}
