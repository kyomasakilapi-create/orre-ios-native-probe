#ifndef ORRE_RENDERER_BUNDLE_COMPAT_H
#define ORRE_RENDERER_BUNDLE_COMPAT_H
// 上流の素材バンドル読取を、ゲーム全体のcolo.hに依存せずコンパイルするための型と宣言。
#include <stddef.h>
#include <string.h>
typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;
void colo_log(const char *format,...);
#endif
