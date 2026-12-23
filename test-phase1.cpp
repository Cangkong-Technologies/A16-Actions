// Host test for the real copy and worker code. Mock only IOKit and the device.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <vector>
#include "NullMoth/kexts/NVRM/accel/nm_virtio_frame.h"
#define NMV_HOST_TEST
using IOByteCount = size_t;
using thread_call_param_t = void *;
constexpr int kernel_task=0, kIOMemoryPhysicallyContiguous=1, kIODirectionInOut=2,
    kIOMemoryMapperNone=4, kIOReturnSuccess=0, THREAD_CALL_PRIORITY_KERNEL=0,
    THREAD_CALL_OPTIONS_ONCE=1, VIRTIO_GPU_FORMAT_B8G8R8X8_UNORM=2;
constexpr bool kOSBooleanTrue=true;
static void IOLog(const char *) {}
static unsigned guards=0;
static void nvrm_guard_display_up(const char *) { ++guards; }
#ifdef _WIN32
static void bzero(void *p,size_t n) { memset(p,0,n); }
#endif
struct IOService {
    uint64_t trace[120][24]{};
    void setProperty(const char *, uint64_t, int=0) {}
    void setProperty(const char *name, void *data, unsigned size) {
        assert(!strcmp(name,"NMVirtioTimingV3") && size==sizeof(trace));
        memcpy(trace,data,size);
    }
};
struct IOPCIDevice {};
struct IOLock { bool held=false; };
static IOLock *IOLockAlloc() { return new IOLock; }
static void IOLockFree(IOLock *p) { assert(!p->held); delete p; }
static void IOLockLock(IOLock *p) { assert(!p->held); p->held=true; }
static bool IOLockTryLock(IOLock *p) { if(p->held)return false; IOLockLock(p);return true; }
static void IOLockUnlock(IOLock *p) { assert(p->held); p->held=false; }
static void IOSleep(int) {}
struct Call { void (*fn)(void *,void *); void *arg; };
using thread_call_t=Call *;
static Call *thread_call_allocate_with_options(void (*fn)(void *,void *),void *p,int,int) { return new Call{fn,p}; }
static Call *queued=nullptr;
static void thread_call_enter(Call *c) { assert(!queued || queued==c); queued=c; }
static void thread_call_cancel(Call *c) { if (queued==c) queued=nullptr; }
static void drain() { assert(queued); auto *c=queued; queued=nullptr; c->fn(c->arg,nullptr); }
static bool thread_call_free(Call *c) { delete c; return true; }
static bool single=false;
struct IOBufferMemoryDescriptor {
    std::vector<unsigned> mem;
    static IOBufferMemoryDescriptor *inTaskWithPhysicalMask(int,int,unsigned n,uint64_t) {
        if (single && n>14745600) return nullptr;
        return new IOBufferMemoryDescriptor{std::vector<unsigned>(n/4)};
    }
    int prepare() { return 0; }
    void complete() {}
    void release() { delete this; }
    uint64_t getPhysicalSegment(int, size_t *n, int) { if(n) *n=mem.size()*4; return 4096; }
    void *getBytesNoCopy() { return mem.data(); }
};
static unsigned transfers=0,flushes=0,last=0;
static bool fail=false;
static void (*insideTransfer)()=nullptr;
struct VirtioGPUDevice {
    struct Wait { uint32_t fields[16]; };
    Wait waitSample() const { return {{500,12,0,0,0,120,30,250,30,31,500,32,33,40,1,50}}; }
    IOBufferMemoryDescriptor *buf=nullptr;
    void free() { buf=nullptr; }
    bool init(IOPCIDevice *) { return true; }
    int getNumScanouts() { return 1; }
    bool createResource2D(int i,int f,unsigned w,unsigned h) { return i==1 && f==2 && w==2560 && h==1440; }
    bool attachBacking(int i, IOBufferMemoryDescriptor *b,unsigned n) { buf=b; return i==1 && n==(single?14745600:29491200) && n==b->mem.size()*4; }
    bool setScanout(int s,int i,unsigned w,unsigned h) { return !s && i==1 && buf && w==2560 && h==1440; }
    bool transferToHost(int i,unsigned w,unsigned h,unsigned offset) {
        assert(transfers==flushes && i==1 && w==2560 && h==1440);
        assert(offset==0 || (!single && offset==14745600));
        if(insideTransfer) insideTransfer();
        ++transfers; last=buf->mem.at(offset/4+w*h-1); return !fail;
    }
    bool flushResource(int i,unsigned w,unsigned h) { ++flushes; return i==1 && transfers==flushes && w==2560 && h==1440; }
};
#include "VirtioGPU/src/NMScanout.hpp"
int main() {
    constexpr unsigned w=2560,h=1440,p=w+16;
    std::vector<unsigned> src(2*p*h), dst(w*h+2,77);
    for(unsigned y=0;y<h;y++) for(unsigned x=0;x<w;x++) src[y*p+x]=y*w+x;
    NMVFrame f{src.data(),w,h,p*4,NV_IOP_FMT_BGRA};
    assert(nmvCopy(dst.data()+1,w,h,f));
    for(unsigned i=0;i<w*h;i++) assert(dst[1+i]==i);
    assert(dst.front()==77 && dst.back()==77);
    assert(nmvMode(1920,1080) && !nmvMode(3840,2160));
    for(unsigned i=0;i<16;i++) assert(nmvHead(i&1,(i&2)?4:0,i&4,i&8)==(i==15));
    auto bad=f; bad.pitch=w*4-4; assert(!nmvCopy(dst.data(),w,h,bad));
    bad.pitch=p*4+1; assert(!nmvCopy(dst.data(),w,h,bad));
    bad=f; bad.format=0; assert(!nmvCopy(dst.data(),w,h,bad));
    assert(!nmvCopy(dst.data(),1920,1080,f));
    IOService owner; IOPCIDevice pci; NMScanout output;
    assert(output.start(&owner,&pci,w,h));
    output.tick(); drain(); assert(flushes==1 && !guards);
    assert(output.present(f)); src[(h-1)*p+w-1]=42; assert(output.present(f));
    src[(h-1)*p+w-1]=43; static_cast<unsigned *>(output.pixels())[w*h-1]=44; drain(); output.tick(); assert(!queued);
    assert(last==42 && guards==1 && flushes==2);
    f.format=NV_IOP_FMT_L10R; src[(h-1)*p+w-1]=1023u<<20;
    assert(output.present(f)); drain(); assert(last==0xffff0000);
    f.format=NV_IOP_FMT_RGHA; f.pitch*=2; src[2*((h-1)*p+w-1)]=0x3c000000;
    assert(output.present(f)); drain(); assert(last==0xff00ff00 && guards==1);
    const unsigned long long *pages=nullptr; unsigned count=0;
    assert(!output.acquire(w,h,0,&pages,&count));
    assert(output.acquire(w,h,w*4,&pages,&count) && count==3600 && pages[3599]==7200*4096ull);
    assert(!output.acquire(w,h,w*4,&pages,&count));
    output.tick(); assert(!queued && flushes==4 && !output.present(f));
    assert(output.completeDma(false,false) && !queued);
    assert(output.acquire(w,h,w*4,&pages,&count));
    assert(output.completeDma(true,false) && queued);
    assert(!output.acquire(w,h,w*4,&pages,&count));
    drain(); assert(flushes==5);
    static NMScanout *driver=&output;
    static NMVFrame next=f;
    assert(output.present(f));
    src[2*((h-1)*p+w-1)]=0x00003c00;
    insideTransfer=[](){assert(driver->present(next));};
    drain(); assert(last==0xff00ff00 && queued);
    insideTransfer=nullptr;
    drain(); assert(last==0xffff0000 && !queued);
    // During transfer of slot zero the next CE job must receive slot one.
    assert(output.present(f));
    insideTransfer=[](){
        const unsigned long long *p2=nullptr; unsigned n2=0;
        assert(driver->acquire(2560,1440,10240,&p2,&n2));
        assert(n2==3600 && p2[0]==3601*4096ull);
        assert(driver->completeDma(true,false));
    };
    drain(); assert(queued && last==0xffff0000);
    insideTransfer=nullptr;
    drain(); assert(!queued && flushes==9);
    fail=true; assert(output.present(f)); drain(); output.tick(); assert(!queued);
    assert(!output.present(f) && transfers==10 && flushes==9);
    output.stop(); assert(!output.present(f));
    single=true; fail=false; transfers=flushes=0;
    NMScanout fallback;
    assert(fallback.start(&owner,&pci,w,h));
    assert(fallback.present(f)); drain();
    assert(fallback.acquire(w,h,w*4,&pages,&count) && pages[3599]==3600*4096ull);
    assert(fallback.completeDma(true,false)); drain();
    assert(flushes==2);
    fallback.stop();
    transfers=flushes=0;
    single=false;
    NMScanout traced;
    assert(traced.start(&owner,&pci,w,h));
    for(unsigned i=0;i<180;i++) {
        assert(traced.acquire(w,h,w*4,&pages,&count));
        assert(traced.completeDma(true,false));
        drain();
    }
    for(unsigned i=60;i<180;i++) {
        auto *r=owner.trace[i%120];
        assert(r[0]==i+1 && r[1]==i+1 && r[2]==i%2);
        assert(r[4]<=r[5] && r[5]<=r[6] && r[6]<=r[7]);
        for(int k : {8,16}) {
            assert(uint32_t(r[k])==500 && uint32_t(r[k+5])==500);
            assert((r[k+5]>>32)==32 && (r[k+6]>>32)==40 && uint32_t(r[k+7])==1);
        }
    }
    traced.stop();
    puts("PASS: 1440p stride/guards, formats, routing, CPU and DMA overlap, single slot, idle, transfer failure and stop");
}
