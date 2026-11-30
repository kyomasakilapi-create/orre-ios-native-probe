#include "game_gx_probe.h"
#include "gx_abi_compat.h"
#include "gx_internal.h"
#include "gl_funcs.h"
#include "sms_gx/gx_pc.h"
#include "mtl/glmtl.h"
extern "C" {
#include "guest_stack.h"
#include "extra_image.h"
extern const OrreExtraImage orre_game_gx_extra;
extern const uint32_t orre_game_identity_address;
void orre_game_gx_draw(void),orre_game_identity_reset(void);
unsigned orre_game_identity_calls(void);
int orre_sms_renderer_context_released(void);
}
#include <vector>
static int checks;
static char failure[1024];
#define CHECK(x) do {++checks;if(!(x)){std::snprintf(failure,sizeof(failure),"原作初期化/GX検査失敗 %d: %s",__LINE__,#x);std::fprintf(stderr,"%s\n",failure);return 1;}}while(0)
static uint32_t bits(float value) {uint32_t result;std::memcpy(&result,&value,4);return result;}
struct Initializer {OrreExtraState *state;char error[512];int result;};
static void *initialize(void *p) {auto *i=static_cast<Initializer*>(p);i->result=orre_extra_initialize(i->state,i->error,sizeof(i->error));return p;}
static void *draw(void *p) {orre_game_gx_draw();return p;}
static bool pixel(const std::vector<unsigned char>& image,int x,int y,int r,int g,int b,int tolerance=3) {
    const unsigned char *p=image.data()+(y*64+x)*4;
    if(std::abs(int(p[0])-r)>tolerance || std::abs(int(p[1])-g)>tolerance || std::abs(int(p[2])-b)>tolerance || p[3]!=255) {
        std::fprintf(stderr,"GX画素(%d,%d): %u,%u,%u,%u / 期待 %d,%d,%d,255\n",x,y,p[0],p[1],p[2],p[3],r,g,b);return false;
    }
    return true;
}
static bool save(const char *directory,const char *name,const std::vector<unsigned char>& image) {
    char path[2048];if(std::snprintf(path,sizeof(path),"%s/%s.rgba",directory,name)>=int(sizeof(path)))return false;
    FILE *file=std::fopen(path,"wb");if(!file)return false;
    bool ok=std::fwrite(image.data(),1,image.size(),file)==image.size();return std::fclose(file)==0 && ok;
}
static int cycle(const char *directory,unsigned char *preview,int round) {
    struct Lifetime {
        OrreGuestWindow window{};
        bool renderer=false;
        ~Lifetime() {
            if(renderer)GXPC_Shutdown();
            GXPC_SetAutoPresent(1);
            if(glmtl::active())glmtl::shutdown();
            if(orre_renderer_memory_active())orre_renderer_memory_release();
            orre_guest_window_close(&window);
        }
    } lifetime;
    auto& window=lifetime.window;OrreExtraState extra{};char error[512]{};void *returned=nullptr;
    CHECK(orre_guest_window_open(&window));CHECK(orre_renderer_memory_acquire(&window));
    CHECK(orre_game_gx_extra.constructor_count==1);
    CHECK(orre_extra_load(&window,&orre_game_gx_extra,&extra,error,sizeof(error)));
    auto *identity=static_cast<unsigned char*>(orre_guest_pointer(&window,orre_game_identity_address,48));CHECK(identity);
    for(int i=0;i<12;++i)CHECK(orre_read_be32(identity+i*4)==0);
    orre_game_identity_reset();Initializer init{&extra,{},0};
    CHECK(orre_guest_stack_call(&window,initialize,&init,&returned,error,sizeof(error)) && returned==&init && init.result);
    CHECK(orre_game_identity_calls()==1 && extra.phase==2);
    for(int i=0;i<12;++i)CHECK(orre_read_be32(identity+i*4)==bits(i==0||i==5||i==10?1.f:0.f));
    init.result=1;CHECK(orre_guest_stack_call(&window,initialize,&init,&returned,error,sizeof(error)) && !init.result && orre_game_identity_calls()==1);
    glmtl::InitInfo info{};CHECK(glmtl::init(info));lifetime.renderer=true;CHECK(GXPC_Init(glmtl::getProc,1));
    GLint masks[4]={};glGetIntegerv(GL_COLOR_WRITEMASK,masks);
    for(int i=0;i<4;++i)CHECK(masks[i]==GL_TRUE);
    GLint depthMask=-1;glGetIntegerv(GL_DEPTH_WRITEMASK,&depthMask);CHECK(depthMask==GL_TRUE);
    CHECK(GXInit(window.mem1+0x20000,0x10000));
    GXPC_SetAutoPresent(0); // この試験は画面を持たず、EFB/XFBの実画素を直接読む。
    GXSetViewport(0,0,64,64,0,1);GXSetScissor(0,0,64,64);GXSetCullMode(GX_CULL_NONE);
    GXSetZMode(GX_FALSE,GX_ALWAYS,GX_FALSE);GXSetDither(GX_FALSE);
    GXSetNumChans(1);GXSetChanCtrl(GX_COLOR0A0,GX_FALSE,GX_SRC_REG,GX_SRC_VTX,GX_LIGHT_NULL,GX_DF_NONE,GX_AF_NONE);
    GXSetNumTexGens(0);GXSetNumTevStages(1);GXSetTevOrder(GX_TEVSTAGE0,GX_TEXCOORD_NULL,GX_TEXMAP_NULL,GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0,GX_PASSCLR);GXSetAlphaCompare(GX_ALWAYS,0,GX_AOP_AND,GX_ALWAYS,0);
    GXSetCopyClear({8,16,32,255},0xffffff);GXSetDispCopySrc(0,0,64,64);GXSetDispCopyDst(64,64);GXSetDispCopyYScale(1);
    GXSetCopyFilter(GX_FALSE,nullptr,GX_FALSE,nullptr);GXSetDispCopyGamma(GX_GM_1_0);
    auto *xfb=window.mem1+0x10000;GXCopyDisp(xfb,GX_TRUE);
    std::vector<unsigned char> crop(64*64*4),copy(64*64*4);
    for(int move=0;move<2;++move) {
        if(move)orre_write_be32(identity+12,bits(8));
        float wrong[3][4]={{1,0,0,200},{0,1,0,0},{0,0,1,0}};GXLoadPosMtxImm(wrong,0);
        CHECK(orre_guest_stack_call(&window,draw,&window,&returned,error,sizeof(error)) && returned==&window);
        GXDrawDone();CHECK(gx::pipeIdle());
        for(int i=0;i<12;++i)CHECK(gx::g.xfMem[i]==orre_read_be32(identity+i*4));
        int width=0,height=0;GXPC_ReadEFB(nullptr,&width,&height);CHECK(width==640 && height==528);
        std::vector<unsigned char> efb(size_t(width)*height*4);GXPC_ReadEFB(efb.data(),&width,&height);
        for(int y=0;y<64;++y)std::memcpy(crop.data()+y*64*4,efb.data()+y*width*4,64*4);
        CHECK(pixel(crop,60,60,8,16,32,0));
        CHECK(pixel(crop,12+move*8,12,207,24,24));CHECK(pixel(crop,44+move*8,12,37,194,24));CHECK(pixel(crop,12+move*8,44,37,24,194));
        if(move)CHECK(pixel(crop,12,12,8,16,32,0));
        if(round==0)CHECK(save(directory,move?"game-gx-shifted":"game-gx-triangle",crop));
        GXCopyDisp(xfb,GX_TRUE);int cw=0,ch=0;CHECK(GXPC_ReadXFB(xfb,nullptr,&cw,&ch));CHECK(cw==64 && ch==64);
        CHECK(GXPC_ReadXFB(xfb,copy.data(),&cw,&ch));CHECK(crop==copy);
        GXPC_ReadEFB(efb.data(),&width,&height);CHECK(efb[0]==8 && efb[1]==16 && efb[2]==32 && efb[3]==255);
        if(!move && round==0)std::memcpy(preview,crop.data(),crop.size());
    }
    GXPC_Shutdown();lifetime.renderer=false;CHECK(orre_sms_renderer_context_released());GXPC_SetAutoPresent(1);glmtl::shutdown();CHECK(!glmtl::active());
    CHECK(orre_renderer_memory_release());orre_guest_window_close(&window);CHECK(!orre_guest_base && !window.reservation);
    return 0;
}
extern "C" int orre_game_gx_test_impl(const char *directory,unsigned char *rgba,size_t bytes,char *message,size_t capacity) {
    checks=0;failure[0]=0;if(!directory || !rgba || bytes!=64*64*4 || !message || !capacity)return 2;
        if(cycle(directory,rgba,0) || cycle(directory,rgba,1)){std::snprintf(message,capacity,"%s",failure);return 1;}
        std::snprintf(message,capacity,"原作初期化とGX描画：%d項目成功。固定版GSmtx初期化・合成頂点・行列変位・Metal実画素・EFB/XFBを確認。ゲーム全体の起動は未実装です。",checks);return 0;
}
