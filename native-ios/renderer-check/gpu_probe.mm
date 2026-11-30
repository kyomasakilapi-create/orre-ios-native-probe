#import <Metal/Metal.h>
#include "gpu_probe.h"
#include "synthetic_scene.h"
#include "guest_bridge.h"
#include "mtl/glmtl.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static int checks;
static char failure[1024];
#define CHECK(x) do {++checks; if(!(x)){std::snprintf(failure,sizeof(failure),"GPU検査失敗 %d: %s",__LINE__,#x); std::fprintf(stderr,"%s\n",failure); return 1;}}while(0)
static bool pixel(const std::vector<unsigned char>& data,int x,int y,int r,int g,int b,int tolerance) {
    const auto *p=data.data()+(y*64+x)*4;
    if(std::abs(int(p[0])-r)>tolerance || std::abs(int(p[1])-g)>tolerance || std::abs(int(p[2])-b)>tolerance || p[3]!=255) {
        std::fprintf(stderr,"画素(%d,%d): %u,%u,%u,%u / 期待 %d,%d,%d,255\n",x,y,p[0],p[1],p[2],p[3],r,g,b);
        return false;
    }
    return true;
}
static bool save(const char *directory,const char *name,const std::vector<unsigned char>& data) {
    char path[2048]; if(std::snprintf(path,sizeof(path),"%s/%s.rgba",directory,name)>=int(sizeof(path))) return false;
    FILE *file=std::fopen(path,"wb"); if(!file) return false;
    const bool ok=std::fwrite(data.data(),1,data.size(),file)==data.size(); return std::fclose(file)==0 && ok;
}
static int cycle(const char *directory,int round) {
    struct Lifetime {
        OrreGuestWindow window{};
        OrreSyntheticScene scene;
        ~Lifetime() {
            if(glmtl::active()) { scene.close(); glmtl::shutdown(); }
            if(orre_renderer_memory_active()) orre_renderer_memory_release();
            orre_guest_window_close(&window);
        }
    } lifetime;
    auto& window=lifetime.window; auto& scene=lifetime.scene;
    CHECK(orre_guest_window_open(&window)); CHECK(orre_renderer_memory_acquire(&window));
    glmtl::InitInfo info{}; CHECK(glmtl::init(info)); CHECK(glmtl::active());
    CHECK(scene.open());
    std::vector<unsigned char> rgba(64*64*4);
    CHECK(scene.draw(64,64,false)); CHECK(scene.read(rgba.data(),rgba.size(),64,64));
    CHECK(pixel(rgba,60,60,8,16,32,1));
    CHECK(pixel(rgba,12,12,207,24,24,3));
    CHECK(pixel(rgba,44,12,37,194,24,3));
    CHECK(pixel(rgba,12,44,37,24,194,3));
    if(round==0) CHECK(save(directory,"gpu-triangle",rgba));
    glmtl::present(); // drawableなしでも送信・待機・フレーム用poolを通す。
    CHECK(scene.draw(64,64,true)); CHECK(scene.read(rgba.data(),rgba.size(),64,64));
    CHECK(pixel(rgba,4,4,255,0,0,0)); CHECK(pixel(rgba,59,4,0,255,0,0));
    CHECK(pixel(rgba,4,59,0,0,255,0)); CHECK(pixel(rgba,59,59,255,255,255,0));
    if(round==0) CHECK(save(directory,"gpu-texture",rgba));
    glmtl::present(); scene.close(); scene.close(); glmtl::shutdown();
    CHECK(!glmtl::active()); CHECK(orre_renderer_memory_release());
    orre_guest_window_close(&window); CHECK(!window.reservation && !orre_guest_base);
    return 0;
}
extern "C" int orre_existing_gpu_test(const char *directory,char *message,size_t capacity) {
    checks=0; failure[0]=0;
    if(!directory || !message || !capacity) return 2;
    @autoreleasepool {
        id<MTLDevice> device=MTLCreateSystemDefaultDevice();
        if(!device) { std::snprintf(message,capacity,"Metal GPUなし：画素検証は未実施です。"); return 77; }
        std::printf("Metalデバイス：%s\n",device.name.UTF8String);
        if(cycle(directory,0) || cycle(directory,1)) {
            std::snprintf(message,capacity,"%s",failure[0]?failure:"GPU検証に失敗しました。"); return 1;
        }
        std::snprintf(message,capacity,"既存Metal GPU描画：%d項目成功。合成三角形/テクスチャーの実画素と終了・再初期化を確認。原作ゲームではありません。",checks);
        return 0;
    }
}
