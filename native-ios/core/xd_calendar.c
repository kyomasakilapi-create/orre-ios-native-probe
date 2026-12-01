#define _POSIX_C_SOURCE 200809L
#include "runtime_core.h"
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

void OSTicksToCalendarTime(int64_t ticks, void *calendar) {
    // 固定版のポートと同じく、フレーム計測のticksから独立して本体のローカル時刻を読む。
    (void)ticks;
    OrreRuntime *runtime = orre_runtime_current();
    unsigned char *destination = runtime ? orre_guest_checked(runtime->window, calendar, 40, NULL) : NULL;
    if (!destination) abort();

    struct timeval now;
    struct tm local;
    if (gettimeofday(&now, NULL) || !localtime_r(&now.tv_sec, &local)) abort();
    const int32_t fields[] = {local.tm_sec, local.tm_min, local.tm_hour, local.tm_mday, local.tm_mon,
                              local.tm_year + 1900, local.tm_wday, local.tm_yday,
                              (int32_t)(now.tv_usec / 1000), (int32_t)(now.tv_usec % 1000)};
    for (size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        orre_write_be32(destination + i * 4, (uint32_t)fields[i]);
    }
}
