#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdio>
extern "C" int orre_xd_fifo_test(const char *,char *,size_t);
#ifdef ORRE_FIFO_SDK
#include "fifo_probe.h"
#include "guest_bridge.h"
extern "C" {
#include "runtime_core.h"
}
#include <string>
extern const char *orre_fifo_sdk_test_mode;
#endif
int main(int argc,char **argv) {
    if(argc!=2 && argc!=3)return 2;
#ifdef ORRE_FIFO_SDK
    if(argc==3)orre_fifo_sdk_test_mode=argv[2];
#else
    if(argc==3)return 2;
#endif
    @autoreleasepool {
        if(!MTLCreateSystemDefaultDevice()){std::puts("Metal GPUなし。XD FIFOは未実施です。");return 77;}
        char message[2048]{};int code;
#ifdef ORRE_FIFO_SDK
        if(argc==2) {
            unsigned char rgba[64*64*4]{};
            std::string missing=std::string(argv[1])+"/intentional-missing-directory";
            int failed=orre_fifo_device_test(missing.c_str(),rgba,sizeof(rgba),message,sizeof(message));
            if(failed==0||orre_guest_base||orre_renderer_memory_active()||orre_runtime_current()) {std::fputs("FIFO失敗後に所有資源が残りました。\n",stderr);return 1;}
            std::puts("FIFO失敗後再初期化：成功");
            code=orre_fifo_device_test(argv[1],rgba,sizeof(rgba),message,sizeof(message));
            if(!code && (rgba[0]!=8||rgba[1]!=16||rgba[2]!=32||rgba[3]!=255)) {std::fputs("iPhone入口のFIFO画像が不一致です。\n",stderr);return 1;}
        } else
#endif
        code=orre_xd_fifo_test(argv[1],message,sizeof(message));std::puts(message);return code;
    }
}
