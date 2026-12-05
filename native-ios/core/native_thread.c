#include "native_thread.h"
#include <stdio.h>
#include <stdlib.h>
#if defined(__APPLE__) && defined(__aarch64__)
#include <pthread.h>
#elif defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#define ORRE_WIN64_THREADS 1
#include "guest_stack_win64.h"
#include <errno.h>
#include <process.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#if (defined(__APPLE__) && defined(__aarch64__)) || defined(ORRE_WIN64_THREADS)
struct OrreNativeThread {
    OrreThreadStack stack;
#ifdef _WIN32
    HANDLE native;
    void *result;
#else
    pthread_t native;
#endif
    OrreThreadEntry entry;
    void *context;
};

static _Thread_local OrreNativeThread *current_worker;
#ifdef _WIN32
static unsigned __stdcall run(void *context) {
    OrreNativeThread *thread = context;
    current_worker = thread;
    if (!orre_win64_stack_call(thread->stack.base, thread->stack.size, thread->entry, thread->context,
                               &thread->result, 1)) abort();
    current_worker = NULL;
    return 0;
}
#else
static void *run(void *context) {
    OrreNativeThread *thread=context;
    current_worker = thread;
    void *result = thread->entry(thread->context);
    current_worker = NULL;
    return result;
}
#endif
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
#elif defined(ORRE_WIN64_THREADS)
    const char *stack_error = orre_win64_nonlocal_stack_error();
    if (stack_error) return failure(error, capacity, stack_error, 0);
    OrreNativeThread *thread = calloc(1, sizeof(*thread));
    if (!thread) return failure(error, capacity, "スレッド管理領域を確保できません。", 0);
    if (!orre_thread_stack_acquire(window, &thread->stack, error, capacity)) {
        free(thread);
        return 0;
    }
    thread->entry = entry;
    thread->context = context;
    thread->stack.running = 1;
    const uintptr_t handle = _beginthreadex(NULL, 0, run, thread, 0, NULL);
    if (!handle) {
        const int code = errno;
        thread->stack.running = 0;
        if (!orre_thread_stack_release(&thread->stack, error, capacity)) abort();
        free(thread);
        return failure(error, capacity, "Windowsスレッドを開始できません。", code);
    }
    thread->native = (HANDLE)handle;
    *output = thread;
    return 1;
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
#elif defined(ORRE_WIN64_THREADS)
    OrreNativeThread *thread = *pointer;
    if (current_worker == thread) return failure(error, capacity, "自身の終了を待つことはできません。", 0);
    const DWORD wait = WaitForSingleObject(thread->native, INFINITE);
    if (wait != WAIT_OBJECT_0)
        return failure(error, capacity, "Windowsスレッドの終了を確認できません。",
                       (int)(wait == WAIT_FAILED ? GetLastError() : wait));
    if (!CloseHandle(thread->native))
        return failure(error, capacity, "Windowsスレッドのハンドルを閉じられません。", (int)GetLastError());
    *result = thread->result;
    thread->stack.running = 0;
    if (!orre_thread_stack_release(&thread->stack, error, capacity)) abort();
    free(thread);
    *pointer = NULL;
    return 1;
#else
    return failure(error,capacity,"ネイティブスレッド終了待ちはApple ARM64専用です。",0);
#endif
}
int orre_native_thread_stack(const OrreNativeThread *thread,uint32_t *address,size_t *size) {
#if (defined(__APPLE__) && defined(__aarch64__)) || defined(ORRE_WIN64_THREADS)
    if(!thread || !address || !size || !thread->stack.running) return 0;
    *address=thread->stack.address; *size=thread->stack.size; return 1;
#else
    (void)thread; (void)address; (void)size; return 0;
#endif
}

_Noreturn void orre_native_thread_exit(void) {
#if defined(__APPLE__) && defined(__aarch64__)
    if (!current_worker) abort();
    pthread_exit(NULL);
#elif defined(ORRE_WIN64_THREADS)
    if (!current_worker) abort();
    orre_win64_stack_exit();
#else
    abort();
#endif
}
