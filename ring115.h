// Single publisher. A reader discards a copy if its generation changes.
#define NM_BYTES (2560u*1440u*4u)
struct NMRing {
    uint64_t latest, version[2];
    unsigned char pad[4096-24];
    unsigned char pixels[2][NM_BYTES];
};
static inline void nm_send(struct NMRing *r, const void *src, uint64_t n){
    unsigned k=n&1;
    __atomic_store_n(&r->version[k],2*n-1,__ATOMIC_SEQ_CST);
    memcpy(r->pixels[k],src,NM_BYTES);
    __atomic_store_n(&r->version[k],2*n,__ATOMIC_RELEASE);
    __atomic_store_n(&r->latest,n,__ATOMIC_RELEASE);
}
static inline uint64_t nm_read(const struct NMRing *r, void *dst,uint64_t last){
    uint64_t n=__atomic_load_n(&r->latest,__ATOMIC_ACQUIRE);
    unsigned k=n&1;
    if(!n||n==last||__atomic_load_n(&r->version[k],__ATOMIC_ACQUIRE)!=2*n)return 0;
    memcpy(dst,r->pixels[k],NM_BYTES);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return __atomic_load_n(&r->version[k],__ATOMIC_ACQUIRE)==2*n?n:0;
}
