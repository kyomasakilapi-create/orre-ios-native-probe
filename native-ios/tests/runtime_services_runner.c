#include "dvd_services.h"
#include "guest_stack.h"
#include <stdio.h>
#include <string.h>
#include <limits.h>
static int read_at(void *context,uint64_t offset,void *target,size_t size) {
    if(offset>LONG_MAX) return 0;
    return !fseek((FILE *)context,(long)offset,SEEK_SET) && fread(target,1,size,(FILE *)context)==size;
}
static uint64_t clock_ns(void *context) { return *(uint64_t *)context; }
static OrreRuntime *runtime;
static unsigned callback_count,callback_interrupts;
static int32_t callback_result;
static void *callback_pointer;
static void completed(int32_t result,void *info) {
    ++callback_count; callback_result=result; callback_pointer=info;
    callback_interrupts=(unsigned)runtime->interrupts;
}
static unsigned sequence;
static void ordered(void *context,int32_t result,uint32_t token) {
    unsigned *ok=context;
    if(result!=(int32_t)sequence || token!=sequence || runtime->interrupts) *ok=0;
    ++sequence;
}
static void nested(void *context,int32_t result,uint32_t token) {
    unsigned *n=context; ++*n; (void)token;
    if(result==0) orre_runtime_enqueue(runtime,nested,context,1,0);
    if(orre_runtime_poll(runtime)) *n=999;
}
#ifdef ORRE_CONVERTED_RUNTIME_PROBE
extern const OrreExtraImage orre_runtime_extra;
extern uint32_t orre_runtime_probe(void);
static void *probe_body(void *context) { *(uint32_t *)context=orre_runtime_probe(); return context; }
#endif
int main(int argc,char **argv) {
    if(argc!=2) return 2;
    FILE *file=fopen(argv[1],"rb"); if(!file) return 2;
    fseek(file,0,SEEK_END); long length=ftell(file);
    OrreGuestWindow window={0}; OrreRuntime r={0}; OrreDvd dvd={0}; OrreDispatchState dispatch={0};
    OrreDiscBoot boot; char error[512];
    OrreDiscReader *reader=orre_disc_reader_open(read_at,file,(uint64_t)length,error,sizeof(error));
    int count=0,status=1; uint64_t now=1000; runtime=&r;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"SDK基盤の検証失敗：行%d %s\n",__LINE__,error); goto done; } ++count; } while(0)
    CHECK(reader!=NULL); CHECK(orre_guest_window_open(&window));
    CHECK(orre_disc_reader_load_mem1(reader,window.mem1,ORRE_MEM1_SIZE,&boot));
    CHECK(orre_runtime_bind(&r,&window,&boot,clock_ns,&now));
    OrreRuntime another={0}; CHECK(!orre_runtime_bind(&another,&window,&boot,clock_ns,&now));
    orre_guest_window_close(&window); CHECK(window.mem1!=NULL && window.runtime_users==1);
    OSInit(); CHECK(r.initialized==1); CHECK(OSGetTime()==0x100000);
    now+=1000000000; CHECK(OSGetTime()==0x100000+40500000); CHECK(OSGetTick()==0x100000+40500000);
    now-=500000000; CHECK(OSGetTime()==0x100000+40500000); now+=500000000;
    uint32_t address=0; CHECK(orre_guest_logical(&window,OSGetArenaLo(),&address) && address==0x80004020);
    CHECK(OSAllocFromArenaLo(5,32)==orre_guest_pointer(&window,0x80004020,5));
    CHECK(orre_read_be32(window.mem1+0x30)==0x80004040);
    CHECK(OSAllocFromArenaHi(17,32)==orre_guest_pointer(&window,0x816fffe0,17));
    CHECK(OSAllocFromArenaLo(16,3)==NULL); CHECK(OSAllocFromArenaLo(UINT32_MAX,32)==NULL);
    CHECK(OSGetPhysicalMemSize()==ORRE_MEM1_SIZE && OSGetConsoleType()==0x10000005);
    CHECK(OSGetFontEncode()==0 && OSGetLanguage()==0); CHECK(OSGetSoundMode()==1);
    OSSetSoundMode(0); CHECK(OSGetSoundMode()==0); OSSetSoundMode(1);
    OSSetProgressiveMode(1); CHECK(OSGetProgressiveMode()==1);
    CHECK(orre_guest_pointer(&window,ORRE_STACK_BASE,1)==NULL);
    CHECK(orre_guest_pointer(&window,ORRE_STACK_BASE+ORRE_STACK_GUARD,1)==window.stack);
    CHECK(orre_guest_pointer(&window,ORRE_STACK_BASE+ORRE_STACK_SIZE-ORRE_STACK_GUARD,1)==NULL);
    CHECK(!orre_guest_logical(&window,(void *)(uintptr_t)(orre_guest_base+(UINT64_C(1)<<32)+0x80000000),&address));
    unsigned ok=1; sequence=0;
    for(unsigned i=0;i<ORRE_EVENT_LIMIT;++i) CHECK(orre_runtime_enqueue(&r,ordered,&ok,(int32_t)i,i));
    CHECK(!orre_runtime_enqueue(&r,ordered,&ok,0,0)); CHECK(!orre_runtime_unbind(&r));
    CHECK(OSDisableInterrupts()==1); CHECK(orre_runtime_poll(&r)==0 && sequence==0);
    CHECK(OSDisableInterrupts()==0); CHECK(OSRestoreInterrupts(0)==0); CHECK(OSEnableInterrupts()==0);
    CHECK(ok && sequence==ORRE_EVENT_LIMIT && r.pending==0 && r.interrupts==1);
    unsigned nested_count=0; CHECK(orre_runtime_enqueue(&r,nested,&nested_count,0,0));
    CHECK(orre_runtime_poll(&r)==1 && nested_count==1 && r.pending==1);
    CHECK(orre_runtime_poll(&r)==1 && nested_count==2 && r.pending==0);
    OrreFunctionEntry functions[]={{0x80003100,(OrreNativeFunction)completed,"completed",NULL}};
    CHECK(orre_dispatch_bind(&dispatch,&window,functions,1,NULL)); CHECK(orre_dispatch_set_current(&dispatch));
    CHECK(orre_dvd_bind(&dvd,&r,&dispatch,reader)); CHECK(!orre_runtime_unbind(&r));
    CHECK(!orre_dvd_bind(&dvd,&r,&dispatch,reader)); DVDInit(); CHECK(dvd.initialized);
    char *path=orre_guest_pointer(&window,0x10000200,32); memcpy(path,"folder/sample.bin",18);
    unsigned char *info=orre_guest_pointer(&window,0x80008000,60),*buffer=orre_guest_pointer(&window,0x80009000,32);
    CHECK(DVDConvertPathToEntrynum(path)==2); CHECK(DVDOpen(path,info));
    CHECK(orre_read_be32(info+0x30)==0x5000 && orre_read_be32(info+0x34)==8);
    memset(buffer,0xa5,32); CHECK(DVDReadPrio(info,buffer,32,0,2)==8);
    CHECK(!memcmp(buffer,"example!",8) && buffer[8]==0xa5);
    CHECK(DVDReadPrio(info,buffer,1,-1,2)==-1);
    CHECK(DVDReadPrio(info,(void *)(uintptr_t)(orre_guest_base+0x90000000),8,0,2)==-1);
    CHECK(DVDReadPrio(info,buffer,8,0,2)==8);
    CHECK(OSDisableInterrupts()==1);
    CHECK(DVDReadAsyncPrio(info,buffer,32,0,(void *)(uintptr_t)(orre_guest_base+0x80003100),2));
    CHECK(callback_count==0 && DVDGetCommandBlockStatus(info)==1);
    CHECK(!DVDClose(info) && !orre_dvd_unbind(&dvd));
    CHECK(!DVDReadAsyncPrio(info,buffer,8,0,NULL,2));
    CHECK(OSRestoreInterrupts(1)==0);
    CHECK(callback_count==1 && callback_result==8 && callback_pointer==info && callback_interrupts==0);
    CHECK(DVDGetCommandBlockStatus(info)==0 && callback_count==1);
    CHECK(DVDSeekAsyncPrio(info,4,(void *)(uintptr_t)0x80003100,2));
    CHECK(DVDGetDriveStatus()==0 && callback_count==2 && callback_result==0);
    CHECK(DVDGetCurrentDiskID()==window.mem1);
    CHECK(DVDClose(info)); CHECK(!DVDClose(info));
    unsigned char *unterminated=orre_guest_pointer(&window,ORRE_EXTRA_BASE+ORRE_EXTRA_SIZE-1,1); *unterminated='X';
    CHECK(!DVDOpen(unterminated,info));
    CHECK(orre_dvd_unbind(&dvd)); CHECK(DVDGetDriveStatus()==4);
#ifdef ORRE_CONVERTED_RUNTIME_PROBE
    OrreExtraState extra={0};
    CHECK(orre_extra_load(&window,&orre_runtime_extra,&extra,error,sizeof(error)));
    CHECK(orre_dispatch_bind(&dispatch,&window,functions,1,&extra));
    CHECK(orre_dvd_bind(&dvd,&r,&dispatch,reader));
    uint32_t result=99; void *returned=NULL;
    CHECK(orre_guest_stack_call(&window,probe_body,&result,&returned,error,sizeof(error)));
    if(result!=0) snprintf(error,sizeof(error),"変換済みSDK試験の失敗コード=%u、未通知=%zu",result,dvd.pending);
    CHECK(result==0 && returned==&result && dvd.pending==0);
    CHECK(orre_read_be32(window.mem1+0x4040)==0x12345678);
    CHECK(orre_dvd_unbind(&dvd));
    printf("Apple ARM64の変換済みSDK呼出し・同じゲストスタック上のDVD完了通知：成功。\n");
#endif
    CHECK(orre_runtime_unbind(&r)); CHECK(window.runtime_users==0);
    uint64_t real0=orre_host_monotonic_ns(NULL),real1=orre_host_monotonic_ns(NULL); CHECK(real1>=real0);
    status=0; printf("時刻・アリーナ・割り込み・DVD同期/非同期通知：%d項目成功。\n",count);
done:
    if(reader) orre_disc_reader_close(reader);
    if(file) fclose(file);
    if(!window.runtime_users) orre_guest_window_close(&window);
    return status;
#undef CHECK
}
