/* 原作素材を含まない。x32変換後のSDK呼出しと、ゲストスタック上の完了通知を検証する。 */
typedef unsigned int u32;
typedef unsigned long long u64;
typedef int s32;
typedef unsigned char u8;
extern s32 DVDOpen(const char *,void *),DVDClose(void *),DVDGetCommandBlockStatus(void *);
extern s32 DVDReadAsyncPrio(void *,void *,s32,s32,void (*)(s32,void *),s32);
extern s32 OSDisableInterrupts(void),OSRestoreInterrupts(s32);
extern u64 OSGetTime(void);
extern u32 OSGetTick(void);
extern void *OSAllocFromArenaLo(u32,u32);
static u8 info[60],buffer[32];
static u32 calls,got_info;
static s32 got_result;
static void completed(s32 result,void *p) { ++calls; got_result=result; got_info=(u32)p; }
u32 orre_runtime_probe(void) {
    calls=0; got_info=0; got_result=-99;
    if((u32)OSGetTime()!=OSGetTick()) return 8;
    u32 *scratch=OSAllocFromArenaLo(8,32); if(!scratch) return 9;
    *scratch=0x12345678; if(*scratch!=0x12345678) return 10;
    s32 previous=OSDisableInterrupts();
    if(!DVDOpen("folder/sample.bin",info)) return 1;
    if(!DVDReadAsyncPrio(info,buffer,32,0,completed,2)) return 2;
    if(calls || DVDGetCommandBlockStatus(info)!=1) return 3;
    OSRestoreInterrupts(previous);
    if(calls!=1 || got_result!=8 || got_info!=(u32)info) return 4;
    static const char expected[]="example!";
    for(u32 i=0;i<8;++i) if(buffer[i]!=(u8)expected[i]) return 5;
    if(DVDGetCommandBlockStatus(info)!=0 || calls!=1) return 6;
    if(OSGetTime()<0x100000ULL) return 7;
    if(!DVDClose(info)) return 8;
    return 0;
}
