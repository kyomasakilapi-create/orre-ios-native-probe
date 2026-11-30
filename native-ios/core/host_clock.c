#include "runtime_core.h"
#include <stdlib.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
uint64_t orre_host_monotonic_ns(void *context) {
    (void)context; LARGE_INTEGER counter,frequency;
    if(!QueryPerformanceCounter(&counter) || !QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0) abort();
    uint64_t c=(uint64_t)counter.QuadPart,f=(uint64_t)frequency.QuadPart;
    return (c/f)*1000000000+(uint64_t)((long double)(c%f)*1000000000/f);
}
#elif defined(__APPLE__)
#include <mach/mach_time.h>
uint64_t orre_host_monotonic_ns(void *context) {
    (void)context; mach_timebase_info_data_t info;
    if(mach_timebase_info(&info)!=KERN_SUCCESS || !info.denom) abort();
    uint64_t t=mach_absolute_time();
    return (t/info.denom)*info.numer+(t%info.denom)*info.numer/info.denom;
}
#else
#error この時計のバックエンドはWindowsとApple向けです
#endif
