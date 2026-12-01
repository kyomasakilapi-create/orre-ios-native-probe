// 既存host/sms_compat.cと同じホスト互換契約。成功を返す仮実装は作らない。
// ここで使う三角関数はホストlibm。DOLのMSLとのビット単位の一致を表すものではない。
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <atomic>
#include <cstdint>
#include <strings.h>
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
extern "C" [[noreturn]] void colo_fatal(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    std::vfprintf(stderr, format, arguments);
    va_end(arguments);
    std::fputc('\n', stderr);
    std::abort();
}
extern "C" void OSReport(const char *format, ...) {
    char message[2048];
    va_list arguments;
    va_start(arguments, format);
    const int length = std::vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);
    if (length >= 0) colo_log("[OSReport] %s", message);
}
static void validate_cache_range(const void *pointer, uint32_t length) {
    if (!pointer || length > UINTPTR_MAX - reinterpret_cast<uintptr_t>(pointer)) std::abort();
}
static void publish_cache_range(void *pointer, uint32_t length, bool synchronize) {
    if (!length) return;
    validate_cache_range(pointer, length);
    if (synchronize) std::atomic_thread_fence(std::memory_order_seq_cst);
    GXPC_InvalidateRange(pointer, length);
}
extern "C" void DCFlushRange(void *pointer, uint32_t length) { publish_cache_range(pointer, length, true); }
extern "C" void DCStoreRange(void *pointer, uint32_t length) { publish_cache_range(pointer, length, true); }
extern "C" void DCFlushRangeNoSync(void *pointer, uint32_t length) { publish_cache_range(pointer, length, false); }
extern "C" void DCStoreRangeNoSync(void *pointer, uint32_t length) { publish_cache_range(pointer, length, false); }
extern "C" void DCInvalidateRange(void *pointer, uint32_t length) {
    if (!length) return;
    validate_cache_range(pointer, length);
    // ネイティブメモリー上で、CPU側の後続読出しをこの境界より前へ移動させない。
    std::atomic_thread_fence(std::memory_order_acquire);
}
extern "C" void PPCSync(void) { std::atomic_thread_fence(std::memory_order_seq_cst); }
extern "C" int32_t stricmp(const char *left, const char *right) { return strcasecmp(left, right); }
