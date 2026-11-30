// 既存host/sms_compat.cと同じホスト互換契約。成功を返す仮実装は作らない。
// ここで使う三角関数はホストlibm。DOLのMSLとのビット単位の一致を表すものではない。
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <atomic>
#include <cstdint>
#include "sms_gx/gx_pc.h"
extern "C" float sms_msl_sinf(float value) { return std::sin(value); }
extern "C" float sms_msl_cosf(float value) { return std::cos(value); }
extern "C" void port_ptr32_trap(const void *pointer) {
    std::fprintf(stderr,"32bitスロットへ格納できないポインターです: %p\n",pointer);
    std::abort();
}
extern "C" void colo_log(const char *format,...) {
    va_list arguments; va_start(arguments,format); std::vfprintf(stderr,format,arguments); va_end(arguments);
}
extern "C" void DCFlushRange(void *pointer,uint32_t length) {
    if(!length) return;
    if(!pointer || length>UINTPTR_MAX-reinterpret_cast<uintptr_t>(pointer)) std::abort();
    std::atomic_thread_fence(std::memory_order_seq_cst);
    GXPC_InvalidateRange(pointer,length);
}
