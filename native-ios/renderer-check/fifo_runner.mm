#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdio>
extern "C" int orre_xd_fifo_test(const char *,char *,size_t);
#ifdef ORRE_FIFO_SDK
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
        char message[2048]{};int code=orre_xd_fifo_test(argv[1],message,sizeof(message));std::puts(message);return code;
    }
}
