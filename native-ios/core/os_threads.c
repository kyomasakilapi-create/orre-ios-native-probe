#include "os_threads.h"
#include "native_thread.h"
#include "os_context.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if (defined(__APPLE__) && defined(__aarch64__)) || \
    (defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64)))
#include <limits.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef SRWLOCK ThreadLock;
typedef CONDITION_VARIABLE ThreadCondition;
static int lock_init(ThreadLock *lock) { InitializeSRWLock(lock); return 1; }
static void lock_destroy(ThreadLock *lock) { (void)lock; }
static void lock_acquire(ThreadLock *lock) { AcquireSRWLockExclusive(lock); }
static void lock_release(ThreadLock *lock) { ReleaseSRWLockExclusive(lock); }
static int condition_init(ThreadCondition *condition) { InitializeConditionVariable(condition); return 1; }
static void condition_destroy(ThreadCondition *condition) { (void)condition; }
static void condition_wait(ThreadCondition *condition,ThreadLock *lock) {
    // 待機とロックの解放を一体で行い、復帰時は同じ排他ロックを保持する。
    if(!SleepConditionVariableSRW(condition,lock,INFINITE,0)) abort();
}
static void condition_signal(ThreadCondition *condition) { WakeConditionVariable(condition); }
#else
#include <pthread.h>
typedef pthread_mutex_t ThreadLock;
typedef pthread_cond_t ThreadCondition;
static int lock_init(ThreadLock *lock) { return pthread_mutex_init(lock,NULL)==0; }
static void lock_destroy(ThreadLock *lock) { pthread_mutex_destroy(lock); }
static void lock_acquire(ThreadLock *lock) { pthread_mutex_lock(lock); }
static void lock_release(ThreadLock *lock) { pthread_mutex_unlock(lock); }
static int condition_init(ThreadCondition *condition) { return pthread_cond_init(condition,NULL)==0; }
static void condition_destroy(ThreadCondition *condition) { pthread_cond_destroy(condition); }
static void condition_wait(ThreadCondition *condition,ThreadLock *lock) { pthread_cond_wait(condition,lock); }
static void condition_signal(ThreadCondition *condition) { pthread_cond_signal(condition); }
#endif

#define THREADS (ORRE_THREAD_STACK_COUNT+1)
enum { READY=1,RUNNING=2,WAITING=4,FINISHED=8 };
typedef struct Thread Thread;
struct Thread {
    OrreThreads *owner;
    ThreadCondition condition;
    OrreNativeThread *native;
    OrreNativeFunction entry;
    uint32_t guest,parameter,queue,value,context;
    int state,suspend,priority,attribute,interrupts,cancelled,idle_signature;
    uint64_t sequence;
    uint64_t identity;
    void (*cancel_wait)(void *);
    void *cancel_wait_context;
};
struct OrreThreads {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    ThreadLock lock;
    Thread threads[THREADS],*running;
    uint64_t sequence;
    uint32_t idle_context,idle_thread,previous_context,previous_thread;
    int stopping,idling;
};
static _Thread_local Thread *self;
int orre_threads_has_execution(const void *ctx) {
    const OrreThreads *threads = ctx;
    return threads && self && self->owner == threads && threads->running == self;
}
static void be16(unsigned char *p,unsigned value) { p[0]=(unsigned char)(value>>8); p[1]=(unsigned char)value; }
static void *guest(OrreThreads *m,uint32_t address) { return address ? (unsigned char *)m->runtime->window->reservation+address : NULL; }
static unsigned char *memory(OrreThreads *m,uint32_t address,size_t size) {
    unsigned char *p=orre_guest_pointer(m->runtime->window,address,size); if(!p) abort(); return p;
}
static uint32_t logical(OrreThreads *m,const void *pointer) {
    uint32_t address; if(!orre_guest_logical(m->runtime->window,pointer,&address)) abort(); return address;
}
static OrreThreads *required(void) {
    if(!self || !orre_threads_has_execution(self->owner) || !orre_runtime_active(self->owner->runtime)) abort();
    return self->owner;
}
static void update(Thread *t) {
    unsigned char *p=memory(t->owner,t->guest,0x318);
    be16(p+0x2c8,(t->state==FINISHED && (t->attribute&1)) ? 0 : (unsigned)t->state);
    be16(p+0x2ca,(unsigned)t->attribute); orre_write_be32(p+0x2cc,(uint32_t)t->suspend);
    orre_write_be32(p+0x2d0,(uint32_t)t->priority); orre_write_be32(p+0x2d4,(uint32_t)t->priority);
    orre_write_be32(p+0x2d8,t->value); orre_write_be32(p+0x2dc,t->queue);
}
static Thread *find(OrreThreads *m,uint32_t address) {
    for(unsigned i=0;i<THREADS;++i) if(m->threads[i].guest==address && m->threads[i].state) return m->threads+i;
    return NULL;
}
static void queue_rebuild(OrreThreads *m,uint32_t address) {
    Thread *items[THREADS]; size_t n=0;
    for(unsigned i=0;i<THREADS;++i) {
        Thread *t=m->threads+i;
        if(t->state==WAITING && t->queue==address) {
            size_t j=n;
            while(j && (items[j-1]->priority>t->priority ||
                         (items[j-1]->priority==t->priority && items[j-1]->sequence>t->sequence))) {
                items[j]=items[j-1]; --j;
            }
            items[j]=t; ++n;
        }
    }
    unsigned char *q=memory(m,address,8);
    orre_write_be32(q,n ? items[0]->guest : 0); orre_write_be32(q+4,n ? items[n-1]->guest : 0);
    for(size_t i=0;i<n;++i) {
        unsigned char *p=memory(m,items[i]->guest,0x318);
        orre_write_be32(p+0x2e0,i+1<n ? items[i+1]->guest : 0);
        orre_write_be32(p+0x2e4,i ? items[i-1]->guest : 0);
    }
}
static void wake(OrreThreads *m,uint32_t queue) {
    for(unsigned i=0;i<THREADS;++i) {
        Thread *t=m->threads+i;
        if(t->state==WAITING && t->queue==queue) {
            t->queue=0; t->state=READY; t->sequence=++m->sequence; update(t);
            memset(memory(m,t->guest,0x318)+0x2e0,0,8);
        }
    }
    queue_rebuild(m,queue);
}
static Thread *best(OrreThreads *m) {
    Thread *chosen=NULL;
    for(unsigned i=0;i<THREADS;++i) {
        Thread *t=m->threads+i;
        if(t->state!=READY || t->suspend) continue;
        if(!chosen || t->priority<chosen->priority || (t->priority==chosen->priority && t->sequence<chosen->sequence)) chosen=t;
    }
    return chosen;
}
static void wait_turn(OrreThreads *m,Thread *t) {
    while(!m->stopping && !t->cancelled && m->running!=t) condition_wait(&t->condition,&m->lock);
    if(m->stopping || t->cancelled) {
        void (*cancel)(void *) = t->cancel_wait;
        void *context = t->cancel_wait_context;
        t->cancel_wait = NULL;
        t->cancel_wait_context = NULL;
        lock_release(&m->lock);
        if(cancel) cancel(context);
        orre_native_thread_exit();
    }
}
/* 呼出側はlockを保持。明示的な待機以外は、高優先度の実行可能な子へだけ切り替える。 */
static void select_thread(OrreThreads *m,int rotate) {
    Thread *old=self;
    if(m->runtime->polling) return;
    Thread *next=best(m);
    if(old->state==RUNNING) {
        if(!rotate && (!m->runtime->interrupts || !next || next->priority>=old->priority)) return;
        old->state=READY; old->sequence=++m->sequence; update(old); next=best(m);
    }
    if(!next) {
        uint32_t saved=logical(m,OSGetCurrentContext()); m->idling=1;
        orre_write_be32(m->runtime->window->mem1+0xe4,0);
        orre_context_switch(m->runtime,m->idle_context);
        while(!(next=best(m))) {
            lock_release(&m->lock); int progress=orre_runtime_wait(m->runtime); lock_acquire(&m->lock);
            if(!progress) abort(); /* 起床元も実行可能なスレッドもない場合は成功扱いしない。 */
        }
        m->idling=0; orre_context_switch(m->runtime,saved);
    }
    if(next==old) { old->state=RUNNING; update(old); orre_write_be32(m->runtime->window->mem1+0xe4,old->guest); return; }
    old->interrupts=m->runtime->interrupts; old->context=logical(m,OSGetCurrentContext());
    m->running=next; next->state=RUNNING; update(next); orre_context_switch(m->runtime,next->context);
    orre_write_be32(m->runtime->window->mem1+0xe4,next->guest);
    m->runtime->interrupts=next->interrupts;
    condition_signal(&next->condition); wait_turn(m,old);
}
static void safe(void *context) {
    OrreThreads *m=required(); if(m!=context) abort();
    lock_acquire(&m->lock); select_thread(m,0); lock_release(&m->lock);
}
/* 呼出側はlockを保持。実行権を次へ渡してlockを解放する。 */
static void finish_thread(OrreThreads *m,Thread *t,void *value) {
    t->value=logical(m,value); t->state=FINISHED; t->queue=0; update(t); wake(m,t->guest+0x2e8);
    Thread *next=best(m);
    if(!next) {
        m->idling=1; orre_context_switch(m->runtime,m->idle_context);
        orre_write_be32(m->runtime->window->mem1+0xe4,0);
        while(!(next=best(m))) {
            lock_release(&m->lock); int progress=orre_runtime_wait(m->runtime); lock_acquire(&m->lock);
            if(!progress) abort();
        }
        m->idling=0;
    }
    m->running=next; next->state=RUNNING; update(next); orre_context_switch(m->runtime,next->context);
    orre_write_be32(m->runtime->window->mem1+0xe4,next->guest);
    m->runtime->interrupts=next->interrupts;
    condition_signal(&next->condition); lock_release(&m->lock); self=NULL;
}
static void *worker(void *context) {
    Thread *t=context; OrreThreads *m=t->owner; self=t;
    lock_acquire(&m->lock); wait_turn(m,t); lock_release(&m->lock);
    void *value=NULL;
    if(t->idle_signature==1) ((void (*)(void))t->entry)();
    else if(t->idle_signature==2) ((void (*)(void *))t->entry)(guest(m,t->parameter));
    else value=((void *(*)(void *))t->entry)(guest(m,t->parameter));
    lock_acquire(&m->lock); finish_thread(m,t,value);
    return NULL;
}
static void reap(Thread *t) {
    void *result=NULL; char error[256];
    if(t->native && !orre_native_thread_join(&t->native,&result,error,sizeof(error))) abort();
    t->guest=t->queue=t->value=0; t->state=t->cancelled=t->idle_signature=0; t->entry=NULL;
}
OrreThreads *orre_threads_bind(OrreRuntime *runtime,OrreDispatchState *dispatch,void *main_thread,void *idle_context,char *error,size_t capacity) {
    uint32_t address,idle;
    if(self || !orre_runtime_active(runtime) || runtime->safepoint || !dispatch ||
       dispatch->window!=runtime->window || dispatch->generation!=runtime->generation ||
       !orre_guest_checked(runtime->window,main_thread,0x318,&address) || !address || !idle_context ||
       !orre_guest_checked(runtime->window,idle_context,ORRE_CONTEXT_SIZE,&idle) ||
       (address<idle+ORRE_CONTEXT_SIZE && idle<address+0x318)) goto invalid;
    OrreThreads *m=calloc(1,sizeof(*m)); if(!m) goto invalid;
    if(!lock_init(&m->lock)) { free(m); goto invalid; }
    unsigned n=0;
    for(;n<THREADS;++n) if(!condition_init(&m->threads[n].condition)) break;
    if(n!=THREADS) {
        while(n) condition_destroy(&m->threads[--n].condition);
        lock_destroy(&m->lock); free(m); goto invalid;
    }
    m->runtime=runtime; m->dispatch=dispatch; m->idle_context=idle;
    m->previous_thread=orre_read_be32(runtime->window->mem1+0xe4);
    m->previous_context=logical(m,OSGetCurrentContext()); memset(memory(m,idle,ORRE_CONTEXT_SIZE),0,ORRE_CONTEXT_SIZE);
    Thread *t=m->threads; t->owner=m; t->guest=address; t->state=RUNNING; t->priority=16; t->interrupts=runtime->interrupts;
    memset(memory(m,address,0x318),0,0x318); update(t);
    t->context=address; orre_context_switch(runtime,address); orre_write_be32(runtime->window->mem1+0xe4,address);
    m->running=t; self=t; ++runtime->dependents;
    runtime->safepoint=safe; runtime->safepoint_context=m; return m;
invalid:
    if(error && capacity) snprintf(error,capacity,"OSスレッド基盤の初期化条件または資源確保が不正です。");
    return NULL;
}
int orre_threads_shutdown(OrreThreads *m,char *error,size_t capacity) {
    if(!m || !self || self!=m->threads || m->running!=self || m->runtime->polling) return 0;
    lock_acquire(&m->lock); m->stopping=1;
    for(unsigned i=1;i<THREADS;++i) condition_signal(&m->threads[i].condition);
    lock_release(&m->lock);
    for(unsigned i=1;i<THREADS;++i) {
        Thread *t=m->threads+i; void *result=NULL;
        if(t->native && !orre_native_thread_join(&t->native,&result,error,capacity)) return 0;
        if(t->guest) {
            if(t->queue) memset(memory(m,t->queue,8),0,8);
            t->state=FINISHED; t->attribute=1; t->queue=0; update(t);
            memset(memory(m,t->guest,0x318)+0x2e0,0,8);
        }
    }
    m->runtime->safepoint=NULL; m->runtime->safepoint_context=NULL; --m->runtime->dependents;
    orre_context_switch(m->runtime,m->previous_context);
    orre_write_be32(m->runtime->window->mem1+0xe4,m->previous_thread); self=NULL;
    for(unsigned i=0;i<THREADS;++i) condition_destroy(&m->threads[i].condition);
    lock_destroy(&m->lock); free(m); return 1;
}
static int32_t create_thread(void *pointer,void *entry,void *parameter,void *stack,uint32_t size,
                             int32_t priority,uint16_t attribute,int idle_signature) {
    OrreThreads *m=required(); uint32_t address,fn,param,top; char error[256];
    if(priority<0 || priority>31 || attribute>1 || size<16 ||
       !orre_guest_checked(m->runtime->window,pointer,0x318,&address) || !address ||
       !orre_guest_logical(m->runtime->window,entry,&fn) || !orre_guest_logical(m->runtime->window,parameter,&param) ||
       !orre_guest_logical(m->runtime->window,stack,&top) || top<size ||
       !orre_guest_pointer(m->runtime->window,top-size,size)) return 0;
    if(address<top && top-size<address+0x318) return 0;
    OrreNativeFunction native=orre_dispatch_lookup(m->dispatch,fn); if(!native) return 0;
    lock_acquire(&m->lock); Thread *t=find(m,address);
    if(t && (t==self || t->state!=FINISHED || !(t->attribute&1))) { lock_release(&m->lock); return 0; }
    if(t) reap(t);
    if(!t) for(unsigned i=1;i<THREADS;++i) {
        Thread *candidate=m->threads+i;
        if(!candidate->state) { t=candidate; break; }
        if(candidate->state==FINISHED && (candidate->attribute&1)) { reap(candidate); t=candidate; break; }
    }
    if(!t) { lock_release(&m->lock); return 0; }
    for(unsigned i=0;i<THREADS;++i) {
        Thread *other=m->threads+i;
        if(other!=t && other->state && address<other->guest+0x318 && other->guest<address+0x318) {
            lock_release(&m->lock); return 0;
        }
    }
    t->owner=m; t->guest=address; t->entry=native; t->parameter=param; t->queue=t->value=0;
    t->cancelled=0; t->idle_signature=idle_signature;
    t->state=READY; t->suspend=1; t->priority=priority; t->attribute=attribute; t->interrupts=1; t->sequence=++m->sequence; t->context=address;
    t->identity=t->sequence;
    memset(memory(m,address,0x318),0,0x318); update(t);
    unsigned char *data=memory(m,address,0x318);
    orre_write_be32(data+4,top-8); orre_write_be32(data+0x198,fn);
    orre_write_be32(data+0x19c,0x9032);
    orre_write_be32(data+0x304,top); orre_write_be32(data+0x308,top-size);
    orre_write_be32(memory(m,top-size,4),0xdeadbabe);
    if(!orre_native_thread_start(m->runtime->window,worker,t,&t->native,error,sizeof(error))) {
        t->state=0; memset(data,0,0x318); lock_release(&m->lock); return 0;
    }
    lock_release(&m->lock); return 1;
}
int32_t OSCreateThread(void *pointer,void *entry,void *parameter,void *stack,uint32_t size,int32_t priority,uint16_t attribute) {
    return create_thread(pointer,entry,parameter,stack,size,priority,attribute,0);
}
int32_t OSResumeThread(void *pointer) {
    OrreThreads *m=required(); lock_acquire(&m->lock); Thread *t=find(m,logical(m,pointer));
    if(!t || t->state==FINISHED) { lock_release(&m->lock); return -1; }
    int old=t->suspend;
    if(old) { --t->suspend; t->sequence=++m->sequence; update(t); }
    select_thread(m,0); lock_release(&m->lock); return old;
}
int32_t OSSuspendThread(void *pointer) {
    OrreThreads *m=required(); lock_acquire(&m->lock); Thread *t=find(m,logical(m,pointer));
    if(!t || t->state==FINISHED || t->suspend==INT_MAX) { lock_release(&m->lock); return -1; }
    int old=t->suspend++; update(t);
    if(t==self) { if(m->runtime->polling) abort(); t->state=READY; update(t); select_thread(m,1); }
    lock_release(&m->lock); return old;
}
void *OSGetCurrentThread(void) { return self ? (required()->idling ? NULL : guest(self->owner,self->guest)) : NULL; }
void OSYieldThread(void) {
    OrreThreads *m=required();
    // 原作の描画待ちもここを通る。映像や描画の通知はスレッドを切り替える前に届ける。
    orre_runtime_poll(m->runtime);
    lock_acquire(&m->lock);
    select_thread(m,1);
    lock_release(&m->lock);
}
void OSInitThreadQueue(void *pointer) {
    OrreThreads *m=required(); lock_acquire(&m->lock); uint32_t address=logical(m,pointer);
    for(unsigned i=0;i<THREADS;++i) if(m->threads[i].queue==address && m->threads[i].state==WAITING) abort();
    memset(memory(m,address,8),0,8); lock_release(&m->lock);
}
void orre_threads_sleep_scoped(void *pointer, void (*cancel)(void *), void *context) {
    OrreThreads *m=required(); lock_acquire(&m->lock);
    if(m->runtime->polling || self->cancel_wait) abort();
    self->cancel_wait = cancel;
    self->cancel_wait_context = context;
    self->queue=logical(m,pointer); self->state=WAITING; self->sequence=++m->sequence;
    update(self); queue_rebuild(m,self->queue); select_thread(m,1);
    self->cancel_wait = NULL;
    self->cancel_wait_context = NULL;
    lock_release(&m->lock);
}
void OSSleepThread(void *pointer) { orre_threads_sleep_scoped(pointer, NULL, NULL); }
void OSWakeupThread(void *pointer) {
    OrreThreads *m=required(); lock_acquire(&m->lock); wake(m,logical(m,pointer));
    select_thread(m,0); lock_release(&m->lock);
}
int32_t OSSetThreadPriority(void *pointer,int32_t priority) {
    if(priority<0 || priority>31) return 0;
    OrreThreads *m=required(); lock_acquire(&m->lock); Thread *t=find(m,logical(m,pointer));
    if(!t || t->state==FINISHED) { lock_release(&m->lock); return 0; }
    t->priority=priority; update(t); if(t->queue) queue_rebuild(m,t->queue);
    select_thread(m,0); lock_release(&m->lock); return 1;
}
int32_t OSGetThreadPriority(void *pointer) {
    OrreThreads *m=required(); Thread *t=find(m,logical(m,pointer)); return t ? t->priority : -1;
}
int32_t OSJoinThread(void *pointer,void *value) {
    OrreThreads *m=required(); lock_acquire(&m->lock); Thread *t=find(m,logical(m,pointer));
    if(!t || t==self || (t->attribute&1)) { lock_release(&m->lock); return 0; }
    uint64_t identity=t->identity;
    while(t->state!=FINISHED) {
        if(m->runtime->polling) abort();
        self->queue=t->guest+0x2e8; self->state=WAITING; self->sequence=++m->sequence;
        update(self); queue_rebuild(m,self->queue); select_thread(m,1);
        if(t->identity!=identity || (t->attribute&1) || !t->state) { lock_release(&m->lock); return 0; }
    }
    if(value) orre_write_be32(memory(m,logical(m,value),4),t->value);
    be16(memory(m,t->guest,0x318)+0x2c8,0); reap(t);
    lock_release(&m->lock); return 1;
}
void OSDetachThread(void *pointer) {
    OrreThreads *m=required(); lock_acquire(&m->lock); Thread *t=find(m,logical(m,pointer));
    if(!t || t==m->threads) abort();
    t->attribute=1; update(t); wake(m,t->guest+0x2e8);
    if(t->state==FINISHED) reap(t);
    select_thread(m,0);
    lock_release(&m->lock);
}

void *OSSetIdleFunction(void *entry,void *parameter,void *stack,uint32_t size) {
    OrreThreads *m=required();
    lock_acquire(&m->lock);
    Thread *idle=m->idle_thread ? find(m,m->idle_thread) : NULL;
    if(!entry && idle && idle->state!=FINISHED) {
        if(idle==self) {
            finish_thread(m,idle,NULL);
            orre_native_thread_exit();
        }
        uint32_t queue=idle->queue;
        idle->cancelled=1; idle->state=FINISHED; idle->queue=0; update(idle);
        if(queue) queue_rebuild(m,queue);
        condition_signal(&idle->condition); lock_release(&m->lock);
        reap(idle);
        return NULL;
    }
    int can_create=entry && (!idle || idle->state==FINISHED);
    lock_release(&m->lock);
    if(!can_create) return NULL;
    uint32_t address;
    if(!orre_guest_logical(m->runtime->window,entry,&address)) return NULL;
    const char *signature=orre_dispatch_word_signature(address);
    if(!signature || (strcmp(signature,"v") && strcmp(signature,"vp"))) return NULL;
    if(!m->idle_thread) m->idle_thread=orre_guest_low_alloc(m->runtime->window,0x318);
    if(!m->idle_thread) return NULL;
    void *record=guest(m,m->idle_thread);
    if(!create_thread(record,entry,parameter,stack,size,31,1,signature[1] ? 2 : 1)) return NULL;
    (void)OSResumeThread(record);
    return record;
}
#else
struct OrreThreads { int unavailable; };
int orre_threads_has_execution(const void *ctx) {
    (void)ctx;
    return 0;
}
OrreThreads *orre_threads_bind(OrreRuntime *r,OrreDispatchState *d,void *t,void *idle,char *error,size_t capacity) {
    (void)r; (void)d; (void)t; (void)idle;
    if(error && capacity) snprintf(error,capacity,"OSスレッドの実行にはApple ARM64か、Windows x64実行基盤の有効化が必要です。");
    return NULL;
}
int orre_threads_shutdown(OrreThreads *t,char *error,size_t capacity) {
    (void)t; (void)error; (void)capacity; return 0;
}
void *OSSetIdleFunction(void *entry,void *parameter,void *stack,uint32_t size) {
    (void)entry; (void)parameter; (void)stack; (void)size; return NULL;
}
#endif
