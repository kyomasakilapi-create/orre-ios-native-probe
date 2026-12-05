#include "native_thread.h"
#include "thread_test.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#endif
static int protected_as(void *pointer,int writable) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION info;
    if(!VirtualQuery(pointer,&info,sizeof(info))) return 0;
    return writable ? info.State==MEM_COMMIT && info.Protect==PAGE_READWRITE :
                      info.State==MEM_RESERVE || info.Protect==PAGE_NOACCESS;
#elif defined(__APPLE__)
    _Static_assert(sizeof(vm_address_t)==8,"64bitのDarwin VM APIが必要です");
    vm_address_t address=(vm_address_t)(uintptr_t)pointer; vm_size_t size=0;
    vm_region_basic_info_data_64_t info; mach_msg_type_number_t count=VM_REGION_BASIC_INFO_COUNT_64;
    mach_port_t object=MACH_PORT_NULL;
    kern_return_t code=vm_region_64(mach_task_self(),&address,&size,VM_REGION_BASIC_INFO_64,
                                      (vm_region_info_t)&info,&count,&object);
    if(object!=MACH_PORT_NULL) mach_port_deallocate(mach_task_self(),object);
    if(code!=KERN_SUCCESS || address>(uintptr_t)pointer || (uintptr_t)pointer-address>=size) return 0;
    return info.protection==(writable ? VM_PROT_READ|VM_PROT_WRITE : VM_PROT_NONE);
#else
    (void)pointer; (void)writable; return 0;
#endif
}
#ifdef ORRE_CONVERTED_THREAD_PROBE
extern uint32_t orre_thread_probe(uint32_t *words);
typedef struct { OrreGuestWindow *window; unsigned char *words; uint32_t local,converted; } TestContext;
static void *converted_entry(void *pointer) {
    TestContext *ctx=pointer; volatile uint32_t local=123;
    if(!orre_guest_logical(ctx->window,(const void *)&local,&ctx->local)) return NULL;
    ctx->converted=orre_thread_probe((uint32_t *)ctx->words); return pointer;
}
#endif
int orre_thread_stacks_self_test(char *message,size_t capacity) {
    if(!message || !capacity) return 0;
    OrreGuestWindow window={0}; OrreThreadStack leases[ORRE_THREAD_STACK_COUNT]={0},another={0};
    OrreNativeThread *thread=NULL; char error[512]={0}; int count=0,ok=0;
    void *returned=NULL;
#define CHECK(x) do { if(!(x)) { snprintf(message,capacity,"スレッド基盤の検証失敗：行%d %s",__LINE__,error); goto done; } ++count; } while(0)
    CHECK(orre_guest_window_open(&window));
    CHECK(orre_guest_mem1(&window,0x81800000,1)==NULL);
    unsigned char *extended=orre_guest_main(&window,0x81ffffff,1);
    CHECK(extended!=NULL); *extended=0x5a; CHECK(*extended==0x5a);
    CHECK(orre_guest_main(&window,0x81ffffff,2)==NULL);
    CHECK(orre_guest_main(&window,0x82000000,1)==NULL);
    CHECK(protected_as(extended,1));
    CHECK(orre_guest_pointer(&window,ORRE_THREAD_STACK_BASE+ORRE_STACK_GUARD,1)==NULL);
    for(unsigned i=0;i<ORRE_THREAD_STACK_COUNT;++i) {
        OrreThreadStack *s=leases+i;
        CHECK(orre_thread_stack_acquire(&window,s,error,sizeof(error)));
        CHECK(s->slot==i && s->address==ORRE_THREAD_STACK_BASE+i*ORRE_THREAD_STACK_SLOT+ORRE_STACK_GUARD);
        CHECK(orre_guest_pointer(&window,s->address,s->size)==s->base);
        CHECK(protected_as(s->base,1) && protected_as(s->base+s->size-1,1));
        CHECK(protected_as(s->base-1,0) && protected_as(s->base+s->size,0));
        CHECK(orre_guest_pointer(&window,s->address-1,1)==NULL && orre_guest_pointer(&window,s->address+(uint32_t)s->size,1)==NULL);
        s->base[0]=(unsigned char)(i+1); s->base[s->size-1]=0xa5;
    }
    CHECK(!orre_thread_stack_acquire(&window,&another,error,sizeof(error)));
    orre_guest_window_close(&window); CHECK(window.reservation!=NULL);
    leases[0].running=1; CHECK(!orre_thread_stack_release(leases,error,sizeof(error))); leases[0].running=0;
    unsigned char *old_base=leases[0].base;
    CHECK(orre_thread_stack_release(leases,error,sizeof(error))); CHECK(protected_as(old_base,0));
    CHECK(!orre_thread_stack_release(leases,error,sizeof(error)));
    CHECK(orre_guest_pointer(&window,ORRE_THREAD_STACK_BASE+ORRE_STACK_GUARD,1)==NULL);
    CHECK(orre_thread_stack_acquire(&window,leases,error,sizeof(error)));
    CHECK(leases[0].base==old_base && old_base[0]==0 && old_base[leases[0].size-1]==0);
    for(unsigned i=0;i<ORRE_THREAD_STACK_COUNT;++i) CHECK(orre_thread_stack_release(leases+i,error,sizeof(error)));
    CHECK(window.thread_stack_leases==0);
    CHECK(!orre_native_thread_join(&thread,&returned,error,sizeof(error)));
#ifdef ORRE_CONVERTED_THREAD_PROBE
    TestContext context={&window,orre_guest_main(&window,0x80009000,16),0,0};
    for(unsigned repeat=0;repeat<2;++repeat) {
        orre_write_be32(context.words,0xabcdef01); orre_write_be32(context.words+4,0);
        orre_write_be32(context.words+8,0); orre_write_be32(context.words+12,7);
        CHECK(orre_native_thread_start(&window,converted_entry,&context,&thread,error,sizeof(error)));
        uint32_t address=0; size_t size=0;
        CHECK(orre_native_thread_stack(thread,&address,&size));
        orre_guest_window_close(&window); CHECK(window.reservation!=NULL && window.thread_stack_leases!=0);
        CHECK(orre_native_thread_join(&thread,&returned,error,sizeof(error)));
        CHECK(thread==NULL && returned==&context && window.thread_stack_leases==0);
        CHECK(context.local>=address && context.local<address+size);
        CHECK(context.converted>=address && context.converted<address+size);
        CHECK(orre_read_be32(context.words+4)==context.converted);
        CHECK(orre_read_be32(context.words+8)==(UINT32_C(0xabcdef01)^UINT32_C(0x12345678))+7);
        CHECK(protected_as((unsigned char *)window.reservation+address,0));
    }
#else
    CHECK(!orre_native_thread_start(&window,NULL,NULL,&thread,error,sizeof(error)));
#endif
    ok=1;
    snprintf(message,capacity,"拡張32MiB窓・スレッド用16枠・両端保護・使用中の解放拒否：%d項目成功。",count);
#ifdef ORRE_CONVERTED_THREAD_PROBE
    size_t used=strlen(message);
#ifdef _WIN32
    snprintf(message+used,capacity-used,"\nWindowsのホストスレッド上で32bit変換コードを2回実行し、自動変数のアドレスとバイト順を確認しました。");
#else
    snprintf(message+used,capacity-used,"\n独立したpthread上の32bit変換コードを2回実行し、自動変数のアドレスとバイト順も確認。この項目はスレッド用メモリーの検証です。");
#endif
#endif
done:
    if(thread && !orre_native_thread_join(&thread,&returned,error,sizeof(error))) return 0;
    for(unsigned i=0;i<ORRE_THREAD_STACK_COUNT;++i)
        if(leases[i].window) orre_thread_stack_release(leases+i,error,sizeof(error));
    orre_guest_window_close(&window); return ok;
#undef CHECK
}
#ifdef ORRE_THREAD_TEST_STANDALONE
int main(void) {
    char message[2048];
    for(unsigned repeat=0;repeat<2;++repeat)
        if(!orre_thread_stacks_self_test(message,sizeof(message))) { puts(message); return 1; }
    puts(message); puts("同一プロセスで2回の取得・実行・解放を確認しました。"); return 0;
}
#endif
