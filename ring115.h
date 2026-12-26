// Single publisher. A reader discards a copy if its generation changes.
#define NM_BYTES (1920u*1080u*4u)
struct NMRing {
    uint64_t latest, version[4];
    uint32_t pins[4];
    unsigned char pad[4096-56];
    unsigned char pixels[4][NM_BYTES];
};
// One publisher. A writer owns the high bit. Each asynchronous input
// owns one low bit until its completion. Never wait on a slow consumer.
static inline int nm_pin(struct NMRing *r,uint64_t n,unsigned id,int acquire){
    if(!n || n>>63 || id>=4)return 0;
    unsigned k=n&3,bit=1u<<id;
    uint32_t old=__atomic_load_n(&r->pins[k],__ATOMIC_ACQUIRE);
    for(unsigned i=0;i<8;i++){
        if((old&0x80000000u) || (!!(old&bit)==!!acquire))return 0;
        if(__atomic_load_n(&r->version[k],__ATOMIC_ACQUIRE)!=2*n)return 0;
        if(__atomic_compare_exchange_n(&r->pins[k],&old,old^bit,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){
            if(!acquire || __atomic_load_n(&r->version[k],__ATOMIC_ACQUIRE)==2*n)return 1;
            __atomic_fetch_and(&r->pins[k],~bit,__ATOMIC_RELEASE);
            return 0;
        }
    }
    return 0;
}
static inline void nm_send(struct NMRing *r, const void *src, uint64_t n){
    unsigned k=n&3;
    uint32_t freeSlot=0;
    if(!__atomic_compare_exchange_n(&r->pins[k],&freeSlot,0x80000000u,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return;
    __atomic_store_n(&r->version[k],2*n-1,__ATOMIC_SEQ_CST);
    memcpy(r->pixels[k],src,NM_BYTES);
    __atomic_store_n(&r->version[k],2*n,__ATOMIC_RELEASE);
    __atomic_store_n(&r->pins[k],0,__ATOMIC_RELEASE);
    __atomic_store_n(&r->latest,n,__ATOMIC_RELEASE);
}
static inline uint64_t nm_read(const struct NMRing *r, void *dst,uint64_t last){
    uint64_t n=__atomic_load_n(&r->latest,__ATOMIC_ACQUIRE);
    unsigned k=n&3;
    if(!n||n==last||__atomic_load_n(&r->version[k],__ATOMIC_ACQUIRE)!=2*n)return 0;
    memcpy(dst,r->pixels[k],NM_BYTES);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return __atomic_load_n(&r->version[k],__ATOMIC_ACQUIRE)==2*n?n:0;
}
