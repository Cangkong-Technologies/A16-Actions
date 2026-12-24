// Experimental virtual output. Only an explicit privileged open starts copying.
#include <IOKit/IOUserClient.h>
#include <sys/kauth.h>
#include <kern/clock.h>
class NMPanelReader : public IOUserClient {
    OSDeclareDefaultStructors(NMPanelReader)
    IOBufferMemoryDescriptor *memory = nullptr;
    IOLock *event=nullptr;
    bool closing=false;
    NMScanout *output = nullptr;
public:
    bool bindOutput(NMScanout *o) {
        // At privileged open only. Never change the live mapping or its ABI.
        if (__atomic_load_n(&nmPool,__ATOMIC_RELAXED)==1) {
            memory=IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
                kIOMemoryPhysicallyContiguous | kIOMemoryKernelUserShared |
                kIOMemoryMapperNone | kIODirectionInOut, sizeof(NMRing),4096);
            if(memory){
                IOByteCount bytes=0;
                auto pa=memory->getPhysicalSegment(0,&bytes,kIOMemoryMapperNone);
                if(!pa || (pa&4095) || bytes<sizeof(NMRing) || !memory->getBytesNoCopy()){
                    memory->release();memory=nullptr;
                }
            }
        }
        if (!memory) memory=IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
            kIOMemoryKernelUserShared | kIOMemoryMapperNone | kIODirectionInOut, sizeof(NMRing),4096);
        if (!memory || !memory->getBytesNoCopy()) return false;
        bzero(memory->getBytesNoCopy(),sizeof(NMRing));
        event=IOLockAlloc();
        if (!event || !o->subscribe(memory,event)) return false;
        output=o;
        return true;
    }
    IOReturn clientMemoryForType(UInt32 t, IOOptionBits *opts,IOMemoryDescriptor **m) override {
        if(t || !memory || !output || kauth_getuid()!=0)return kIOReturnNotPermitted;
        *opts=kIOMapReadOnly; memory->retain(); *m=memory;
        return kIOReturnSuccess;
    }
    // Only a connection admitted by newUserClient may wait. The encoder
    // drops privileges after mapping. This method returns no pixel data.
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                            IOExternalMethodDispatch *, OSObject *, void *) override {
        if(selector>2 || !args || args->scalarInputCount!=2 || !args->scalarInput ||
           args->scalarOutputCount || args->structureInputSize || args->structureOutputSize ||
           !event || !memory) return kIOReturnBadArgument;
        const uint64_t seen=args->scalarInput[0], us=args->scalarInput[1];

        auto *r=static_cast<NMRing *>(memory->getBytesNoCopy());
        if(selector){
            if(us>=4)return kIOReturnBadArgument;
            IOLockLock(event);
            bool ok=!closing && nm_pin(r,seen,(unsigned)us,selector==1);
            IOLockUnlock(event);
            return ok ? kIOReturnSuccess : kIOReturnBusy;
        }
        if(!us || us>25000)return kIOReturnBadArgument;
        uint64_t deadline;
        clock_interval_to_deadline((uint32_t)us,kMicrosecondScale,&deadline);
        IOLockLock(event);
        if(!closing && __atomic_load_n(&r->latest,__ATOMIC_ACQUIRE)==seen)
            IOLockSleepDeadline(event,r,deadline,THREAD_INTERRUPTIBLE);
        IOReturn rc=closing ? kIOReturnNotOpen :
            (__atomic_load_n(&r->latest,__ATOMIC_ACQUIRE)!=seen ? kIOReturnSuccess : kIOReturnTimeout);
        IOLockUnlock(event);
        return rc;
    }
    IOReturn clientClose() override {terminate();return kIOReturnSuccess;}
    void stop(IOService *s) override {
        if(output)output->unsubscribe(memory);
        output=nullptr;
        if(event){
            IOLockLock(event);
            closing=true;
            IOLockWakeup(event,memory->getBytesNoCopy(),false);
            IOLockUnlock(event);
        }
        IOUserClient::stop(s);
    }
    void free() override {
        if(event){IOLockFree(event);event=nullptr;}
        OSSafeReleaseNULL(memory);
        IOUserClient::free();
    }
};
OSDefineMetaClassAndStructors(NMPanelReader,IOUserClient)

