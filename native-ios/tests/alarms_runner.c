#include "os_alarm.h"
#include "alarm_test.h"
#include <stdio.h>
#include <string.h>
typedef struct {
    OrreRuntime *runtime; OrreAlarms *alarms; OrreGuestWindow *window;
    uint64_t now,waits; unsigned calls,valid,mode;
    uint32_t order[64]; void *original,*temporary,*a,*b,*c;
} TestState;
static TestState *state;
static uint64_t fake_clock(void *context) { return ((TestState *)context)->now; }
static void advance(void *context,uint64_t ns) {
    TestState *s=context; if(!ns || ns>50000000) s->valid=0;
    s->now+=ns; ++s->waits;
}
static uint64_t read64(const unsigned char *p) { return (uint64_t)orre_read_be32(p)<<32|orre_read_be32(p+4); }
static void handler(void *alarm,void *context) {
    TestState *s=state; uint32_t address;
    if(!orre_guest_logical(s->window,alarm,&address) || s->calls>=64) { s->valid=0; return; }
    s->order[s->calls++]=address;
    if(context!=s->original || OSGetCurrentContext()!=s->temporary || s->runtime->interrupts ||
       orre_runtime_poll(s->runtime)!=0 || orre_alarms_shutdown(s->alarms)) s->valid=0;
    if(OSDisableInterrupts()!=0 || OSRestoreInterrupts(0)!=0) s->valid=0;
    if(s->mode==1 && alarm==s->a) {
        OSCancelAlarm(s->b); OSSetAlarm(s->b,0,(void *)(uintptr_t)0x80003100);
    }
    if(s->mode==2) OSCancelAlarm(alarm);
}
static uint64_t never(void *context) { (void)context; return UINT64_MAX; }
static size_t empty(void *context,uint64_t ticks) { (void)context; (void)ticks; return 0; }
int orre_alarms_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
    OrreGuestWindow window={0}; OrreRuntime runtime={0}; OrreDispatchState table={0}; OrreAlarms *alarms=NULL;
    OrreDiscBoot boot={0x80003100,0x80020000,0x81700000,0}; char error[512]={0};
    TestState s={0}; s.valid=1; s.window=&window; s.runtime=&runtime; state=&s;
    int checks=0,ok=0;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"アラーム/文脈の検証失敗：行%d %s",__LINE__,error); goto done; } ++checks; } while(0)
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,fake_clock,&s));
    unsigned char *original=orre_guest_main(&window,0x80010000,ORRE_CONTEXT_SIZE);
    unsigned char *other=orre_guest_main(&window,0x80010800,ORRE_CONTEXT_SIZE);
    s.original=original; s.temporary=orre_guest_main(&window,0x80010400,ORRE_CONTEXT_SIZE);
    s.a=orre_guest_main(&window,0x80011000,0x28); s.b=orre_guest_main(&window,0x80011040,0x28); s.c=orre_guest_main(&window,0x80011080,0x28);
    memset(original,0xa5,ORRE_CONTEXT_SIZE); orre_write_be32(window.mem1+0xd8,0x80010000);
    OSClearContext(original);
    CHECK(original[0]==0xa5 && original[0x19f]==0xa5 && original[0x1a4]==0xa5);
    CHECK(read64(original+0x1a0)==UINT64_C(0x00000000a5a5a5a5)); CHECK(orre_read_be32(window.mem1+0xd8)==0);
    OSSetCurrentContext(original); CHECK(OSGetCurrentContext()==original);
    CHECK(orre_read_be32(window.mem1+0xd4)==0x80010000 && orre_read_be32(window.mem1+0xc0)==0x10000);
    CHECK(!(orre_read_be32(original+0x19c)&0x2000));
    orre_write_be32(window.mem1+0xd8,0x80010800); OSClearContext(original);
    CHECK(orre_read_be32(window.mem1+0xd8)==0x80010800);
    OSSetCurrentContext(other); CHECK(orre_read_be32(other+0x19c)&0x2000); OSClearContext(other);
    CHECK(orre_read_be32(window.mem1+0xd8)==0); OSSetCurrentContext(original);
    OrreFunctionEntry entries[]={{0x80003100,(OrreNativeFunction)handler,"alarm-handler",NULL,NULL}};
    CHECK(orre_dispatch_bind(&table,&window,entries,1,NULL)); CHECK(orre_dispatch_set_current(&table));
    alarms=orre_alarms_bind(&runtime,&table,s.temporary,error,sizeof(error)); s.alarms=alarms; CHECK(alarms!=NULL);
    CHECK(!orre_runtime_unbind(&runtime)); CHECK(!orre_alarms_bind(&runtime,&table,s.temporary,error,sizeof(error)));
    CHECK(orre_runtime_set_wait(&runtime,advance,&s)); OSInitAlarm(); OSCreateAlarm(s.a); OSCreateAlarm(s.b); OSCreateAlarm(s.c);
    uint64_t now=(uint64_t)OSGetTime(); OSSetAlarm(s.a,81,(void *)(uintptr_t)0x80003100);
    CHECK(read64((unsigned char *)s.a+8)==now+81 && read64((unsigned char *)s.a+0x18)==0);
    CHECK(orre_runtime_poll(&runtime)==0 && s.calls==0); CHECK(OSDisableInterrupts()==1);
    s.now+=100000; CHECK(orre_runtime_poll(&runtime)==0 && s.calls==0);
    CHECK(OSRestoreInterrupts(1)==0); CHECK(s.calls==1 && s.valid && orre_read_be32(s.a)==0);
    CHECK(OSGetCurrentContext()==original && runtime.interrupts==1);
    OSSetAbsAlarm(s.a,0,(void *)(uintptr_t)0x80003100); OSCancelAlarm(s.a); OSCancelAlarm(s.a);
    CHECK(orre_runtime_poll(&runtime)==0 && s.calls==1);
    now=(uint64_t)OSGetTime(); OSSetAlarm(s.a,-7,(void *)(uintptr_t)0x80003100);
    CHECK(read64((unsigned char *)s.a+8)==now-7); OSCancelAlarm(s.a);
    now=(uint64_t)OSGetTime(); OSSetAbsAlarm(s.a,(int64_t)now+40500,(void *)(uintptr_t)0x80003100);
    OSSetAbsAlarm(s.b,(int64_t)now+40500,(void *)(uintptr_t)0x80003100); OSSetAbsAlarm(s.c,(int64_t)now+40500,(void *)(uintptr_t)0x80003100);
    CHECK(OSCheckAlarmQueue()); CHECK(orre_read_be32((unsigned char *)s.a+0x14)==0x80011040);
    ((unsigned char *)s.b)[15]^=1; CHECK(!OSCheckAlarmQueue()); ((unsigned char *)s.b)[15]^=1;
    s.mode=1; s.now+=1000000; CHECK(orre_runtime_poll(&runtime)==2 && s.calls==3);
    CHECK(s.order[1]==0x80011000 && s.order[2]==0x80011080 && OSCheckAlarmQueue());
    s.mode=0; CHECK(orre_runtime_poll(&runtime)==1 && s.calls==4 && s.order[3]==0x80011040);
    now=(uint64_t)OSGetTime(); OSSetPeriodicAlarm(s.a,(int64_t)now+40500,40500,(void *)(uintptr_t)0x80003100);
    s.now+=10000000; CHECK(orre_runtime_poll(&runtime)==1 && s.calls==5);
    CHECK(read64((unsigned char *)s.a+8)>(uint64_t)OSGetTime() && OSCheckAlarmQueue());
    CHECK(orre_runtime_poll(&runtime)==0 && s.calls==5);
    s.mode=2; s.now+=10000000; CHECK(orre_runtime_poll(&runtime)==1 && s.calls==6);
    CHECK(orre_read_be32(s.a)==0 && orre_runtime_poll(&runtime)==0); s.mode=0;
    OSSetPeriodicAlarm(s.a,-5,40500,(void *)(uintptr_t)0x80003100);
    CHECK(read64((unsigned char *)s.a+8)>(uint64_t)OSGetTime()); OSCancelAlarm(s.a);
    OSSetAlarmTag(s.a,1); OSSetAlarmTag(s.b,7); OSSetAlarmTag(s.c,7);
    OSSetAlarm(s.a,81000,(void *)(uintptr_t)0x80003100); OSSetAlarm(s.b,81000,(void *)(uintptr_t)0x80003100); OSSetAlarm(s.c,81000,(void *)(uintptr_t)0x80003100);
    OSCancelAlarms(7); CHECK(OSCheckAlarmQueue() && orre_read_be32(s.b)==0 && orre_read_be32(s.c)==0);
    CHECK(OSDisableInterrupts()==1); CHECK(orre_runtime_wait(&runtime));
    CHECK(s.waits==1 && s.calls==7 && s.valid && runtime.interrupts==0);
    CHECK(!orre_runtime_wait(&runtime) && s.waits==1); OSRestoreInterrupts(1);
    int dummy[4];
    for(unsigned i=0;i<3;++i) { OrreRuntimeSource source={dummy+i,never,empty}; CHECK(orre_runtime_add_source(&runtime,&source)); }
    OrreRuntimeSource source={dummy+3,never,empty}; CHECK(!orre_runtime_add_source(&runtime,&source));
    for(unsigned i=0;i<3;++i) CHECK(orre_runtime_remove_source(&runtime,dummy+i));
    CHECK(orre_alarms_shutdown(alarms)); alarms=NULL; CHECK(runtime.source_count==0 && runtime.dependents==0);
    CHECK(orre_runtime_unbind(&runtime)); CHECK(orre_runtime_bind(&runtime,&window,&boot,orre_host_monotonic_ns,NULL));
    CHECK(orre_dispatch_bind(&table,&window,entries,1,NULL)); OSSetCurrentContext(original);
    alarms=orre_alarms_bind(&runtime,&table,s.temporary,error,sizeof(error)); s.alarms=alarms; CHECK(alarms!=NULL);
    OSCreateAlarm(s.a); uint64_t real_start=orre_host_monotonic_ns(NULL); unsigned before=s.calls;
    OSSetAlarm(s.a,81000,(void *)(uintptr_t)0x80003100);
    while(s.calls==before) CHECK(orre_runtime_wait(&runtime));
    CHECK(s.calls==before+1 && s.valid && orre_host_monotonic_ns(NULL)-real_start>=1900000);
    CHECK(orre_alarms_shutdown(alarms)); alarms=NULL; CHECK(orre_runtime_unbind(&runtime));
    ok=1; snprintf(message,capacity,"単発/周期アラーム・取消・通知順・文脈切替・実時計による待機：%d項目成功。",checks);
done:
    if(alarms) orre_alarms_shutdown(alarms);
    if(orre_runtime_active(&runtime)) orre_runtime_unbind(&runtime);
    orre_dispatch_set_current(NULL); orre_guest_window_close(&window); state=NULL; return ok;
#undef CHECK
}
#ifdef ORRE_ALARM_TEST_STANDALONE
int main(void) {
    char message[2048];
    for(unsigned i=0;i<2;++i) if(!orre_alarms_self_test(message,sizeof(message))) { puts(message); return 1; }
    puts(message); puts("同一プロセスで2回の通知・取消・解放を確認しました。"); return 0;
}
#endif
