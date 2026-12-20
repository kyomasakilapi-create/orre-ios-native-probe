/* 自作のSDK試験。原作のTCB配置と4KiBの要求スタックを使うが、ゲーム素材は含まない。 */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef int s32;
extern s32 OSCreateThread(void *,void *(*)(void *),void *,void *,u32,s32,u16);
extern s32 OSResumeThread(void *),OSSuspendThread(void *),OSJoinThread(void *,void *);
extern s32 OSGetThreadPriority(void *),OSSetThreadPriority(void *,s32),OSDisableInterrupts(void),OSRestoreInterrupts(s32);
extern s32 OSDisableScheduler(void),OSEnableScheduler(void);
extern void __OSReschedule(void);
extern void OSInitThreadQueue(void *),OSSleepThread(void *),OSWakeupThread(void *),OSYieldThread(void);
extern void OSCancelThread(void *);
extern void *OSGetCurrentThread(void);
static u8 a[0x318],b[0x318],stack_a[4100],stack_b[4100];
static u32 queue[2],value;
static volatile u32 stage,failure,checks,local_address;
static u32 check(u32 condition,u32 line) { ++checks; if(!condition && !failure) failure=line; return condition; }
#define ASSERT(x) do { if(!check((x),__LINE__)) return failure; } while(0)
#define WORK(x) do { if(!check((x),__LINE__)) return (void *)0; } while(0)
static void *first(void *parameter) {
    volatile u32 local=0xabcdef01; local_address=(u32)&local;
    WORK(OSGetCurrentThread()==(void *)a); WORK(OSGetThreadPriority(a)==16);
    WORK(stage==0); stage=1; OSSleepThread(queue);
    WORK(stage==2 && local==0xabcdef01); WORK(OSGetCurrentThread()==(void *)a);
    stage=3; return parameter;
}
static void *second(void *parameter) {
    WORK(!parameter && OSGetCurrentThread()==(void *)b); WORK(stage==1);
    WORK(queue[0]==(u32)a && queue[1]==(u32)a); stage=2; OSWakeupThread(queue);
    WORK(queue[0]==0 && queue[1]==0); OSYieldThread();
    WORK(stage==3); stage=4; return (void *)0;
}
static void *higher(void *parameter) {
    WORK(!parameter && stage==4 && OSGetThreadPriority(a)==8);
    WORK(OSDisableInterrupts()==1); WORK(OSRestoreInterrupts(1)==0);
    stage=5; return (void *)0;
}
static void *suspender(void *parameter) {
    WORK(stage==5); stage=6;
    WORK(OSSuspendThread(OSGetCurrentThread())==0); WORK(stage==6);
    stage=7; return parameter;
}
static void *movie_reader(void *parameter) {
    WORK(stage==7); stage=8;
    OSSleepThread(queue);
    WORK(0); return parameter;
}
static void *movie_reader_reopened(void *parameter) {
    WORK(stage==8); stage=9;
    return parameter;
}
u32 orre_os_threads_probe(void) {
    stage=failure=checks=local_address=0; value=0;
    OSInitThreadQueue(queue); void *main_thread=OSGetCurrentThread(); ASSERT(main_thread!=0);
    ASSERT(!OSCreateThread(a,first,0,stack_a+4096,4096,-1,0));
    ASSERT(OSCreateThread(a,first,(void *)0x1234,stack_a+4096,4096,16,0));
    ASSERT(OSCreateThread(b,second,0,stack_b+4096,4096,16,1));
    ASSERT(*(u16 *)(a+0x2c8)==1 && *(u32 *)(a+0x2cc)==1);
    ASSERT(*(u32 *)(a+0x304)==(u32)(stack_a+4096));
    ASSERT(*(u32 *)(a+0x308)==(u32)stack_a && *(u32 *)stack_a==0xdeadbabe);
    ASSERT(!OSCreateThread(a,first,0,stack_a+4096,4096,16,0));
    ASSERT(OSResumeThread(a)==1 && stage==0); ASSERT(OSResumeThread(b)==1 && stage==0);
    OSYieldThread(); ASSERT(stage==2 && OSGetCurrentThread()==main_thread);
    OSYieldThread(); ASSERT(stage==4 && OSGetCurrentThread()==main_thread);
    ASSERT(OSJoinThread(a,&value) && value==0x1234); ASSERT(*(u16 *)(a+0x2c8)==0);
    ASSERT(!OSJoinThread(b,0) && *(u16 *)(b+0x2c8)==0);
    ASSERT(OSCreateThread(a,higher,0,stack_a+4096,4096,8,1));
    s32 old=OSDisableInterrupts(); ASSERT(old==1);
    ASSERT(OSDisableScheduler()==0 && OSDisableScheduler()==1);
    ASSERT(OSDisableInterrupts()==0);
    ASSERT(OSResumeThread(a)==1 && stage==4); ASSERT(OSRestoreInterrupts(old)==0);
    OSYieldThread(); ASSERT(stage==4 && OSGetCurrentThread()==main_thread);
    ASSERT(OSEnableScheduler()==2);
    __OSReschedule(); ASSERT(stage==4);
    ASSERT(OSEnableScheduler()==1 && stage==4);
    __OSReschedule();
    ASSERT(stage==5 && OSGetCurrentThread()==main_thread);
    ASSERT(OSEnableScheduler()==0 && OSDisableScheduler()==-1);
    ASSERT(OSCreateThread(a,suspender,(void *)0x42,stack_a+4096,4096,16,0));
    ASSERT(OSSetThreadPriority(a,16)); ASSERT(!OSSetThreadPriority(a,32));
    ASSERT(OSResumeThread(a)==1); OSYieldThread(); ASSERT(stage==6 && *(u32 *)(a+0x2cc)==1);
    ASSERT(OSResumeThread(a)==1); ASSERT(OSJoinThread(a,&value) && value==0x42);
    ASSERT(stage==7 && OSGetCurrentThread()==main_thread);
    ASSERT(OSCreateThread(a,movie_reader,0,stack_a+4096,4096,16,1));
    ASSERT(OSResumeThread(a)==1); OSYieldThread();
    ASSERT(stage==8 && queue[0]==(u32)a && queue[1]==(u32)a);
    OSCancelThread(a);
    ASSERT(queue[0]==0 && queue[1]==0);
    OSWakeupThread(queue); OSYieldThread();
    ASSERT(stage==8 && *(u16 *)(a+0x2c8)==0);
    ASSERT(OSCreateThread(a,movie_reader_reopened,(void *)0x45,stack_a+4096,4096,16,0));
    ASSERT(OSResumeThread(a)==1); ASSERT(OSJoinThread(a,&value) && value==0x45 && stage==9);
    ASSERT(local_address>=0x22000000 && local_address<0x23000000);
    ASSERT(OSDisableScheduler()==0);
    return failure;
}
u32 orre_os_threads_checks(void) { return checks; }
