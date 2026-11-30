/* 自作の変換コード。待機中のタイマー通知と、元の実行文脈への復帰を確認する。 */
typedef unsigned char u8; typedef unsigned int u32; typedef unsigned long long u64; typedef long long s64; typedef int s32;
extern void OSInitThreadQueue(void *),OSSleepThread(void *),OSWakeupThread(void *);
extern void OSCreateAlarm(void *),OSSetAlarm(void *,s64,void (*)(void *,void *));
extern void OSSetPeriodicAlarm(void *,s64,s64,void (*)(void *,void *)),OSCancelAlarm(void *);
extern void *OSGetCurrentThread(void),*OSGetCurrentContext(void);
extern void OSSetCurrentContext(void *);
extern s32 OSDisableInterrupts(void),OSRestoreInterrupts(s32);
extern u64 OSGetTime(void);
extern s32 OSCreateThread(void *,void *(*)(void *),void *,void *,u32,s32,unsigned short),OSResumeThread(void *);
static u8 alarm[40],tcb[0x318],stack[4100],context[0x2c8];
static u32 queue[2];
static volatile u32 checks,failure,calls,phase;
static u32 check(u32 condition,u32 line) { ++checks; if(!condition && !failure) failure=line; return condition; }
#define ASSERT(x) do { if(!check((x),__LINE__)) return failure; } while(0)
static void verify_callback(void *a,void *interrupted) {
    check(a==(void *)alarm,__LINE__);
    check(OSGetCurrentThread()==(void *)0,__LINE__);
    check(*(volatile u32 *)0x800000e4u==0,__LINE__);
    check((u32)interrupted==0x80010800u,__LINE__);
    check(OSGetCurrentContext()!=interrupted,__LINE__);
    check((u32)OSGetCurrentContext()==0x80010400u,__LINE__);
    check(OSDisableInterrupts()==0,__LINE__); check(OSRestoreInterrupts(0)==0,__LINE__);
}
static void once(void *a,void *interrupted) {
    verify_callback(a,interrupted); ++calls; OSWakeupThread(queue);
}
static void periodic(void *a,void *interrupted) {
    verify_callback(a,interrupted); ++calls;
    if(calls==3 || failure) { OSCancelAlarm(a); OSWakeupThread(queue); }
}
static void *worker(void *parameter) {
    check(parameter==(void *)0x42,__LINE__);
    check(OSGetCurrentThread()==(void *)tcb,__LINE__);
    check(*(volatile u32 *)0x800000e4u==(u32)tcb,__LINE__);
    check(OSGetCurrentContext()==(void *)tcb,__LINE__);
    phase=1; OSSetAlarm(alarm,81000,once); return (void *)0;
}
u32 orre_idle_probe(void) {
    checks=failure=calls=phase=0;
    void *main_thread=OSGetCurrentThread(),*original=OSGetCurrentContext();
    ASSERT(main_thread!=0 && original==main_thread);
    ASSERT(*(volatile u32 *)0x800000e4u==(u32)main_thread);
    OSSetCurrentContext(context); ASSERT(OSGetCurrentContext()==(void *)context && OSGetCurrentThread()==main_thread);
    OSInitThreadQueue(queue); OSCreateAlarm(alarm);
    u64 start=OSGetTime(); s32 saved=OSDisableInterrupts(); ASSERT(saved==1);
    OSSetAlarm(alarm,81000,once); OSSleepThread(queue);
    ASSERT(calls==1 && OSGetTime()-start>=81000);
    ASSERT(OSGetCurrentThread()==main_thread && OSGetCurrentContext()==(void *)context);
    ASSERT(OSRestoreInterrupts(saved)==0); ASSERT(*(u32 *)alarm==0);
    calls=0; OSSetPeriodicAlarm(alarm,(s64)OSGetTime()+40500,40500,periodic); OSSleepThread(queue);
    ASSERT(calls==3 && *(u32 *)alarm==0);
    ASSERT(OSGetCurrentThread()==main_thread && OSGetCurrentContext()==(void *)context);
    calls=0;
    ASSERT(OSCreateThread(tcb,worker,(void *)0x42,stack+4096,4096,16,1)); ASSERT(OSResumeThread(tcb)==1);
    OSSleepThread(queue);
    ASSERT(phase==1 && calls==1);
    ASSERT(OSGetCurrentThread()==main_thread && OSGetCurrentContext()==(void *)context);
    OSSetCurrentContext(original); ASSERT(OSGetCurrentContext()==original && *(volatile u32 *)0x800000e4u==(u32)main_thread);
    return failure;
}
u32 orre_idle_checks(void) { return checks; }
