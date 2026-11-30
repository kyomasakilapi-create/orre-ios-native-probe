/* 自作の変換コード。画面更新の通知順と、複数の待機フレームの寿命を検証する。 */
typedef unsigned char u8; typedef unsigned int u32; typedef int s32;
extern void VIInit(void),VIConfigure(const void *),VISetNextFrameBuffer(void *),VIFlush(void),VISetBlack(s32),VIWaitForRetrace(void);
extern u32 VIGetRetraceCount(void);
extern void *VIGetCurrentFrameBuffer(void),*VIGetNextFrameBuffer(void);
extern void (*VISetPreRetraceCallback(void (*)(u32)))(u32);
extern void (*VISetPostRetraceCallback(void (*)(u32)))(u32);
extern void *OSGetCurrentThread(void),*OSGetCurrentContext(void);
extern s32 OSDisableInterrupts(void),OSRestoreInterrupts(s32);
extern s32 OSCreateThread(void *,void *(*)(void *),void *,void *,u32,s32,unsigned short),OSResumeThread(void *);
static u8 tcb[0x318],stack[4100];
static volatile u32 checks,failure,pre_fb,post_fb,sequence,worker_stage;
static u32 check(u32 condition,u32 line) { ++checks; if(!condition && !failure) failure=line; return condition; }
#define ASSERT(x) do { if(!check((x),__LINE__)) return failure; } while(0)
static void before(u32 n) {
    check(n==VIGetRetraceCount(),__LINE__); check(sequence==0,__LINE__); sequence=1;
    check(OSGetCurrentThread()==(void *)0,__LINE__);
    check((u32)OSGetCurrentContext()==0x80010400u,__LINE__);
    check(OSDisableInterrupts()==0,__LINE__); check(OSRestoreInterrupts(0)==0,__LINE__);
    pre_fb=(u32)VIGetCurrentFrameBuffer();
}
static void after(u32 n) {
    check(n==VIGetRetraceCount(),__LINE__); check(sequence==1,__LINE__); sequence=2;
    check(OSGetCurrentThread()==(void *)0,__LINE__);
    post_fb=(u32)VIGetCurrentFrameBuffer();
}
static void *worker(void *parameter) {
    check(parameter==(void *)0x42,__LINE__); worker_stage=1;
    VIWaitForRetrace(); worker_stage=99; return (void *)0;
}
u32 orre_video_probe(void) {
    checks=failure=sequence=worker_stage=0;
    void *main_thread=OSGetCurrentThread(); ASSERT(main_thread!=0);
    VIInit(); VIConfigure((void *)0x80011000); VISetBlack(0);
    ASSERT(VISetPreRetraceCallback(before)==0); ASSERT(VISetPostRetraceCallback(after)==0);
    VISetNextFrameBuffer((void *)0x80020000); ASSERT(VIGetNextFrameBuffer()==0); VIFlush();
    ASSERT(VIGetNextFrameBuffer()==(void *)0x80020000 && VIGetCurrentFrameBuffer()==0);
    VIWaitForRetrace(); ASSERT(sequence==2 && pre_fb==0 && post_fb==0x80020000);
    ASSERT(VIGetRetraceCount()==1 && OSGetCurrentThread()==main_thread);
    sequence=0; VISetNextFrameBuffer((void *)0x80022000); VIWaitForRetrace();
    ASSERT(sequence==2 && pre_fb==0x80020000 && post_fb==0x80020000);
    sequence=0; VIFlush(); VIWaitForRetrace();
    ASSERT(sequence==2 && pre_fb==0x80020000 && post_fb==0x80022000);
    ASSERT(OSCreateThread(tcb,worker,(void *)0x42,stack+4096,4096,16,1)); ASSERT(OSResumeThread(tcb)==1);
    sequence=0; VIWaitForRetrace();
    ASSERT(sequence==2 && VIGetRetraceCount()==4 && worker_stage==1);
    ASSERT(OSGetCurrentThread()==main_thread);
    return failure;
}
u32 orre_video_checks(void) { return checks; }
u32 orre_video_worker_stage(void) { return worker_stage; }
