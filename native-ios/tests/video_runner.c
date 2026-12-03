#include "video.h"
#include "video_test.h"
#include "xfb.h"
#include "os_context.h"
#include "os_threads.h"
#include "guest_stack.h"
#include <stdio.h>
#include <string.h>
typedef struct {
    OrreGuestWindow *window; OrreRuntime *runtime; OrreVideo *video;
    uint64_t now,waits,last_wait;
    char order[128]; unsigned events,frames,valid;
    unsigned char rgba[64*32*4];
} VideoTest;
static VideoTest *state;
static OrrePreviewImage preview; static int preview_valid;
static uint64_t clock_ns(void *context) { return ((VideoTest *)context)->now; }
static void advance(void *context,uint64_t ns) { VideoTest *s=context; s->now+=ns; ++s->waits; s->last_wait=ns; }
static void event(char value) { if(state->events>=sizeof(state->order)) state->valid=0; else state->order[state->events++]=value; }
static void before(uint32_t count) {
    event('P');
    if(count!=VIGetRetraceCount() || state->runtime->interrupts ||
       OSGetCurrentContext()!=orre_guest_main(state->window,0x80010400,0x2c8) || orre_runtime_poll(state->runtime) ||
       orre_video_shutdown(state->video)) state->valid=0;
}
static void after(uint32_t count) { event('Q'); if(count!=VIGetRetraceCount() || state->runtime->interrupts) state->valid=0; }
static void present(void *context,const OrreVideoFrame *frame) {
    VideoTest *s=context; event('F'); ++s->frames;
    if(frame->width!=64 || frame->height!=32 || frame->stride!=128 ||
       !orre_xfb_to_rgba(frame,s->rgba,64*4,sizeof(s->rgba))) s->valid=0;
}
static void put16(unsigned char *p,uint16_t v) { p[0]=(unsigned char)(v>>8); p[1]=(unsigned char)v; }
static void mode(unsigned char *p,uint32_t tv) {
    memset(p,0,0x3c); orre_write_be32(p,tv); put16(p+4,64); put16(p+6,32); put16(p+8,32);
    put16(p+0xe,64); put16(p+0x10,32); orre_write_be32(p+0x14,1);
}
static void pattern(unsigned char *p) {
    static const unsigned char bars[8][3]={{235,128,128},{210,16,146},{170,166,16},{145,54,34},{106,202,222},{81,90,240},{41,240,110},{16,128,128}};
    for(unsigned y=0;y<32;++y) for(unsigned x=0;x<64;x+=2) {
        const unsigned char *c=bars[x/8]; unsigned char *q=p+y*128+x*2;
        q[0]=q[2]=c[0]; q[1]=c[1]; q[3]=c[2];
        if(y>=24) { q[0]=q[2]=(unsigned char)(16+x*219/62); q[1]=q[3]=128; }
    }
}
#ifdef ORRE_CONVERTED_VIDEO_PROBE
extern const OrreExtraImage orre_video_extra;
extern uint32_t orre_video_probe(void),orre_video_checks(void),orre_video_worker_stage(void);
static void *body(void *context) { *(uint32_t *)context=orre_video_probe(); return context; }
#endif
int orre_video_test_image(OrrePreviewImage *image) { if(!image || !preview_valid) return 0; *image=preview; return 1; }
int orre_video_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
    OrreGuestWindow window={0}; OrreRuntime runtime={0}; OrreDispatchState table={0};
    OrreVideo *video=NULL; OrreThreads *threads=NULL; OrreDiscBoot boot={0x80003100,0x80030000,0x81700000,0};
    VideoTest s={0}; s.window=&window; s.runtime=&runtime; s.valid=1; state=&s; preview_valid=0;
    char error[512]={0}; unsigned checks=0; int ok=0;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"画面更新/色変換の検証失敗：行%d %s",__LINE__,error); goto done; } ++checks; } while(0)
    unsigned char source[24]={16,128,235,128,81,90,81,240,0,0,0,0,41,240,41,110,145,54,145,34,0,0,0,0};
    unsigned char rgba[40]; memset(rgba,0xa5,sizeof(rgba));
    OrreVideoFrame frame={source,sizeof(source),4,2,12,0,0,0};
    CHECK(orre_xfb_to_rgba(&frame,rgba,20,sizeof(rgba)));
    CHECK(rgba[0]==0 && rgba[1]==0 && rgba[2]==0 && rgba[3]==255);
    CHECK(rgba[4]==255 && rgba[5]==255 && rgba[6]==255 && rgba[7]==255);
    CHECK(rgba[8]>=252 && rgba[9]<=2 && rgba[10]<=2 && rgba[11]==255);
    CHECK(rgba[20]<=2 && rgba[21]<=2 && rgba[22]>=252 && rgba[23]==255);
    CHECK(rgba[28]<=2 && rgba[29]>=252 && rgba[30]<=2 && rgba[31]==255);
    CHECK(rgba[16]==0xa5 && rgba[36]==0xa5);
    CHECK(!orre_xfb_to_rgba(&frame,rgba,15,sizeof(rgba))); CHECK(!orre_xfb_to_rgba(&frame,rgba,20,35));
    frame.size=19; CHECK(!orre_xfb_to_rgba(&frame,rgba,20,sizeof(rgba))); frame.size=sizeof(source);
    frame.width=3; CHECK(!orre_xfb_to_rgba(&frame,rgba,20,sizeof(rgba))); frame.width=4;
    frame.black=1; frame.yuyv=NULL; frame.size=0; CHECK(orre_xfb_to_rgba(&frame,rgba,20,sizeof(rgba)));
    CHECK(rgba[4]==0 && rgba[5]==0 && rgba[6]==0 && rgba[7]==255 && rgba[16]==0xa5);
    CHECK(!orre_xfb_to_rgba(&frame,rgba,SIZE_MAX,sizeof(rgba)));
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&s));
    CHECK(orre_runtime_set_wait(&runtime,advance,&s));
    void *original=orre_guest_main(&window,0x80010000,0x2c8); OSSetCurrentContext(original);
    OrreFunctionEntry entries[]={{0x80003100,(OrreNativeFunction)before,"pre-retrace",NULL,NULL},{0x80003104,(OrreNativeFunction)after,"post-retrace",NULL,NULL}};
    CHECK(orre_dispatch_bind(&table,&window,entries,2,NULL)); CHECK(orre_dispatch_set_current(&table));
    video=orre_video_bind(&runtime,&table,orre_guest_main(&window,0x80010c00,8),orre_guest_main(&window,0x80010400,0x2c8),1,present,&s,error,sizeof(error));
    s.video=video; CHECK(video!=NULL); CHECK(!orre_runtime_unbind(&runtime)); CHECK(!orre_runtime_wait(&runtime));
    unsigned char *rm=orre_guest_main(&window,0x80011000,0x3c),*fb1=orre_guest_main(&window,0x80020000,4096),*fb2=orre_guest_main(&window,0x80022000,4096);
    pattern(fb1); memset(fb2,128,4096); mode(rm,2); VIInit(); VIInit(); VIConfigure(rm); VISetBlack(0); VISetNextFrameBuffer(fb1);
    CHECK(VIGetNextFrameBuffer()==NULL && VIGetCurrentFrameBuffer()==NULL && VIGetRetraceCount()==0);
    CHECK(VISetPreRetraceCallback((void *)(uintptr_t)0x80003100)==NULL);
    CHECK(VISetPostRetraceCallback((void *)(uintptr_t)0x80003104)==NULL);
    VIFlush(); CHECK(VIGetNextFrameBuffer()==fb1 && VIGetCurrentFrameBuffer()==NULL);
    CHECK(orre_runtime_poll(&runtime)==0); CHECK(orre_runtime_wait(&runtime));
    CHECK(VIGetRetraceCount()==1 && VIGetCurrentFrameBuffer()==fb1 && s.frames==1 && s.valid);
    CHECK(!memcmp(s.order,"PFQ",3) && OSGetCurrentContext()==original && runtime.interrupts==1);
    CHECK(VIGetTvFormat()==0 && VIGetScanMode()==2 && VIGetNextField()==0 && VIGetDTVStatus()==1);
    VISetNextFrameBuffer(fb2); CHECK(VIGetNextFrameBuffer()==fb1); CHECK(orre_runtime_wait(&runtime));
    CHECK(VIGetCurrentFrameBuffer()==fb1); VIFlush(); CHECK(VIGetNextFrameBuffer()==fb2 && VIGetCurrentFrameBuffer()==fb1);
    CHECK(orre_runtime_wait(&runtime)); CHECK(VIGetCurrentFrameBuffer()==fb2);
    VISetBlack(1); CHECK(orre_runtime_wait(&runtime)); CHECK(s.rgba[0]>0);
    VIFlush(); CHECK(orre_runtime_wait(&runtime)); CHECK(s.rgba[0]==0 && s.rgba[1]==0 && s.rgba[3]==255);
    mode(rm,4); VIConfigure(rm); VISetBlack(0); VIFlush(); CHECK(VIGetTvFormat()==0);
    CHECK(orre_runtime_wait(&runtime)); CHECK(VIGetTvFormat()==1 && VIGetScanMode()==0 && VIGetNextField()==0);
    CHECK(orre_runtime_wait(&runtime)); CHECK(s.last_wait==20000000 && VIGetNextField()==1);
    uint32_t old_count=VIGetRetraceCount(); s.now+=500000000;
    CHECK(orre_runtime_poll(&runtime)==1 && VIGetRetraceCount()==old_count+1); CHECK(orre_runtime_poll(&runtime)==0);
    uint32_t address=0; void *old=VISetPreRetraceCallback(NULL);
    CHECK(orre_guest_logical(&window,old,&address) && address==0x80003100); old=VISetPostRetraceCallback(NULL);
    CHECK(orre_guest_logical(&window,old,&address) && address==0x80003104);
    unsigned events=s.events; CHECK(orre_runtime_wait(&runtime)); CHECK(s.events==events+1 && s.order[events]=='F');
    VISetPreRetraceCallback((void *)(uintptr_t)0x80003100); VISetPostRetraceCallback((void *)(uintptr_t)0x80003104);
    mode(rm,2); VIConfigure(rm); VISetNextFrameBuffer(fb1); VIFlush(); CHECK(orre_runtime_wait(&runtime));
    CHECK(s.valid && s.rgba[0]==255 && s.rgba[1]==255 && s.rgba[2]==255);
    preview.width=64; preview.height=32; memcpy(preview.rgba,s.rgba,sizeof(preview.rgba));
    CHECK(orre_video_shutdown(video)); video=NULL; CHECK(runtime.source_count==0 && runtime.dependents==0);
    CHECK(orre_runtime_unbind(&runtime)); orre_dispatch_set_current(NULL); orre_guest_window_close(&window);
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,orre_host_monotonic_ns,NULL));
    CHECK(orre_dispatch_bind(&table,&window,NULL,0,NULL));
    video=orre_video_bind(&runtime,&table,orre_guest_main(&window,0x80010c00,8),orre_guest_main(&window,0x80010400,0x2c8),0,NULL,NULL,error,sizeof(error)); CHECK(video!=NULL);
    uint64_t real_start=orre_host_monotonic_ns(NULL); VIInit(); CHECK(orre_runtime_wait(&runtime));
    CHECK(VIGetRetraceCount()==1 && orre_host_monotonic_ns(NULL)-real_start>=16000000);
    CHECK(orre_video_shutdown(video)); video=NULL; CHECK(orre_runtime_unbind(&runtime)); orre_guest_window_close(&window);
#ifdef ORRE_CONVERTED_VIDEO_PROBE
    s.now=s.waits=s.last_wait=0; s.events=s.frames=0; OrreExtraState extra={0};
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&s));
    CHECK(orre_runtime_set_wait(&runtime,advance,&s)); CHECK(orre_extra_load(&window,&orre_video_extra,&extra,error,sizeof(error)));
    CHECK(orre_dispatch_bind(&table,&window,NULL,0,&extra)); CHECK(orre_dispatch_set_current(&table));
    threads=orre_threads_bind(&runtime,&table,orre_guest_main(&window,0x80010000,0x318),orre_guest_main(&window,0x80010800,0x2c8),error,sizeof(error)); CHECK(threads!=NULL);
    rm=orre_guest_main(&window,0x80011000,0x3c); mode(rm,2); pattern(orre_guest_main(&window,0x80020000,4096)); memset(orre_guest_main(&window,0x80022000,4096),128,4096);
    video=orre_video_bind(&runtime,&table,orre_guest_main(&window,0x80010c00,8),orre_guest_main(&window,0x80010400,0x2c8),0,NULL,NULL,error,sizeof(error)); CHECK(video!=NULL);
    uint32_t result=999; void *returned=NULL; CHECK(orre_guest_stack_call(&window,body,&result,&returned,error,sizeof(error)));
    if(result) snprintf(error,sizeof(error),"変換済み画面更新試験の行%u、確認数%u",result,orre_video_checks());
    CHECK(result==0 && returned==&result); checks+=orre_video_checks();
    CHECK(orre_video_worker_stage()==1); CHECK(!orre_video_shutdown(video));
    CHECK(orre_threads_shutdown(threads,error,sizeof(error))); threads=NULL;
    CHECK(orre_video_worker_stage()==1 && window.thread_stack_leases==0);
    CHECK(orre_video_shutdown(video)); video=NULL; CHECK(orre_read_be32(orre_guest_main(&window,0x80010c00,8))==0);
    CHECK(orre_runtime_unbind(&runtime));
#endif
    ok=1; preview_valid=1;
    snprintf(message,capacity,"画面更新通知・バッファー切替・YUYV色変換・待機の寿命：%u項目成功。合成パターンを使用し、ゲームの3D描画は未実装です。",checks);
done:
    if(threads && !orre_threads_shutdown(threads,error,sizeof(error))) return 0;
    if(video) orre_video_shutdown(video);
    if(orre_runtime_active(&runtime)) orre_runtime_unbind(&runtime);
    orre_dispatch_set_current(NULL); orre_guest_window_close(&window); state=NULL; return ok;
#undef CHECK
}
#ifdef ORRE_VIDEO_TEST_STANDALONE
int main(void) {
    char message[2048]; for(unsigned i=0;i<2;++i) if(!orre_video_self_test(message,sizeof(message))) { puts(message); return 1; }
    puts(message); puts("同一プロセスで2回の画面更新・色変換・解放を確認しました。"); return 0;
}
#endif
