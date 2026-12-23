// Experimental virtual output. Only an explicit privileged open starts copying.
#include <IOKit/IOUserClient.h>
#include <sys/kauth.h>
class NMPanelReader : public IOUserClient {
    OSDeclareDefaultStructors(NMPanelReader)
    IOBufferMemoryDescriptor *memory = nullptr;
    NMScanout *output = nullptr;
public:
    bool bindOutput(NMScanout *o) {
        memory=IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
            kIOMemoryKernelUserShared | kIODirectionOut, sizeof(NMRing),4096);
        if (!memory || !memory->getBytesNoCopy()) return false;
        bzero(memory->getBytesNoCopy(),sizeof(NMRing));
        if (!o->subscribe(memory)) return false;
        output=o;
        return true;
    }
    IOReturn clientMemoryForType(UInt32 t, IOOptionBits *opts,IOMemoryDescriptor **m) override {
        if(t || !memory || !output || kauth_getuid()!=0)return kIOReturnNotPermitted;
        *opts=kIOMapReadOnly; memory->retain(); *m=memory;
        return kIOReturnSuccess;
    }
    IOReturn clientClose() override {terminate();return kIOReturnSuccess;}
    void stop(IOService *s) override {
        if(output)output->unsubscribe(memory);
        output=nullptr;
        IOUserClient::stop(s);
    }
    void free() override {
        OSSafeReleaseNULL(memory);
        IOUserClient::free();
    }
};
OSDefineMetaClassAndStructors(NMPanelReader,IOUserClient)

