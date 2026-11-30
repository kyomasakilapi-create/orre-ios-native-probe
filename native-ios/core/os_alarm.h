#ifndef ORRE_OS_ALARM_H
#define ORRE_OS_ALARM_H
#include "os_context.h"
#include "function_dispatch.h"
typedef struct OrreAlarms OrreAlarms;
/* 互換OSAlarmは0x28バイト。context用0x2c8バイトも呼出側が保持する。
 * 通知はpoll/wait地点でのみ実行し、ネイティブコードの途中へ非同期で割り込まない。 */
OrreAlarms *orre_alarms_bind(OrreRuntime *runtime,OrreDispatchState *dispatch,void *interrupt_context,char *error,size_t capacity);
int orre_alarms_shutdown(OrreAlarms *alarms);
void OSInitAlarm(void);
void OSCreateAlarm(void *alarm);
void OSSetAlarm(void *alarm,int64_t ticks,void *handler);
void OSSetAbsAlarm(void *alarm,int64_t time,void *handler);
void OSSetPeriodicAlarm(void *alarm,int64_t start,int64_t period,void *handler);
void OSCancelAlarm(void *alarm);
void OSSetAlarmTag(void *alarm,uint32_t tag);
void OSCancelAlarms(uint32_t tag);
int32_t OSCheckAlarmQueue(void);
#endif
