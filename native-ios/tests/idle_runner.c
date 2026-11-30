#include "os_threads.h"
#include "os_alarm.h"
#include "idle_test.h"
#include "guest_stack.h"
#include <stdio.h>
#ifdef ORRE_CONVERTED_IDLE_PROBE
extern const OrreExtraImage orre_idle_extra;
extern uint32_t orre_idle_probe(void),orre_idle_checks(void);
typedef struct { uint64_t now,calls,total; } TestClock;
static uint64_t clock_ns(void *context) { return ((TestClock *)context)->now; }
static void advance(void *context,uint64_t ns) { TestClock *c=context; c->now+=ns; c->total+=ns; ++c->calls; }
static void *body(void *context) { *(uint32_t *)context=orre_idle_probe(); return context; }
#endif
int orre_idle_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
#ifdef ORRE_CONVERTED_IDLE_PROBE
    OrreGuestWindow window={0}; OrreRuntime runtime={0}; OrreDispatchState table={0}; OrreExtraState extra={0};
    OrreThreads *threads=NULL; OrreAlarms *alarms=NULL; TestClock clock={0};
    OrreDiscBoot boot={0x80003100,0x80020000,0x81700000,0};
    char error[512]={0}; unsigned count=0; int ok=0; uint32_t result=999; void *returned=NULL;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"全員待機と起床の検証失敗：行%d %s",__LINE__,error); goto done; } ++count; } while(0)
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,&clock));
    CHECK(orre_runtime_set_wait(&runtime,advance,&clock));
    CHECK(orre_extra_load(&window,&orre_idle_extra,&extra,error,sizeof(error)));
    CHECK(orre_dispatch_bind(&table,&window,NULL,0,&extra)); CHECK(orre_dispatch_set_current(&table));
    threads=orre_threads_bind(&runtime,&table,orre_guest_main(&window,0x80010000,0x318),orre_guest_main(&window,0x80010800,0x2c8),error,sizeof(error));
    CHECK(threads!=NULL);
    alarms=orre_alarms_bind(&runtime,&table,orre_guest_main(&window,0x80010400,0x2c8),error,sizeof(error));
    CHECK(alarms!=NULL); CHECK(!orre_runtime_unbind(&runtime));
    CHECK(orre_guest_stack_call(&window,body,&result,&returned,error,sizeof(error)));
    if(result) snprintf(error,sizeof(error),"変換済み試験の行%u、確認数%u",result,orre_idle_checks());
    CHECK(result==0 && returned==&result); unsigned converted=orre_idle_checks(); CHECK(converted>=45);
    CHECK(clock.calls>=5 && clock.calls<=10 && clock.total>=7000000);
    CHECK(orre_alarms_shutdown(alarms)); alarms=NULL;
    CHECK(orre_threads_shutdown(threads,error,sizeof(error))); threads=NULL;
    CHECK(runtime.dependents==0 && runtime.source_count==0 && window.thread_stack_leases==0);
    CHECK(OSGetCurrentContext()==NULL && OSGetCurrentThread()==NULL); CHECK(orre_runtime_unbind(&runtime));
    ok=1; snprintf(message,capacity,"全員待機からのタイマー起床・周期通知・文脈の復元：%u項目成功。",count+converted);
    size_t used=0; while(used<capacity && message[used]) ++used;
    if(used<capacity) snprintf(message+used,capacity-used,"\n変換コードからの単独待機、全員待機、子の終了後の起床を確認。通知は安全な実行地点で処理します。ゲーム全体の実行は未実装です。");
done:
    if(alarms) orre_alarms_shutdown(alarms);
    if(threads && !orre_threads_shutdown(threads,error,sizeof(error))) return 0;
    if(orre_runtime_active(&runtime)) orre_runtime_unbind(&runtime);
    orre_dispatch_set_current(NULL); orre_guest_window_close(&window); return ok;
#undef CHECK
#else
    snprintf(message,capacity,"全員待機の変換コード実行はApple ARM64専用です。ここでは実行していません。"); return 1;
#endif
}
#ifdef ORRE_IDLE_TEST_STANDALONE
int main(void) {
    char message[2048];
    for(unsigned i=0;i<2;++i) if(!orre_idle_self_test(message,sizeof(message))) { puts(message); return 1; }
    puts(message);
#ifdef ORRE_CONVERTED_IDLE_PROBE
    puts("同一プロセスで2回の通知・起床・解放を確認しました。");
#endif
    return 0;
}
#endif
