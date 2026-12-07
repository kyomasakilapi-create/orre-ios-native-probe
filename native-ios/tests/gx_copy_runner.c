#include "gx_copy.h"
#include "gx_copy_test.h"
#include "video.h"
#include "xfb.h"
#include "os_context.h"
#include "guest_stack.h"
#include <stdio.h>
#include <string.h>
typedef struct { OrreGuestWindow *window; OrreRuntime *runtime; OrreGXCopy *gx; uint64_t now; unsigned done,sync,valid,chain,frames; uint16_t token; } Test;
static Test *state;
static OrrePreviewImage preview; static int preview_valid;
static uint64_t clock_ns(void *context) { return ((Test *)context)->now; }
static void wait_ns(void *context,uint64_t ns) { ((Test *)context)->now+=ns; }
static void done_callback(void) {
    ++state->done;
    if(state->runtime->interrupts || orre_runtime_poll(state->runtime) || orre_gx_copy_shutdown(state->gx) ||
       OSGetCurrentContext()!=orre_guest_main(state->window,0x80010400,ORRE_CONTEXT_SIZE)) state->valid=0;
    if(state->chain) { state->chain=0; GXSetDrawSync(0x55aa); }
}
static uint16_t emitted_token;
static void emit_sync(uint16_t token) { emitted_token=token; }
static void sync_callback(uint16_t token) { ++state->sync; state->token=token; if(GXReadDrawSync()!=token || state->runtime->interrupts) state->valid=0; }
static void present(void *context,const OrreVideoFrame *frame) {
    Test *s=context; ++s->frames; preview.width=frame->width; preview.height=frame->height;
    if(frame->width!=64 || frame->height!=32 || !orre_xfb_to_rgba(frame,preview.rgba,256,sizeof(preview.rgba))) s->valid=0;
}
static void put16(unsigned char *p,unsigned value) { p[0]=(unsigned char)(value>>8); p[1]=(unsigned char)value; }
static void make_pattern(unsigned char *pixels) {
    static const unsigned char colors[8][3]={{255,255,255},{255,255,0},{0,255,255},{0,255,0},{255,0,255},{255,0,0},{0,0,255},{0,0,0}};
    for(unsigned y=0;y<32;++y) for(unsigned x=0;x<64;++x) {
        unsigned char *p=pixels+(y*64+x)*4; memcpy(p,colors[x/8],3); p[3]=255;
        if(y>=24) p[0]=p[1]=p[2]=(unsigned char)(x*255/63);
    }
}
#ifdef ORRE_CONVERTED_GX_COPY_PROBE
extern const OrreExtraImage orre_gx_extra;
extern uint32_t orre_gx_copy_probe(void),orre_gx_copy_checks(void);
static void *body(void *context) { *(uint32_t *)context=orre_gx_copy_probe(); return context; }
#endif
int orre_gx_copy_test_image(OrrePreviewImage *image) { if(!image || !preview_valid) return 0; *image=preview; return 1; }
int orre_gx_copy_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
    OrreGuestWindow window={0}; OrreRuntime runtime={0}; OrreDispatchState table={0}; OrreGXCopy *gx=NULL; OrreVideo *video=NULL;
    OrreDiscBoot boot={0x80003100,0x80030000,0x81700000,0}; Test s={0}; s.window=&window; s.runtime=&runtime; s.valid=1; state=&s;
    unsigned char pixels[64*32*4]; char error[512]={0}; unsigned checks=0; int ok=0; preview_valid=0;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"EFBコピー/完了通知の検証失敗：行%d %s",__LINE__,error); goto done; } ++checks; } while(0)
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&s));
    CHECK(orre_runtime_set_wait(&runtime,wait_ns,&s));
    void *context=orre_guest_main(&window,0x80010000,ORRE_CONTEXT_SIZE); OSSetCurrentContext(context);
    OrreFunctionEntry entries[]={{0x80003100,(OrreNativeFunction)done_callback,"draw-done",NULL,NULL},{0x80003104,(OrreNativeFunction)sync_callback,"draw-sync",NULL,NULL}};
    CHECK(orre_dispatch_bind(&table,&window,entries,2,NULL)); CHECK(orre_dispatch_set_current(&table));
    CHECK(!orre_gx_copy_bind(&runtime,&table,63,32,context,error,sizeof(error)));
    gx=orre_gx_copy_bind(&runtime,&table,64,32,orre_guest_main(&window,0x80010400,ORRE_CONTEXT_SIZE),error,sizeof(error)); s.gx=gx;
    CHECK(gx!=NULL); CHECK(!orre_runtime_unbind(&runtime));
    CHECK(!orre_gx_copy_bind(&runtime,&table,64,32,context,error,sizeof(error)));
    make_pattern(pixels); CHECK(orre_gx_copy_upload(gx,pixels,256,sizeof(pixels)));
    CHECK(!orre_gx_copy_upload(gx,pixels,255,sizeof(pixels))); CHECK(!orre_gx_copy_upload(gx,pixels,256,sizeof(pixels)-1));
    CHECK(!orre_gx_copy_upload(gx,pixels,SIZE_MAX,sizeof(pixels)));
    unsigned char *fb=orre_guest_main(&window,0x80020000,8192),*out=orre_guest_main(&window,0x80011000,32);
    GXSetDispCopySrc(0,0,64,32); GXSetDispCopyDst(64,32); CHECK(GXSetDispCopyYScale(1.0f)==32);
    memset(fb,0xa5,8192); CHECK(!orre_gx_copy_display(gx,fb+1,0,error,sizeof(error)));
    CHECK(!orre_gx_copy_display(gx,(void *)(uintptr_t)0x81ffffe0,0,error,sizeof(error)));
    CHECK(fb[0]==0xa5 && fb[1]==0xa5); GXCopyDisp(fb,0);
    CHECK(fb[0]==235 && fb[1]==128 && fb[2]==235 && fb[3]==128);
    CHECK(fb[80]==81 && fb[81]==90 && fb[83]==240);
    CHECK(fb[96]==41 && fb[97]==240 && fb[99]==110);
    CHECK(fb[112]==16 && fb[113]==128 && fb[115]==128);
    CHECK(fb[4096]==0xa5); GXPeekARGB(0,0,out); CHECK(orre_read_be32(out)==0xffffffffu);
    colo_GXSetCopyClear(0x10203040u,0x123456); GXCopyDisp(fb,1);
    CHECK(fb[0]==235); GXPeekARGB(0,0,out); GXPeekZ(0,0,out+4);
    CHECK(orre_read_be32(out)==0x40102030u && orre_read_be32(out+4)==0x123456);
    CHECK(orre_gx_copy_upload(gx,pixels,256,sizeof(pixels)));
    GXSetDispCopySrc(8,4,16,2); GXSetDispCopyDst(64,2); memset(fb,0xa5,256); GXCopyDisp(fb,1);
    CHECK(fb[0]==210 && fb[1]==16 && fb[3]==146); CHECK(fb[32]==0xa5 && fb[127]==0xa5 && fb[160]==0xa5);
    GXPeekARGB(8,4,out); CHECK(orre_read_be32(out)==0x40102030u); GXPeekARGB(7,4,out); CHECK(orre_read_be32(out)==0xffffffffu);
    GXSetDispCopySrc(0,0,64,32); GXSetDispCopyDst(64,31); CHECK(!orre_gx_copy_display(gx,fb,0,error,sizeof(error))); GXSetDispCopyDst(64,32);
    GXSetDispCopyGamma(1); CHECK(!orre_gx_copy_display(gx,fb,0,error,sizeof(error))); GXSetDispCopyGamma(0);
    GXSetDispCopyFrame2Field(1); CHECK(!orre_gx_copy_display(gx,fb,0,error,sizeof(error))); GXSetDispCopyFrame2Field(0);
    memset(out,6,24); GXSetCopyFilter(1,out,0,NULL); CHECK(!orre_gx_copy_display(gx,fb,0,error,sizeof(error))); GXSetCopyFilter(0,NULL,0,NULL);
    /* 同じ画素対へ上赤・中緑・下青を配置。上下各1/4、中1/2の既知フィルター。 */
    for(unsigned x=0;x<2;++x) { GXPokeARGB((uint16_t)x,0,0xffff0000); GXPokeARGB((uint16_t)x,1,0xff00ff00); GXPokeARGB((uint16_t)x,2,0xff0000ff); }
    unsigned char coefficients[7]={8,8,10,12,10,8,8}; memcpy(out,coefficients,7); GXSetCopyFilter(0,NULL,1,out); GXSetCopyClamp(3); GXCopyDisp(fb,0);
    CHECK(fb[128]>=102 && fb[128]<=104); CHECK(fb[129]>=109 && fb[129]<=111 && fb[131]>=104 && fb[131]<=106);
    GXSetCopyFilter(0,NULL,0,NULL); GXPokeARGB(0,0,0x80123456); GXPokeZ(0,0,0x654321); GXPeekARGB(0,0,out); GXPeekZ(0,0,out+4);
    CHECK(orre_read_be32(out)==0x80123456 && orre_read_be32(out+4)==0x654321);
    CHECK(GXSetDrawDoneCallback((void *)(uintptr_t)0x80003100)==NULL); CHECK(GXSetDrawSyncCallback((void *)(uintptr_t)0x80003104)==NULL);
    int32_t saved=OSDisableInterrupts(); GXSetDrawSync(0x1234); GXSetDrawDone(); GXFlush(); GXPixModeSync();
    CHECK(s.sync==0 && s.done==0 && GXReadDrawSync()==0); OSRestoreInterrupts(saved);
    CHECK(s.valid && s.sync==1 && s.done==1 && s.token==0x1234 && runtime.pending==0);
    CHECK(OSGetCurrentContext()==context && runtime.interrupts==1);
    s.chain=1; GXSetDrawDone(); CHECK(orre_runtime_poll(&runtime)==1); CHECK(s.done==2 && s.sync==1 && runtime.pending==1);
    CHECK(orre_runtime_poll(&runtime)==1 && s.sync==2 && s.token==0x55aa); GXDrawDone(); CHECK(s.done==3 && s.valid);
    saved=OSDisableInterrupts(); GXDrawDone(); CHECK(s.done==4 && runtime.interrupts==0); OSRestoreInterrupts(saved);
    orre_gx_copy_set_sync_backend(gx, emit_sync);
    saved=OSDisableInterrupts();
    GXSetDrawSync(0xffff);
    CHECK(emitted_token==0xffff && GXReadDrawSync()==0 && s.sync==2);
    orre_gx_copy_gpu_sync(emitted_token);
    GXSetDrawSync(1);
    CHECK(emitted_token==1 && GXReadDrawSync()==0xffff && s.sync==2);
    orre_gx_copy_gpu_sync(emitted_token);
    CHECK(GXReadDrawSync()==1 && s.sync==2);
    OSRestoreInterrupts(saved);
    CHECK(s.sync==4 && s.token==1 && s.valid && GXReadDrawSync()==1);
    saved=OSDisableInterrupts();
    for (unsigned i=0; i<ORRE_EVENT_LIMIT*2; ++i)
        orre_gx_copy_gpu_sync((uint16_t)(100+i));
    CHECK(runtime.pending==1 && s.sync==4 && GXReadDrawSync()==100+ORRE_EVENT_LIMIT*2-1);
    OSRestoreInterrupts(saved);
    CHECK(runtime.pending==0 && s.sync==4+ORRE_EVENT_LIMIT*2 &&
          s.token==100+ORRE_EVENT_LIMIT*2-1 && s.valid);

    orre_gx_copy_set_sync_backend(gx, NULL);
    uint32_t address; CHECK(orre_guest_logical(&window,GXSetDrawDoneCallback(NULL),&address) && address==0x80003100);
    CHECK(orre_guest_logical(&window,GXSetDrawSyncCallback(NULL),&address) && address==0x80003104);
    GXSetDrawDone(); GXFlush(); CHECK(s.done==4 && runtime.pending==0);
    make_pattern(pixels); CHECK(orre_gx_copy_upload(gx,pixels,256,sizeof(pixels))); GXCopyDisp(fb,0);
    video=orre_video_bind(&runtime,&table,orre_guest_main(&window,0x80010c00,8),orre_guest_main(&window,0x80010800,ORRE_CONTEXT_SIZE),0,present,&s,error,sizeof(error));
    CHECK(video!=NULL); unsigned char *mode=orre_guest_main(&window,0x80012000,60); memset(mode,0,60); orre_write_be32(mode,2);
    put16(mode+4,64); put16(mode+6,32); put16(mode+8,32); put16(mode+14,64); put16(mode+16,32);
    VIInit(); VIConfigure(mode); VISetBlack(0); VISetNextFrameBuffer(fb); VIFlush(); CHECK(orre_runtime_wait(&runtime));
    CHECK(s.valid && s.frames==1 && preview.rgba[0]==255 && preview.rgba[3]==255);
    CHECK(preview.rgba[56*4]==0 && preview.rgba[56*4+1]==0 && preview.rgba[56*4+2]==0);
    CHECK(orre_video_shutdown(video)); video=NULL;
    GXSetDrawSync(0xbeef); GXSetDrawDone(); CHECK(runtime.pending==2); CHECK(orre_gx_copy_shutdown(gx)); gx=NULL;
    CHECK(runtime.pending==0 && runtime.dependents==0); CHECK(orre_runtime_unbind(&runtime)); orre_dispatch_set_current(NULL); orre_guest_window_close(&window);
#ifdef ORRE_CONVERTED_GX_COPY_PROBE
    OrreExtraState extra={0}; CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&s));
    CHECK(orre_extra_load(&window,&orre_gx_extra,&extra,error,sizeof(error))); CHECK(orre_dispatch_bind(&table,&window,NULL,0,&extra)); CHECK(orre_dispatch_set_current(&table));
    OSSetCurrentContext(orre_guest_main(&window,0x80010000,ORRE_CONTEXT_SIZE));
    gx=orre_gx_copy_bind(&runtime,&table,64,32,orre_guest_main(&window,0x80010400,ORRE_CONTEXT_SIZE),error,sizeof(error)); CHECK(gx!=NULL);
    uint32_t result=0; void *returned=NULL; CHECK(orre_guest_stack_call(&window,body,&result,&returned,error,sizeof(error)));
    if(result) snprintf(error,sizeof(error),"変換済みGXコピー試験の行%u、確認数%u",result,orre_gx_copy_checks());
    CHECK(result==0 && returned==&result); checks+=orre_gx_copy_checks(); CHECK(orre_gx_copy_shutdown(gx)); gx=NULL; CHECK(orre_runtime_unbind(&runtime));
#endif
    ok=1; preview_valid=1;
    snprintf(message,capacity,"EFBからXFBへの等倍コピー・色/深度クリア・遅延完了通知・VI接続：%u項目成功。原作の頂点・テクスチャー・3D描画は未実装です。",checks);
done:
    if(video) orre_video_shutdown(video);
    if(gx) orre_gx_copy_shutdown(gx);
    if(orre_runtime_active(&runtime)) orre_runtime_unbind(&runtime);
    orre_dispatch_set_current(NULL); orre_guest_window_close(&window); state=NULL; return ok;
#undef CHECK
}
#ifdef ORRE_GX_COPY_TEST_STANDALONE
int main(void) { char message[2048]; for(unsigned i=0;i<2;++i) if(!orre_gx_copy_self_test(message,sizeof(message))) { puts(message); return 1; } puts(message); puts("同一プロセスで2回のコピー・通知・解放を確認しました。"); return 0; }
#endif
