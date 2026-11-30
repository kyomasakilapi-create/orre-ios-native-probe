/* 自作のx32変換コード。色の論理値、出力のBE保存、float引数と遅延通知を検証する。 */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
extern void colo_GXSetCopyClear(u32,u32),GXSetDispCopySrc(u16,u16,u16,u16),GXSetDispCopyDst(u16,u16);
extern u32 GXSetDispCopyYScale(float);
extern void GXCopyDisp(void *,u8),GXPokeARGB(u16,u16,u32),GXPokeZ(u16,u16,u32),GXPeekARGB(u16,u16,void *),GXPeekZ(u16,u16,void *);
extern void (*GXSetDrawDoneCallback(void (*)(void)))(void);
extern void (*GXSetDrawSyncCallback(void (*)(u16)))(u16);
extern void GXSetDrawDone(void),GXDrawDone(void),GXSetDrawSync(u16),GXFlush(void),GXPixModeSync(void);
extern u16 GXReadDrawSync(void);
extern int OSDisableInterrupts(void),OSRestoreInterrupts(int);
static volatile u32 checks,failure,done,synced,token;
static u32 color,depth;
static void check(u32 condition,u32 line) { ++checks; if(!condition && !failure) failure=line; }
#define ASSERT(x) do { check((x),__LINE__); if(failure) return failure; } while(0)
static void completed(void) { ++done; check(OSDisableInterrupts()==0,__LINE__); }
static void sync_done(u16 value) { ++synced; token=value; check(GXReadDrawSync()==value,__LINE__); }
u32 orre_gx_copy_probe(void) {
    checks=failure=done=synced=token=0;
    GXSetDispCopySrc(0,0,16,2); GXSetDispCopyDst(16,2); ASSERT(GXSetDispCopyYScale(1.0f)==2);
    GXPokeARGB(0,0,0xaaff0000u); GXPokeARGB(1,0,0xaaff0000u); GXPokeZ(0,0,0xabcdefu);
    GXPeekARGB(0,0,&color); GXPeekZ(0,0,&depth); ASSERT(color==0xaaff0000u && depth==0xabcdefu);
    colo_GXSetCopyClear(0x12345678u,0x123456u); GXCopyDisp((void *)0x80020000,1);
    ASSERT(*(volatile u32 *)0x80020000==0x515a51f0u);
    GXPeekARGB(0,0,&color); GXPeekZ(0,0,&depth); ASSERT(color==0x78123456u && depth==0x123456u);
    ASSERT(GXSetDrawDoneCallback(completed)==0); ASSERT(GXSetDrawSyncCallback(sync_done)==0);
    int old=OSDisableInterrupts(); GXSetDrawSync(0x1234); GXSetDrawDone(); GXPixModeSync(); GXFlush();
    ASSERT(done==0 && synced==0 && GXReadDrawSync()==0); OSRestoreInterrupts(old);
    ASSERT(done==1 && synced==1 && token==0x1234);
    GXDrawDone(); ASSERT(done==2);
    ASSERT(GXSetDrawDoneCallback(0)==completed); ASSERT(GXSetDrawSyncCallback(0)==sync_done);
    GXSetDrawDone(); GXFlush(); ASSERT(done==2); return failure;
}
u32 orre_gx_copy_checks(void) { return checks; }
