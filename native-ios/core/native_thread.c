#include "native_thread.h"
#include <stdio.h>
#if defined(__APPLE__) && defined(__aarch64__)
#include <pthread.h>
#include <stdlib.h>
struct OrreNativeThread {
    OrreThreadStack stack;
    pthread_t native;
    OrreThreadEntry entry;
    void *context;
};
static void *run(void *context) {
    OrreNativeThread *thread=context;
    return thread->entry(thread->context);
}
#endif
static int failure(char *error,size_t capacity,const char *message,int code) {
    if(error && capacity) snprintf(error,capacity,"%s (%d)",message,code);
    return 0;
}
int orre_native_thread_start(OrreGuestWindow *window,OrreThreadEntry entry,void *context,
                             OrreNativeThread **output,char *error,size_t capacity) {
    if(!output || *output || !entry) return failure(error,capacity,"スレッド開始の入力が不正です。",0);
#if defined(__APPLE__) && defined(__aarch64__)
    OrreNativeThread *thread=calloc(1,sizeof(*thread));
    if(!thread) return failure(error,capacity,"スレッド管理領域を確保できません。",0);
    if(!orre_thread_stack_acquire(window,&thread->stack,error,capacity)) { free(thread); return 0; }
    pthread_attr_t attributes;
    int code=pthread_attr_init(&attributes);
    if(!code) {
        code=pthread_attr_setguardsize(&attributes,0);
        if(!code) code=pthread_attr_setstack(&attributes,thread->stack.base,thread->stack.size);
        if(!code) {
            thread->entry=entry; thread->context=context; thread->stack.running=1;
            code=pthread_create(&thread->native,&attributes,run,thread);
            if(code) thread->stack.running=0;
        }
        pthread_attr_destroy(&attributes);
    }
    if(code) {
        if(!orre_thread_stack_release(&thread->stack,error,capacity)) abort();
        free(thread); return failure(error,capacity,"独自スタックのpthreadを開始できません。",code);
    }
    *output=thread; return 1;
#else
    (void)window; (void)context;
    return failure(error,capacity,"ネイティブスレッド実行はApple ARM64専用です。",0);
#endif
}
int orre_native_thread_join(OrreNativeThread **pointer,void **result,char *error,size_t capacity) {
    if(result) *result=NULL;
    if(!pointer || !*pointer || !result) return failure(error,capacity,"スレッド終了待ちの入力が不正です。",0);
#if defined(__APPLE__) && defined(__aarch64__)
    OrreNativeThread *thread=*pointer;
    if(pthread_equal(pthread_self(),thread->native)) return failure(error,capacity,"自身の終了を待つことはできません。",0);
    int code=pthread_join(thread->native,result);
    if(code) return failure(error,capacity,"pthreadの終了を確認できません。",code);
    thread->stack.running=0;
    if(!orre_thread_stack_release(&thread->stack,error,capacity)) abort();
    free(thread); *pointer=NULL; return 1;
#else
    return failure(error,capacity,"ネイティブスレッド終了待ちはApple ARM64専用です。",0);
#endif
}
int orre_native_thread_stack(const OrreNativeThread *thread,uint32_t *address,size_t *size) {
#if defined(__APPLE__) && defined(__aarch64__)
    if(!thread || !address || !size || !thread->stack.running) return 0;
    *address=thread->stack.address; *size=thread->stack.size; return 1;
#else
    (void)thread; (void)address; (void)size; return 0;
#endif
}
