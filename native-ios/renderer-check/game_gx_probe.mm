#import <Metal/Metal.h>
#include "game_gx_probe.h"
#include <cstdio>
extern "C" int orre_game_gx_test_impl(const char *,unsigned char *,size_t,char *,size_t);
// Objective-CのBOOLとゲームSDKのBOOLは型が異なるため、ここへゲーム用ヘッダーを入れない。
extern "C" int orre_game_gx_test(const char *directory,unsigned char *rgba,size_t bytes,char *message,size_t capacity) {
    if(!directory || !rgba || bytes!=64*64*4 || !message || !capacity)return 2;
    @autoreleasepool {
        id<MTLDevice> device=MTLCreateSystemDefaultDevice();
        if(!device){std::snprintf(message,capacity,"Metal GPUなし：原作初期化/GX描画は未実施です。");return 77;}
        std::printf("原作初期化/GX Metalデバイス：%s\n",device.name.UTF8String);
        return orre_game_gx_test_impl(directory,rgba,bytes,message,capacity);
    }
}
