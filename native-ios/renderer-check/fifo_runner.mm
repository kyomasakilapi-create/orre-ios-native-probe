#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdio>
extern "C" int orre_xd_fifo_test(const char *,char *,size_t);
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    @autoreleasepool {
        if(!MTLCreateSystemDefaultDevice()){std::puts("Metal GPUなし。XD FIFOは未実施です。");return 77;}
        char message[2048]{};int code=orre_xd_fifo_test(argv[1],message,sizeof(message));std::puts(message);return code;
    }
}
