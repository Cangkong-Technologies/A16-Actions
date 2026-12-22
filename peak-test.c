// clang -arch x86_64 -O2 peak-test.c -o peak-test
// ./peak-test hevc 360 60 out.hevc. TEN=1 selects P010. FADE=1 enables a ramp.
// RATE is in bits/s. FORCE_CUT=1 requests IDRs at the start of each transition.
// STILL=1 displays a stationary detail pattern after the transition.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <time.h>
#include <unistd.h>
#include <dlfcn.h>
#include <string.h>
#include <sys/resource.h>
#include <pthread.h>
typedef void *P;
typedef struct {int64_t value;int32_t scale;uint32_t flags;int64_t epoch;} T;
typedef void (*Callback)(P,P,int,unsigned,P);
static P sym(const char*n){P p=dlsym(RTLD_DEFAULT,n);if(!p){fprintf(stderr,"missing %s\n",n);exit(2);}return p;}
#define K(n) (*(P*)sym(#n))
#define F(r,n,...) static r (*n)(__VA_ARGS__)
#define LOAD(n) n=sym(#n)
#define CHECK(e) do {int r_=(e);if(r_){fprintf(stderr,"%s: %d\n",#e,r_);exit(3);}}while(0)
F(P,CMSampleBufferGetDataBuffer,P);
F(P,CMSampleBufferGetFormatDescription,P);
F(size_t,CMBlockBufferGetDataLength,P);
F(int,CMBlockBufferCopyDataBytes,P,size_t,size_t,P);
F(int,CMVideoFormatDescriptionGetH264ParameterSetAtIndex,P,size_t,const uint8_t**,size_t*,size_t*,int*);
F(int,CMVideoFormatDescriptionGetHEVCParameterSetAtIndex,P,size_t,const uint8_t**,size_t*,size_t*,int*);
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static double cpu(void){struct rusage r;getrusage(RUSAGE_SELF,&r);return r.ru_utime.tv_sec+r.ru_stime.tv_sec+(r.ru_utime.tv_usec+r.ru_stime.tv_usec)*1e-6;}
static int hevc,count,errors;
static FILE *out;
static size_t bytes;
static double latency[18000],starts[18000];
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static unsigned char encoded[2097152];
static unsigned used,isKey;
static void send_frame(int frame){
 if(out&&fwrite(encoded,1,used,out)!=used)exit(8);
 printf("sample %d %u %u\n",frame,used,isKey);used=isKey=0;
}
static void nal(const uint8_t *p,size_t n){
 if(used+4+n>sizeof encoded)exit(7);
 memcpy(encoded+used,"\0\0\0\1",4);memcpy(encoded+used+4,p,n);used+=4+n;
 if(n&&(!hevc?(p[0]&31)==5:((p[0]>>1)&63)>=16&&((p[0]>>1)&63)<=21))isKey=1;
}
static void callback(P ctx,P ref,int status,unsigned flags,P sample){
 double t=now();
 pthread_mutex_lock(&lock);
 P b=sample?CMSampleBufferGetDataBuffer(sample):NULL;
 size_t n=b?CMBlockBufferGetDataLength(b):0;
 if(status||(flags&2)||!n||!ref||count>=18000){
  if(!errors++)fprintf(stderr,"bad frame status=%d flags=%u size=%zu\n",status,flags,n);
  pthread_mutex_unlock(&lock);return;
 }
 {
  if(count==0){
   P fmt=CMSampleBufferGetFormatDescription(sample);
   size_t num=1;
   for(size_t j=0;j<num;j++){
    const uint8_t*p;size_t len;int hdr;
    CHECK((hevc?CMVideoFormatDescriptionGetHEVCParameterSetAtIndex:CMVideoFormatDescriptionGetH264ParameterSetAtIndex)(fmt,j,&p,&len,&num,&hdr));
    if(hdr!=4||num>16)exit(5);
    nal(p,len);
   }
  }
  uint8_t *p=malloc(n);if(!p)exit(5);CHECK(CMBlockBufferCopyDataBytes(b,0,n,p));
  for(size_t j=0;j<n;){
   if(n-j<4)exit(5);
   uint32_t len;memcpy(&len,p+j,4);len=__builtin_bswap32(len);j+=4;
   if(!len||len>n-j)exit(5);
   nal(p+j,len);j+=len;
  }
  free(p);send_frame(count);
 }
 if(1000*(t-*(double*)ref)>1000./60)printf("late_frame %d %.3f\n",count,1000*(t-*(double*)ref));
 bytes+=n;latency[count++]=1000*(t-*(double*)ref);
 pthread_mutex_unlock(&lock);
}
static int cmp(const void*a,const void*b){double d=*(double*)a-*(double*)b;return(d>0)-(d<0);}
extern unsigned _dyld_image_count(void);
extern const char *_dyld_get_image_name(unsigned);
int main(int argc,char**argv){
 if(argc<3||(strcmp(argv[1],"hevc")&&strcmp(argv[1],"h264")))return 1;
 hevc=!strcmp(argv[1],"hevc");int frames=atoi(argv[2]),fps=argc>3?atoi(argv[3]):60;
 if(!hevc)return 1; int fade=getenv("FADE")!=NULL;
 if(frames<1||frames>18000||(fps!=0&&fps!=60))return 1;
 if(argc>4&&strcmp(argv[4],"-")){out=fopen(argv[4],"wbx");if(!out){perror(argv[4]);return 1;}}
 setbuf(stdout,NULL);
 const char *libs[]={"VideoToolbox","CoreFoundation","CoreMedia","CoreVideo","Metal"};
 for(int i=0;i<5;i++){char path[200];snprintf(path,sizeof path,"/System/Library/Frameworks/%s.framework/%s",libs[i],libs[i]);if(!dlopen(path,RTLD_NOW|RTLD_GLOBAL)){puts(dlerror());return 2;}}
 LOAD(CMSampleBufferGetDataBuffer);LOAD(CMSampleBufferGetFormatDescription);LOAD(CMBlockBufferGetDataLength);LOAD(CMBlockBufferCopyDataBytes);
 LOAD(CMVideoFormatDescriptionGetH264ParameterSetAtIndex);LOAD(CMVideoFormatDescriptionGetHEVCParameterSetAtIndex);
 F(P,CFStringCreateWithCString,P,const char*,int);LOAD(CFStringCreateWithCString);
 F(P,CFDictionaryCreate,P,const P*,const P*,long,P,P);LOAD(CFDictionaryCreate);
 F(P,CFNumberCreate,P,long,P);LOAD(CFNumberCreate);
 F(void,CFShow,P);LOAD(CFShow);
 F(P,MTLCopyAllDevices,void);LOAD(MTLCopyAllDevices);
 F(int,VTCompressionSessionCreate,P,int,int,uint32_t,P,P,P,Callback,P,P*);LOAD(VTCompressionSessionCreate);
 F(int,VTSessionSetProperty,P,P,P);LOAD(VTSessionSetProperty);
 F(int,VTSessionCopyProperty,P,P,P,P*);LOAD(VTSessionCopyProperty);
 F(int,VTCompressionSessionPrepareToEncodeFrames,P);LOAD(VTCompressionSessionPrepareToEncodeFrames);
 F(int,VTCompressionSessionEncodeFrame,P,P,T,T,P,P,unsigned*);LOAD(VTCompressionSessionEncodeFrame);
 F(int,VTCompressionSessionCompleteFrames,P,T);LOAD(VTCompressionSessionCompleteFrames);
 F(void,VTCompressionSessionInvalidate,P);LOAD(VTCompressionSessionInvalidate);
 F(int,CVPixelBufferCreate,P,size_t,size_t,uint32_t,P,P*);LOAD(CVPixelBufferCreate);
 F(int,CVPixelBufferLockBaseAddress,P,uint64_t);LOAD(CVPixelBufferLockBaseAddress);
 F(int,CVPixelBufferUnlockBaseAddress,P,uint64_t);LOAD(CVPixelBufferUnlockBaseAddress);
 F(P,CVPixelBufferGetBaseAddressOfPlane,P,size_t);LOAD(CVPixelBufferGetBaseAddressOfPlane);
 F(size_t,CVPixelBufferGetBytesPerRowOfPlane,P,size_t);LOAD(CVPixelBufferGetBytesPerRowOfPlane);
 F(P,CVPixelBufferGetBaseAddress,P);LOAD(CVPixelBufferGetBaseAddress);
 F(size_t,CVPixelBufferGetBytesPerRow,P);LOAD(CVPixelBufferGetBytesPerRow);
 if(!getenv("DYLD_INSERT_LIBRARIES"))return 2;
 P keys[]={K(kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder),K(kVTVideoEncoderSpecification_EncoderID),NULL};
 P vals[]={K(kCFBooleanTrue),CFStringCreateWithCString(NULL,hevc?"com.nvmtl.videoencoder.hevc.nvenc":"com.nvmtl.videoencoder.avc.nvenc",0x08000100),NULL};
 int nk=getenv("USE_ENCODER_ID")?2:1;
 if(getenv("A16_LLRC")){
  keys[nk]=CFStringCreateWithCString(NULL,"EnableLowLatencyRateControl",0x08000100);
  vals[nk++]=K(kCFBooleanTrue);
 }
 P spec=CFDictionaryCreate(NULL,keys,vals,nk,sym("kCFTypeDictionaryKeyCallBacks"),sym("kCFTypeDictionaryValueCallBacks"));
 P enc=NULL;CHECK(VTCompressionSessionCreate(NULL,1920,1080,hevc?'hvc1':'avc1',spec,NULL,NULL,callback,NULL,&enc));
 P prop=NULL;
 if(!VTSessionCopyProperty(enc,K(kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder),NULL,&prop)&&prop)printf("hardware=%d\n",prop==K(kCFBooleanTrue));
 P idkey=dlsym(RTLD_DEFAULT,"kVTCompressionPropertyKey_EncoderID");P id=NULL;
 if(idkey&&!VTSessionCopyProperty(enc,*(P*)idkey,NULL,&id)&&id)CFShow(id);
 if(getenv("A16_QUERY")){
  F(int,VTSessionCopySupportedPropertyDictionary,P,P*);LOAD(VTSessionCopySupportedPropertyDictionary);
  F(int,VTCopySupportedPropertyDictionaryForEncoder,int,int,uint32_t,P,P*,P*);LOAD(VTCopySupportedPropertyDictionaryForEncoder);
  P supported=NULL,other=NULL;
  int live=VTSessionCopySupportedPropertyDictionary(enc,&supported);
  int general=VTCopySupportedPropertyDictionaryForEncoder(1920,1080,hevc?'hvc1':'avc1',spec,NULL,&other);
  printf("session query=%d dict=%d encoder query=%d dict=%d\n",live,!!supported,general,!!other);
 }
 int ten=getenv("TEN")!=NULL,rate=getenv("RATE")?atoi(getenv("RATE")):5000000,hz=60;
 if(rate<1000000||rate>30000000)return 1;
 CHECK(VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_ProfileLevel),ten?K(kVTProfileLevel_HEVC_Main10_AutoLevel):K(kVTProfileLevel_HEVC_Main_AutoLevel)));
 printf("properties realtime=%d reorder=%d rate=%d fps=%d\n",VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_RealTime),K(kCFBooleanTrue)),VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_AllowFrameReordering),K(kCFBooleanFalse)),VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_AverageBitRate),CFNumberCreate(NULL,3,&rate)),VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_ExpectedFrameRate),CFNumberCreate(NULL,3,&hz)));
 if(getenv("LIMIT")){
   F(P,CFArrayCreate,P,const P*,long,P);LOAD(CFArrayCreate);
   int limit=atoi(getenv("LIMIT"))/8,seconds=1;
   P limits[]={CFNumberCreate(NULL,3,&limit),CFNumberCreate(NULL,3,&seconds)};
   CHECK(VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_DataRateLimits),CFArrayCreate(NULL,limits,2,NULL)));
 }
 if(getenv("A16_TEST_QUALITY")){
 double quality=atof(getenv("A16_TEST_QUALITY"));
 printf("quality %.2f rc=%d\n",quality,VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_Quality),CFNumberCreate(NULL,6,&quality)));
 }
 if(getenv("A16_LONG_GOP")){
   int interval=32767;
   printf("GOP property=%d\n",VTSessionSetProperty(enc,K(kVTCompressionPropertyKey_MaxKeyFrameInterval),CFNumberCreate(NULL,3,&interval)));
 }
 CHECK(VTCompressionSessionPrepareToEncodeFrames(enc));
 // Alternate a flat desktop and a translated high-detail pattern.
 P buffers[60]={0};
 for(int i=0;i<60&&i<frames;i++){
  P b;CHECK(CVPixelBufferCreate(NULL,1920,1080,ten?'x420':'420v',NULL,&b));buffers[i]=b;
  CHECK(CVPixelBufferLockBaseAddress(b,0));
  for(int plane=0;plane<2;plane++){
   uint8_t *base=CVPixelBufferGetBaseAddressOfPlane(b,plane);
   size_t pitch=CVPixelBufferGetBytesPerRowOfPlane(b,plane);
   for(int y=0;y<(plane?540:1080);y++){
    uint8_t *row=base+y*pitch;
    for(int x=0;x<1920;x++){
     unsigned u=(x+8*i)%480,v=(y+4*i)%240;
     unsigned l=plane?128:!i?64:32+(u/6*17+v/12*43)%112+(v%12<2?40:0);
     if(fade&&!plane&&i<16) l=(64*(16-i)+l*i)/16;
     if(ten)((uint16_t*)row)[x]=l<<8;else row[x]=l;
    }
   }
  }
  CHECK(CVPixelBufferUnlockBaseAddress(b,0));
 }
 P forcekeys[]={K(kVTEncodeFrameOptionKey_ForceKeyFrame)},forcevalues[]={K(kCFBooleanTrue)};
 P force=CFDictionaryCreate(NULL,forcekeys,forcevalues,1,NULL,NULL);
 F(void,CFRelease,P);LOAD(CFRelease);

 double c0=cpu(),t0=now();
 for(int i=0;i<frames;i++){
  if(fps){double delay=t0+(double)i/fps-now();if(delay>0)usleep(delay*1e6);}
  int refresh=i==0||(getenv("FORCE_CUT") && i%120==90);
  starts[i]=now();unsigned flags=0;
  int index=i%120<90 ? 0 : (getenv("STILL") ? 1 : 1+i%120-90);
  CHECK(VTCompressionSessionEncodeFrame(enc,buffers[index],(T){i,60,1,0},(T){1,60,1,0},refresh?force:NULL,&starts[i],&flags));
 }
 CHECK(VTCompressionSessionCompleteFrames(enc,(T){0}));
 double dt=now()-t0,cp=cpu()-c0;
 for(unsigned j=0;j<_dyld_image_count();j++){
  const char *path=_dyld_get_image_name(j);if(path&&strstr(path,"nvencvt"))puts(path);
 }
 VTCompressionSessionInvalidate(enc);
 if(out&&fclose(out))return 6;
 qsort(latency,count,sizeof(double),cmp);
 int late=0;for(int i=0;i<count;i++)if(latency[i]>1000./60)late++;
 printf("%s %s %d/%d errors=%d bytes=%zu wall=%.3f fps=%.2f cpu=%.1f%% p50=%.2f p95=%.2f p99=%.2f max=%.2fms late=%d\n",argv[1],ten?"P010":"NV12",count,frames,errors,bytes,dt,count/dt,100*cp/dt,latency[count/2],latency[count*95/100],latency[count*99/100],latency[count?count-1:0],late);
 return errors||count!=frames?4:0;
}
