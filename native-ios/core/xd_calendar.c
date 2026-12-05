#define _POSIX_C_SOURCE 200809L
#include "runtime_core.h"
#include <stdlib.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/time.h>
#endif

void OSTicksToCalendarTime(int64_t ticks, void *calendar) {
    // 固定版のポートと同じく、フレーム計測のticksから独立して本体のローカル時刻を読む。
    (void)ticks;
    OrreRuntime *runtime = orre_runtime_current();
    unsigned char *destination = runtime ? orre_guest_checked(runtime->window, calendar, 40, NULL) : NULL;
    if (!destination) abort();

    struct tm local;
    int32_t microseconds;
#ifdef _WIN32
    FILETIME now;
    GetSystemTimePreciseAsFileTime(&now);
    const uint64_t file_ticks = ((uint64_t)now.dwHighDateTime << 32) | now.dwLowDateTime;
    const uint64_t epoch = UINT64_C(116444736000000000);
    if (file_ticks < epoch) abort();
    const time_t seconds = (time_t)((file_ticks - epoch) / 10000000);
    if (localtime_s(&local, &seconds)) abort();
    microseconds = (int32_t)(file_ticks / 10 % 1000000);
#else
    struct timeval now;
    if (gettimeofday(&now, NULL) || !localtime_r(&now.tv_sec, &local)) abort();
    microseconds = (int32_t)now.tv_usec;
#endif
    const int32_t fields[] = {local.tm_sec, local.tm_min, local.tm_hour, local.tm_mday, local.tm_mon,
                              local.tm_year + 1900, local.tm_wday, local.tm_yday,
                              microseconds / 1000, microseconds % 1000};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        orre_write_be32(destination + i * 4, (uint32_t)fields[i]);
    }
}
