#include "gx_geometry.h"
#include "gx_geometry_test.h"
#include "gx_copy.h"
#include "os_context.h"
#include "guest_stack.h"
#include "video.h"
#include "xfb.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    OrreGXGeometry *geometry; OrreGXCopy *copy; uint64_t now;
    OrreGXVertex last[24],previous[24]; size_t count; unsigned calls,valid,raster,frames;
} Test;
static OrrePreviewImage preview; static int preview_valid;
static uint64_t clock_ns(void *context) { return ((Test *)context)->now; }
static void wait_ns(void *context,uint64_t ns) { ((Test *)context)->now+=ns; }
static double edge(const OrreGXVertex *a,const OrreGXVertex *b,double x,double y) { return (b->position[0]-a->position[0])*(y-a->position[1])-(b->position[1]-a->position[1])*(x-a->position[0]); }
/* 試験専用の画面座標による参照描画。原作の行列・クリップ・TEVやGPUの代用品として結合しない。 */
static void reference_triangle(const OrreGXVertex *v) {
    double area=edge(v,v+1,v[2].position[0],v[2].position[1]); if(area==0) return;
    for(unsigned y=0;y<32;++y) for(unsigned x=0;x<64;++x) {
        double w[3]={edge(v+1,v+2,x+.5,y+.5)/area,edge(v+2,v,x+.5,y+.5)/area,edge(v,v+1,x+.5,y+.5)/area};
        if(w[0]<0 || w[1]<0 || w[2]<0) continue;
        uint32_t rgba=0;
        for(unsigned c=0;c<4;++c) {
            double value=0; for(unsigned i=0;i<3;++i) value+=w[i]*v[i].rgba[c];
            unsigned byte=value<=0 ? 0 : value>=255 ? 255 : (unsigned)(value+.5); rgba=rgba<<8|byte;
        }
        GXPokeARGB((uint16_t)x,(uint16_t)y,rgba>>8|rgba<<24);
    }
}
static int triangles(void *context,const OrreGXVertex *vertices,size_t count,char *error,size_t capacity) {
    Test *s=context;
    if(count>24 || count%3) { snprintf(error,capacity,"試験の三角形数が不正です。"); return 0; }
    if(orre_gx_geometry_shutdown(s->geometry) || orre_gx_geometry_reset(s->geometry) || orre_gx_geometry_ready()) s->valid=0;
    memcpy(s->previous,s->last,s->count*sizeof(*vertices));
    memcpy(s->last,vertices,count*sizeof(*vertices)); s->count=count; ++s->calls;
    if(s->raster) for(size_t i=0;i<count;i+=3) reference_triangle(vertices+i);
    return 1;
}
static void present(void *context,const OrreVideoFrame *frame) {
    Test *s=context; ++s->frames; preview.width=frame->width; preview.height=frame->height;
    if(frame->width!=64 || frame->height!=32 || !orre_xfb_to_rgba(frame,preview.rgba,256,sizeof(preview.rgba))) s->valid=0;
}
static void put16(unsigned char *p,unsigned value) { p[0]=(unsigned char)(value>>8); p[1]=(unsigned char)value; }
static void put_float(unsigned char *p,float value) { uint32_t bits; memcpy(&bits,&value,4); orre_write_be32(p,bits); }
static size_t packet(unsigned char *p,unsigned op,unsigned count) {
    p[0]=(unsigned char)op; put16(p+1,count);
    for(unsigned i=0;i<count;++i) { unsigned char *v=p+3+i*16; put_float(v,(float)i); put_float(v+4,(float)(i+1)); put_float(v+8,.5f); orre_write_be32(v+12,0xff0000ffu+i*0x10000); }
    return 3+count*16;
}
static void pipe_float(float value) { uint32_t word; memcpy(&word,&value,4); colo_wgpipe_i32(word); }
static void direct_vertex(float x,float y,uint32_t rgba) { pipe_float(x); pipe_float(y); pipe_float(.5f); colo_wgpipe_i32(rgba); }
#ifdef ORRE_CONVERTED_GX_GEOMETRY_PROBE
extern const OrreExtraImage orre_geometry_extra;
extern uint32_t orre_gx_geometry_probe(void),orre_gx_geometry_checks(void);
static void *body(void *context) { *(uint32_t *)context=orre_gx_geometry_probe(); return context; }
#endif
int orre_gx_geometry_test_image(OrrePreviewImage *image) { if(!image || !preview_valid) return 0; *image=preview; return 1; }
int orre_gx_geometry_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
    OrreGuestWindow window={0}; OrreRuntime runtime={0}; OrreDispatchState table={0}; OrreVideo *video=NULL; OrreGXCopy *copy=NULL; OrreGXGeometry *geometry=NULL;
    Test s={0}; s.valid=1; OrreDiscBoot boot={0x80003100,0x80030000,0x81700000,0}; char error[512]={0}; unsigned checks=0; int ok=0; preview_valid=0;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"頂点読取の検証失敗：行%d %s",__LINE__,geometry ? orre_gx_geometry_error(geometry) : error); goto done; } ++checks; } while(0)
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&s)); CHECK(orre_runtime_set_wait(&runtime,wait_ns,&s));
    CHECK(orre_dispatch_bind(&table,&window,NULL,0,NULL)); CHECK(orre_dispatch_set_current(&table)); OSSetCurrentContext(orre_guest_main(&window,0x80010000,ORRE_CONTEXT_SIZE));
    CHECK(!orre_gx_geometry_bind(NULL,triangles,&s,error,sizeof(error)));
    geometry=orre_gx_geometry_bind(&runtime,triangles,&s,error,sizeof(error)); s.geometry=geometry; CHECK(geometry!=NULL); CHECK(!orre_runtime_unbind(&runtime));
    CHECK(!orre_gx_geometry_bind(&runtime,triangles,&s,error,sizeof(error))); GXClearVtxDesc(); GXSetVtxDesc(9,1); GXSetVtxDesc(11,1);
    unsigned char data[128]; size_t size=packet(data,0x90,3);
    CHECK(orre_gx_geometry_feed(geometry,data,1)); CHECK(s.calls==0 && !orre_gx_geometry_ready()); CHECK(!orre_gx_geometry_shutdown(geometry));
    CHECK(orre_gx_geometry_feed(geometry,data+1,size-2)); CHECK(s.calls==0); CHECK(orre_gx_geometry_feed(geometry,data+size-1,1));
    CHECK(s.calls==1 && s.count==3 && s.valid && orre_gx_geometry_ready()); CHECK(s.last[2].position[0]==2 && s.last[2].position[2]==.5f && s.last[0].rgba[0]==255);
    for(unsigned op=0x80;op<=0xa0;op+=8) {
        if(op==0x88) continue;
        size=packet(data,op,op==0x90 ? 3 : 4); CHECK(orre_gx_geometry_feed(geometry,data,size));
        CHECK(s.count==(op==0x90 ? 3u : 6u));
        if(op==0x98) CHECK(s.last[3].position[0]==2 && s.last[4].position[0]==1 && s.last[5].position[0]==3);
        if(op==0xa0 || op==0x80) CHECK(s.last[3].position[0]==0 && s.last[4].position[0]==2 && s.last[5].position[0]==3);
    }
    unsigned before=s.calls; size=packet(data,0x90,3); orre_write_be32(data+3+16,0x7fc00000u);
    CHECK(!orre_gx_geometry_feed(geometry,data,size)); CHECK(s.calls==before && !orre_gx_geometry_ready()); CHECK(!orre_gx_geometry_feed(geometry,data,0)); CHECK(orre_gx_geometry_reset(geometry));
    unsigned char unsupported=0x61; CHECK(!orre_gx_geometry_feed(geometry,&unsupported,1)); CHECK(s.calls==before); CHECK(orre_gx_geometry_reset(geometry));
    unsigned char wrong_count[3]={0x90,0,4}; CHECK(!orre_gx_geometry_feed(geometry,wrong_count,3)); CHECK(orre_gx_geometry_reset(geometry));
    /* 累進的な命令列：前の命令だけを保持し、不正な後の命令は描画しない。 */
    size=packet(data,0x90,3); data[size]=0x08; CHECK(!orre_gx_geometry_feed(geometry,data,size+1)); CHECK(s.calls==before+1); CHECK(orre_gx_geometry_reset(geometry));
    /* 符号付き固定小数点と、インデックス8/16によるBE配列参照。 */
    unsigned char *positions=orre_guest_main(&window,0x80012000,64),*colors=orre_guest_main(&window,0x80012100,64);
    for(unsigned i=0;i<3;++i) { positions[i*3]=(unsigned char)(252+i*2); positions[i*3+1]=(unsigned char)(i*2); positions[i*3+2]=0xcc; orre_write_be32(colors+i*5,0xff0000ffu+i*0x10000); colors[i*5+4]=0xdd; }
    GXSetVtxDesc(9,2); GXSetVtxDesc(11,3); GXSetVtxAttrFmt(3,9,0,1,1); GXSetVtxAttrFmt(3,11,1,5,0); GXSetArray(9,positions,3); GXSetArray(11,colors,5);
    GXBegin(0x90,3,3); for(unsigned i=0;i<3;++i) { colo_wgpipe_i8((uint8_t)(2-i)); colo_wgpipe_i16((uint16_t)i); } GXEnd();
    CHECK(s.last[0].position[0]==0 && s.last[1].position[0]==-1 && s.last[2].position[0]==-2 && s.last[2].position[2]==0);
    CHECK(s.last[0].rgba[0]==255 && s.last[1].rgba[1]==1 && s.last[2].rgba[1]==2);
    GXSetArray(9,orre_guest_main(&window,0x81fffffe,1),16); unsigned char indexed[12]={0x93,0,3,0,0,0,1,0,1,2,0,2}; before=s.calls;
    CHECK(!orre_gx_geometry_feed(geometry,indexed,sizeof(indexed))); CHECK(s.calls==before); CHECK(orre_gx_geometry_reset(geometry));
    GXSetVtxDesc(9,1); GXSetVtxDesc(11,1); GXSetVtxAttrFmt(0,9,0,3,1); GXSetVtxAttrFmt(0,11,0,0,0);
    GXBegin(0x90,0,3); for(unsigned i=0;i<3;++i) { colo_wgpipe_i16((uint16_t)(0xfffcu+i*2)); colo_wgpipe_i16(2); colo_wgpipe_i16(0xf800); } GXEnd();
    CHECK(s.last[0].position[0]==-2 && s.last[2].position[0]==0 && s.last[2].position[1]==1); CHECK(s.last[0].rgba[0]==255 && s.last[0].rgba[1]==0 && s.last[0].rgba[3]==255);
    for(unsigned type=1;type<=5;++type) {
        GXSetVtxAttrFmt(0,11,1,type,0); GXBegin(0x90,0,3);
        for(unsigned i=0;i<3;++i) { colo_wgpipe_i16(2); colo_wgpipe_i16(4); if(type==1 || type==4) { colo_wgpipe_i8(255); colo_wgpipe_i16(65535); } else if(type==3) colo_wgpipe_i16(65535); else colo_wgpipe_i32(0xffffffffu); }
        GXEnd(); CHECK(s.last[0].rgba[0]==255 && s.last[0].rgba[1]==255 && s.last[0].rgba[2]==255 && s.last[0].rgba[3]==255);
    }
    GXSetVtxAttrFmt(0,9,1,4,0); GXSetVtxAttrFmt(0,11,1,5,0);
    unsigned char *list=orre_guest_main(&window,0x80020000,128); size=packet(list,0x90,3); memset(list+size,0,128-size); before=s.calls;
    GXCallDisplayList(list,128); CHECK(s.calls==before+1 && orre_gx_geometry_ready());
    /* 参照描画と前工程のEFB/XFB/VIの経路。実ゲームの行列やTEVは使用しない。 */
    copy=orre_gx_copy_bind(&runtime,&table,64,32,orre_guest_main(&window,0x80010400,ORRE_CONTEXT_SIZE),error,sizeof(error)); s.copy=copy; CHECK(copy!=NULL);
    colo_GXSetCopyClear(0x101820ff,0xffffff); GXCopyDisp(list,1); s.raster=1;
    GXBegin(0x90,0,3); direct_vertex(2,2,0xff0000ff); direct_vertex(60,2,0x00ff00ff); direct_vertex(2,30,0x0000ffff); GXEnd();
    unsigned char *out=orre_guest_main(&window,0x80012200,32); GXPeekARGB(3,3,out); CHECK(out[1]>220 && out[2]<25 && out[3]<25);
    GXPeekARGB(63,31,out); CHECK(orre_read_be32(out)==0xff101820); GXCopyDisp(list,0);
    video=orre_video_bind(&runtime,&table,orre_guest_main(&window,0x80010c00,8),orre_guest_main(&window,0x80010800,ORRE_CONTEXT_SIZE),0,present,&s,error,sizeof(error)); CHECK(video!=NULL);
    unsigned char *mode=orre_guest_main(&window,0x80012300,60); memset(mode,0,60); orre_write_be32(mode,2); put16(mode+4,64); put16(mode+6,32); put16(mode+8,32); put16(mode+14,64); put16(mode+16,32);
    VIInit(); VIConfigure(mode); VISetBlack(0); VISetNextFrameBuffer(list); VIFlush(); CHECK(orre_runtime_wait(&runtime)); CHECK(s.valid && s.frames==1 && preview.rgba[(3*64+3)*4]>210);
    CHECK(orre_video_shutdown(video)); video=NULL; s.raster=0;
    unsigned char start=0x90; CHECK(orre_gx_geometry_feed(geometry,&start,1)); CHECK(!orre_gx_copy_display(copy,list,0,error,sizeof(error))); CHECK(!orre_gx_geometry_shutdown(geometry)); CHECK(orre_gx_geometry_reset(geometry));
    CHECK(orre_gx_geometry_shutdown(geometry)); geometry=NULL; CHECK(orre_gx_copy_shutdown(copy)); copy=NULL; CHECK(orre_runtime_unbind(&runtime)); orre_dispatch_set_current(NULL); orre_guest_window_close(&window);
#ifdef ORRE_CONVERTED_GX_GEOMETRY_PROBE
    OrreExtraState extra={0}; CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&s));
    CHECK(orre_extra_load(&window,&orre_geometry_extra,&extra,error,sizeof(error))); CHECK(orre_dispatch_bind(&table,&window,NULL,0,&extra)); CHECK(orre_dispatch_set_current(&table));
    geometry=orre_gx_geometry_bind(&runtime,triangles,&s,error,sizeof(error)); s.geometry=geometry; CHECK(geometry!=NULL); before=s.calls;
    uint32_t result=0; void *returned=NULL; CHECK(orre_guest_stack_call(&window,body,&result,&returned,error,sizeof(error)));
    CHECK(result==0 && returned==&result); checks+=orre_gx_geometry_checks(); CHECK(s.calls==before+2 && s.count==6 && s.valid);
    CHECK(s.previous[1].position[0]==60 && s.previous[1].position[1]==2 && s.previous[1].position[2]==.5f);
    CHECK(s.previous[0].rgba[0]==255 && s.previous[1].rgba[1]==255 && s.previous[2].rgba[2]==255);
    CHECK(s.last[0].position[0]==4 && s.last[5].position[1]==8 && s.last[5].rgba[3]==255);
    CHECK(orre_gx_geometry_shutdown(geometry)); geometry=NULL; CHECK(orre_runtime_unbind(&runtime));
#endif
    ok=1; preview_valid=1;
    snprintf(message,capacity,"頂点位置・色・直接/配列参照・分割命令・三角形展開：%u項目成功。合成頂点を参照描画。原作の行列・TEV・テクスチャー・3D描画は未実装です。",checks);
done:
    if(video) orre_video_shutdown(video);
    if(geometry) { orre_gx_geometry_reset(geometry); orre_gx_geometry_shutdown(geometry); }
    if(copy) orre_gx_copy_shutdown(copy);
    if(orre_runtime_active(&runtime)) orre_runtime_unbind(&runtime);
    orre_dispatch_set_current(NULL); orre_guest_window_close(&window); return ok;
#undef CHECK
}
#ifdef ORRE_GX_GEOMETRY_TEST_STANDALONE
int main(void) { char message[2048]; for(unsigned i=0;i<2;++i) if(!orre_gx_geometry_self_test(message,sizeof(message))) { puts(message); return 1; } puts(message); puts("同一プロセスで2回の頂点読取・描画・解放を確認しました。"); return 0; }
#endif
