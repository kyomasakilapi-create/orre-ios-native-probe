#include "os_threads.h"
#include "os_threads_test.h"
#include "guest_stack.h"
#include <stdio.h>
#ifdef ORRE_CONVERTED_OS_THREADS_PROBE
extern const OrreExtraImage orre_threads_extra;
extern uint32_t orre_os_threads_probe(void),orre_os_threads_checks(void);
static uint64_t clock_ns(void *context) { (void)context; return 1000000000; }
static void *body(void *context) { *(uint32_t *)context=orre_os_threads_probe(); return context; }
#endif
int orre_os_threads_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
#ifdef ORRE_CONVERTED_OS_THREADS_PROBE
    OrreGuestWindow window={0}; OrreRuntime runtime={0}; OrreDispatchState dispatch={0}; OrreExtraState extra={0};
    OrreThreads *threads=NULL; OrreDiscBoot boot={0x80003100,0x80020000,0x81700000,0};
    char error[512]={0}; int count=0,ok=0; uint32_t result=999; void *returned=NULL;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"OSスレッド検証失敗：行%d %s",__LINE__,error); goto done; } ++count; } while(0)
    CHECK(orre_guest_window_open(&window)); CHECK(orre_runtime_bind(&runtime,&window,&boot,clock_ns,NULL));
    CHECK(orre_extra_load(&window,&orre_threads_extra,&extra,error,sizeof(error)));
    CHECK(orre_dispatch_bind(&dispatch,&window,NULL,0,&extra));
    CHECK(orre_dispatch_set_current(&dispatch));
    threads=orre_threads_bind(&runtime,&dispatch,orre_guest_main(&window,0x80010000,0x318),orre_guest_main(&window,0x80010800,0x2c8),error,sizeof(error));
    CHECK(threads!=NULL); CHECK(!orre_runtime_unbind(&runtime));
    CHECK(OSGetCurrentThread()==orre_guest_main(&window,0x80010000,0x318));
    CHECK(orre_read_be32(window.mem1+0xe4)==0x80010000);
    CHECK(orre_guest_stack_call(&window,body,&result,&returned,error,sizeof(error)));
    if(result) snprintf(error,sizeof(error),"変換済み試験の行%u、確認数%u",result,orre_os_threads_checks());
    CHECK(result==0 && returned==&result);
    unsigned converted=orre_os_threads_checks(); CHECK(converted>=40);
    CHECK(orre_threads_shutdown(threads,error,sizeof(error))); threads=NULL;
    CHECK(window.thread_stack_leases==0 && runtime.dependents==0 && runtime.safepoint==NULL);
    CHECK(OSGetCurrentThread()==NULL); CHECK(orre_read_be32(window.mem1+0xe4)==0); CHECK(orre_runtime_unbind(&runtime));
    ok=1; snprintf(message,capacity,"OSスレッド作成・優先度・待機/起床・割り込み後の切替・終了待ち：%u項目成功。",(unsigned)count+converted);
    size_t used=0; while(used<capacity && message[used]) ++used;
    if(used<capacity) snprintf(message+used,capacity-used,"\n4KiBの要求スタックを受け取り、保護付きの別スタック上で変換コードを実行。ゲーム全体の起動は未実装です。");
done:
    if(threads && !orre_threads_shutdown(threads,error,sizeof(error))) return 0;
    if(orre_runtime_active(&runtime)) orre_runtime_unbind(&runtime);
    orre_dispatch_set_current(NULL); orre_guest_window_close(&window); return ok;
#undef CHECK
#else
    char error[256];
    if(orre_threads_bind(NULL,NULL,NULL,NULL,error,sizeof(error))) return 0;
    snprintf(message,capacity,"Apple ARM64以外でのOSスレッド実行を拒否しました。実行成功の検証ではありません。"); return 1;
#endif
}
#ifdef ORRE_OS_THREADS_TEST_STANDALONE
int main(void) {
    char message[2048];
    for(unsigned repeat=0;repeat<2;++repeat)
        if(!orre_os_threads_self_test(message,sizeof(message))) { puts(message); return 1; }
    puts(message);
#ifdef ORRE_CONVERTED_OS_THREADS_PROBE
    puts("同一プロセスで2回のOS初期化・スレッド実行・解放を確認しました。");
#endif
    return 0;
}
#endif
