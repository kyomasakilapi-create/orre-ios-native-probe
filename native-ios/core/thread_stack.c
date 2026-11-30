#include "thread_stack.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#else
#include <sys/mman.h>
#endif
static int protect(unsigned char *base,size_t size,int writable) {
#ifdef _WIN32
    if(writable) return VirtualAlloc(base,size,MEM_COMMIT,PAGE_READWRITE)==base;
    return VirtualFree(base,size,MEM_DECOMMIT)!=0;
#elif defined(__APPLE__)
    return vm_protect(mach_task_self(),(vm_address_t)(uintptr_t)base,size,FALSE,
                      writable ? VM_PROT_READ|VM_PROT_WRITE : VM_PROT_NONE)==KERN_SUCCESS;
#else
    return mprotect(base,size,writable ? PROT_READ|PROT_WRITE : PROT_NONE)==0;
#endif
}
static int failure(char *error,size_t capacity,const char *message) {
    if(error && capacity) snprintf(error,capacity,"%s",message);
    return 0;
}
int orre_thread_stack_acquire(OrreGuestWindow *window,OrreThreadStack *stack,char *error,size_t capacity) {
    if(!window || !window->generation || !window->reservation || !stack || stack->window ||
       orre_guest_base!=(uint64_t)(uintptr_t)window->reservation)
        return failure(error,capacity,"スレッドスタックの取得状態が不正です。");
    unsigned slot=0;
    while(slot<ORRE_THREAD_STACK_COUNT && (window->thread_stack_leases&(UINT32_C(1)<<slot))) ++slot;
    if(slot==ORRE_THREAD_STACK_COUNT) return failure(error,capacity,"スレッドスタック16枠を使用中です。");
    uint32_t address=ORRE_THREAD_STACK_BASE+slot*ORRE_THREAD_STACK_SLOT+ORRE_STACK_GUARD;
    size_t size=ORRE_THREAD_STACK_SLOT-2*ORRE_STACK_GUARD;
    unsigned char *base=(unsigned char *)window->reservation+address;
    if(!protect(base,size,1)) return failure(error,capacity,"スレッドスタックの保護設定に失敗しました。");
    memset(base,0,size);
    *stack=(OrreThreadStack){window,window->generation,slot,address,base,size,0};
    window->thread_stack_leases|=UINT32_C(1)<<slot; return 1;
}
int orre_thread_stack_release(OrreThreadStack *stack,char *error,size_t capacity) {
    if(!stack || !stack->window || stack->slot>=ORRE_THREAD_STACK_COUNT || stack->running ||
       stack->generation!=stack->window->generation ||
       orre_guest_base!=(uint64_t)(uintptr_t)stack->window->reservation ||
       !(stack->window->thread_stack_leases&(UINT32_C(1)<<stack->slot)))
        return failure(error,capacity,"使用中または世代の異なるスタックを解放できません。");
    if(!protect(stack->base,stack->size,0)) return failure(error,capacity,"スレッドスタックの保護解除に失敗しました。");
    stack->window->thread_stack_leases&=~(UINT32_C(1)<<stack->slot);
    *stack=(OrreThreadStack){0}; return 1;
}
