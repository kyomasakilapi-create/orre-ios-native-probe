#ifndef ORRE_EXISTING_GPU_PROBE_H
#define ORRE_EXISTING_GPU_PROBE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* 所有スレッド上で呼ぶ。0は画素確認成功、77はGPUなし。他は失敗。 */
int orre_existing_gpu_test(const char *directory,char *message,size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
