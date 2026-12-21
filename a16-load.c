// macOS x86_64 Metal smoke test, no developer tools needed on the guest.
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
static int delayUs=12000;
#include <stdint.h>
#include <string.h>
#include <dlfcn.h>
#include <time.h>
typedef void *Obj;
typedef unsigned long U;
typedef struct { U x,y,z; } Grid;
typedef Obj (*Getter)(void);
typedef Obj (*Selector)(const char *);
static Selector sel, cls;
static void *send;
#define GET(o,name) ((Obj (*)(Obj,Obj))send)(o,sel(name))
#define NUM(o,name) ((U (*)(Obj,Obj))send)(o,sel(name))
#define ONE(o,name,x) ((Obj (*)(Obj,Obj,Obj))send)(o,sel(name),x)
#define RUN(o,name) ((void (*)(Obj,Obj))send)(o,sel(name))
static const char *str(Obj s){return s?(const char *)GET(s,"UTF8String"):"(nil)";}
static Obj ns(const char *s){return ONE(cls("NSString"),"stringWithUTF8String:",(void *)s);}
static int failure(const char *stage,Obj err){
    fprintf(stderr,"FAIL %s: %s\n",stage,str(err?GET(err,"localizedDescription"):NULL));return 1;
}
#define SET(o,name,x) ((void (*)(Obj,Obj,Obj))send)(o,sel(name),x)
#define VAL(o,name,x) ((void (*)(Obj,Obj,U))send)(o,sel(name),x)
static Obj first(Obj array){
    return ((Obj (*)(Obj,Obj,U))send)(array,sel("objectAtIndexedSubscript:"),0);
}
static double now(void){
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;
}
static int render(Obj gpu, Obj queue){
    const U w=2560,h=1440,pitch=w*4,bytes=h*pitch;
    Obj err=NULL,src=ns("#include <metal_stdlib>\nusing namespace metal;\n"
        "vertex float4 vs(uint i [[vertex_id]]){return float4(i==1?3.0:-1.0,i==2?3.0:-1.0,0,1);}"
        "fragment float4 fs(float4 p [[position]],constant uint& phase [[buffer(0)]]){"
        "return float4(float((uint(p.x)/32+phase)&1u),float((uint(p.y)/32)&1u),1,1);}");
    Obj lib=((Obj (*)(Obj,Obj,Obj,Obj,Obj *))send)(gpu,sel("newLibraryWithSource:options:error:"),src,NULL,&err);
    if(!lib)return failure("render library",err);
    Obj pd=GET(cls("MTLRenderPipelineDescriptor"),"new");
    SET(pd,"setVertexFunction:",ONE(lib,"newFunctionWithName:",ns("vs")));
    SET(pd,"setFragmentFunction:",ONE(lib,"newFunctionWithName:",ns("fs")));
    VAL(first(GET(pd,"colorAttachments")),"setPixelFormat:",80); // BGRA8Unorm
    Obj pipe=((Obj (*)(Obj,Obj,Obj,Obj *))send)(gpu,sel("newRenderPipelineStateWithDescriptor:error:"),pd,&err);
    if(!pipe)return failure("render pipeline",err);
    Obj td=GET(cls("MTLTextureDescriptor"),"new");
    VAL(td,"setWidth:",w);VAL(td,"setHeight:",h);VAL(td,"setPixelFormat:",80);
    VAL(td,"setStorageMode:",2);VAL(td,"setUsage:",4);
    Obj tex=ONE(gpu,"newTextureWithDescriptor:",td);
    Obj buf=((Obj (*)(Obj,Obj,U,U))send)(gpu,sel("newBufferWithLength:options:"),bytes,0);
    uint32_t *pixels=GET(buf,"contents");
    if(!tex||!pixels)return failure("render targets",NULL);
    Obj rp=GET(cls("MTLRenderPassDescriptor"),"renderPassDescriptor");
    Obj color=first(GET(rp,"colorAttachments"));
    SET(color,"setTexture:",tex);VAL(color,"setLoadAction:",0);VAL(color,"setStoreAction:",1);
    double start=now();
    uint32_t phase=0;
    for(;now()-start<44;phase++){
        Obj pool=GET(cls("NSAutoreleasePool"),"new");
        Obj cmd=GET(queue,"commandBuffer"),enc=ONE(cmd,"renderCommandEncoderWithDescriptor:",rp);
        if(!enc)return failure("render encoder",NULL);
        SET(enc,"setRenderPipelineState:",pipe);
        ((void (*)(Obj,Obj,const void*,U,U))send)(enc,sel("setFragmentBytes:length:atIndex:"),&phase,sizeof phase,0);
        ((void (*)(Obj,Obj,U,U,U))send)(enc,sel("drawPrimitives:vertexStart:vertexCount:"),3,0,3);
        RUN(enc,"endEncoding");
        if(phase%120) {
            RUN(cmd,"commit");RUN(cmd,"waitUntilCompleted");
            if(NUM(cmd,"status")!=4)return failure("render command",GET(cmd,"error"));
            RUN(pool,"drain");
            if(delayUs)usleep(delayUs);
            continue;
        }
        Obj blit=GET(cmd,"blitCommandEncoder");
        if(!blit)return failure("blit encoder",NULL);
        ((void (*)(Obj,Obj,Obj,U,U,Grid,Grid,Obj,U,U,U))send)(blit,
            sel("copyFromTexture:sourceSlice:sourceLevel:sourceOrigin:sourceSize:toBuffer:destinationOffset:destinationBytesPerRow:destinationBytesPerImage:"),
            tex,0,0,(Grid){0,0,0},(Grid){w,h,1},buf,0,pitch,bytes);
        RUN(blit,"endEncoding");RUN(cmd,"commit");RUN(cmd,"waitUntilCompleted");
        if(NUM(cmd,"status")!=4)return failure("render command",GET(cmd,"error"));
        for(U y=0;y<h;y+=phase==0||phase==60?1:127)
            for(U x=0;x<w;x+=phase==0||phase==60?1:131){
                uint32_t expected=0xff0000ffu|(((x/32+phase)&1)*0xff0000u)|(((y/32)&1)*0xff00u);
                if(pixels[y*w+x]!=expected){
                    fprintf(stderr,"FAIL frame %u (%lu,%lu) got %08x expected %08x\n",phase,x,y,pixels[y*w+x],expected);return 1;
                }
            }
        RUN(pool,"drain");
    }
    printf("PASS 2560x1440 BGRA8 render + synchronous readback, readback every 120 frames %.2f fps (offscreen only)\n",phase/(now()-start));
    return 0;
}
int main(int argc,char **argv){
    if(getenv("A16_DELAY_US"))delayUs=atoi(getenv("A16_DELAY_US"));
    if(delayUs<0||delayUs>1000000)return 2;
    setbuf(stdout,NULL);
    void *runtime=dlopen("/usr/lib/libobjc.A.dylib",RTLD_NOW);
    void *metal=dlopen("/System/Library/Frameworks/Metal.framework/Metal",RTLD_NOW);
    if(!runtime||!metal) return 2;
    send=dlsym(runtime,"objc_msgSend");
    sel=(Selector)dlsym(runtime,"sel_registerName");
    cls=(Selector)dlsym(runtime,"objc_getClass");
    Getter copy=(Getter)dlsym(metal,"MTLCopyAllDevices");
    if(!copy||!send||!sel||!cls)return 2;
    Obj pool=GET(cls("NSAutoreleasePool"),"new");
    Obj devices=copy(),gpu=NULL;
    U count=NUM(devices,"count"), matches=0;
    printf("Metal devices: %lu\n",count);
    for(U i=0;i<count;i++){
        Obj d=((Obj (*)(Obj,Obj,U))send)(devices,sel("objectAtIndex:"),i);
        const char *name=str(GET(d,"name"));
        printf("%s registryID=0x%lx\n",name,NUM(d,"registryID"));
        if(strcasestr(name,"nvidia")||strcasestr(name,"ga107")){gpu=d;matches++;}
    }
    int draw=argc==2&&(!strcmp(argv[1],"--direct-render")||!strcmp(argv[1],"--render"));
    int direct=argc==2&&(!strcmp(argv[1],"--direct-test")||!strcmp(argv[1],"--direct-render"));
    if(direct){
        if(count)return failure("direct mode requires empty system enumeration",NULL);
        puts("Diagnostic only: loading NVMTLDriver directly for this process");
        void *io=dlopen("/System/Library/Frameworks/IOKit.framework/IOKit",RTLD_NOW);
        if(!io||!dlopen("/Library/GPUBundles/NVMTLDriver.bundle/Contents/MacOS/NVMTLDriver",RTLD_NOW)){
            fprintf(stderr,"%s\n",dlerror());return 2;
        }
        Selector match=(Selector)dlsym(io,"IOServiceMatching");
        unsigned (*lookup)(unsigned,Obj)=dlsym(io,"IOServiceGetMatchingService");
        if(!match||!lookup)return 2;
        unsigned port=lookup(0,match("NVAccel"));
        if(!port)return failure("NVAccel service",NULL);
        Obj dev=GET(cls("NVMTLDevice"),"alloc");
        gpu=((Obj (*)(Obj,Obj,unsigned))send)(dev,sel("initWithAcceleratorPort:"),port);
        if(!gpu)return failure("direct init",NULL);
        printf("Direct device: %s registryID=0x%lx\n",str(GET(gpu,"name")),NUM(gpu,"registryID"));
    }else if(matches!=1)return failure("unique NVIDIA device",NULL);
    if(!direct&&!draw&&(argc!=2||strcmp(argv[1],"--test")))return 0;
    Obj err=NULL;
    Obj src=ns("#include <metal_stdlib>\nusing namespace metal;\nkernel void checkA16(device uint *v [[buffer(0)]], uint i [[thread_position_in_grid]]){v[i]=v[i]*7u+13u;}");
    Obj lib=((Obj (*)(Obj,Obj,Obj,Obj,Obj *))send)(gpu,sel("newLibraryWithSource:options:error:"),src,NULL,&err);
    if(!lib)return failure("library",err);
    Obj fn=ONE(lib,"newFunctionWithName:",ns("checkA16"));
    if(!fn)return failure("kernel",NULL);
    Obj pipe=((Obj (*)(Obj,Obj,Obj,Obj *))send)(gpu,sel("newComputePipelineStateWithFunction:error:"),fn,&err);
    if(!pipe)return failure("pipeline",err);
    Obj buf=((Obj (*)(Obj,Obj,U,U))send)(gpu,sel("newBufferWithLength:options:"),4096,0);
    uint32_t *v=GET(buf,"contents");
    if(!v)return failure("shared buffer",NULL);
    for(unsigned i=0;i<1024;i++)v[i]=i;
    Obj queue=GET(gpu,"newCommandQueue"),cmd=GET(queue,"commandBuffer"),enc=GET(cmd,"computeCommandEncoder");
    if(!enc)return failure("encoder",NULL);
    ((void (*)(Obj,Obj,Obj))send)(enc,sel("setComputePipelineState:"),pipe);
    ((void (*)(Obj,Obj,Obj,U,U))send)(enc,sel("setBuffer:offset:atIndex:"),buf,0,0);
    ((void (*)(Obj,Obj,Grid,Grid))send)(enc,sel("dispatchThreadgroups:threadsPerThreadgroup:"),(Grid){32,1,1},(Grid){32,1,1});
    RUN(enc,"endEncoding"); RUN(cmd,"commit"); RUN(cmd,"waitUntilCompleted");
    if(NUM(cmd,"status")!=4)return failure("command",GET(cmd,"error"));
    for(unsigned i=0;i<1024;i++)if(v[i]!=i*7+13){fprintf(stderr,"FAIL at %u read %u\n",i,v[i]);return 1;}
    puts("PASS 1024/1024 shared-buffer integer results");
    if(draw&&render(gpu,queue))return 1;
    RUN(pool,"drain");return 0;
}
