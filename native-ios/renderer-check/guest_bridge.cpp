#include "renderer_namespace.h"
#include "guest_bridge.h"
#include "sms_gx/gx_pc.h"
#include <stdint.h>
#include <thread>

extern "C" void orre_sms_GXSetMemoryAlias(const void *alias);

namespace {
OrreGuestWindow *held;
uint64_t generation;
std::thread::id owner;
int (*hasExecution)(const void *);
const void *executionContext;
}
extern "C" int orre_renderer_memory_active(void) { return held != nullptr; }
extern "C" OrreGuestWindow *orre_renderer_memory_window(void) {
    if(!held || held->generation!=generation ||
       orre_guest_base!=reinterpret_cast<uintptr_t>(held->reservation)) return nullptr;
    if (hasExecution ? !hasExecution(executionContext) : owner != std::this_thread::get_id()) return nullptr;
    return held;
}
extern "C" int orre_renderer_memory_set_execution_check(int (*has_execution)(const void *), const void *context) {
    if (!held || owner != std::this_thread::get_id() || held->generation!=generation ||
        bool(has_execution) != bool(context)) return 0;
    hasExecution=has_execution;
    executionContext=context;
    return 1;
}
extern "C" int orre_renderer_memory_acquire(OrreGuestWindow *window) {
    if(held || !window || !window->generation || !window->reservation || !window->mem1) return 0;
    const uintptr_t base=reinterpret_cast<uintptr_t>(window->reservation);
    if(!base || (base & UINT64_C(0xffffffff)) || orre_guest_base!=base ||
       reinterpret_cast<uintptr_t>(window->mem1)!=base+ORRE_MEM1_BASE ||
       (window->mem1_uncached && reinterpret_cast<uintptr_t>(window->mem1_uncached)!=base+ORRE_MEM1_UNCACHED_BASE) ||
       window->reservation_size<static_cast<size_t>(ORRE_MEM1_BASE)+ORRE_MAIN_SIZE ||
       window->runtime_users==UINT32_MAX) return 0;
    held=window; generation=window->generation; owner=std::this_thread::get_id(); ++window->runtime_users;
    GXPC_SetMemoryWindow(window->mem1,ORRE_MAIN_SIZE);
    orre_sms_GXSetMemoryAlias(window->mem1_uncached);
    GXPC_SetDefaultArrayBigEndian(1);
    return 1;
}
extern "C" int orre_renderer_memory_release(void) {
    if(!held || owner != std::this_thread::get_id() || held->generation!=generation ||
       orre_guest_base!=reinterpret_cast<uintptr_t>(held->reservation) || !held->runtime_users) return 0;
    /* GPU終了/資源破棄は呼出側が先に完了する。以降に古いMEM1を参照させない。 */
    GXPC_SetMemoryWindow(nullptr,0);
    GXPC_SetDefaultArrayBigEndian(0);
    --held->runtime_users; held=nullptr; generation=0;
    hasExecution=nullptr; executionContext=nullptr;
    return 1;
}
