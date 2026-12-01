#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdio>
extern "C" int orre_xd_fifo_test(const char *,char *,size_t);
#ifdef ORRE_FIFO_SDK
#include "fifo_probe.h"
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
            unsigned char rgba[64*64*4]{};code=orre_fifo_device_test(argv[1],rgba,sizeof(rgba),message,sizeof(message));
            if(!code && (rgba[0]!=8||rgba[1]!=16||rgba[2]!=32||rgba[3]!=255)) {std::fputs("iPhone入口のFIFO画像が不一致です。\n",stderr);return 1;}
        } else
#endif
        code=orre_xd_fifo_test(argv[1],message,sizeof(message));std::puts(message);return code;
    }
}
