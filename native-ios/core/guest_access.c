#include "guest_access.h"
int orre_guest_logical(const OrreGuestWindow *window, const void *pointer, uint32_t *address) {
    uintptr_t p = (uintptr_t)pointer;
    if (!window || !window->reservation || !window->generation || !address ||
        orre_guest_base != (uint64_t)(uintptr_t)window->reservation) return 0;
    if (p > UINT32_MAX && ((uint64_t)p >> 32) != (orre_guest_base >> 32)) return 0;
    *address = (uint32_t)p; return 1;
}
void *orre_guest_pointer(OrreGuestWindow *window, uint32_t address, size_t length) {
    uint32_t checked;
    if (!orre_guest_logical(window, (void *)(uintptr_t)address, &checked)) return NULL;
    if (address >= ORRE_STACK_BASE + ORRE_STACK_GUARD &&
        address <= ORRE_STACK_BASE + ORRE_STACK_SIZE - ORRE_STACK_GUARD) {
        uint32_t offset = address - ORRE_STACK_BASE - ORRE_STACK_GUARD;
        size_t size = ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD;
        if (!window->stack || length > size - offset) return NULL;
        return window->stack + offset;
    }
    if(address>=ORRE_THREAD_STACK_BASE && address<ORRE_THREAD_STACK_BASE+ORRE_THREAD_STACK_COUNT*ORRE_THREAD_STACK_SLOT) {
        uint32_t relative=address-ORRE_THREAD_STACK_BASE,slot=relative/ORRE_THREAD_STACK_SLOT;
        uint32_t offset=relative%ORRE_THREAD_STACK_SLOT;
        if(!(window->thread_stack_leases&(UINT32_C(1)<<slot)) || offset<ORRE_STACK_GUARD ||
           offset>ORRE_THREAD_STACK_SLOT-ORRE_STACK_GUARD ||
           length>ORRE_THREAD_STACK_SLOT-ORRE_STACK_GUARD-offset) return NULL;
        return (unsigned char *)window->reservation+address;
    }
    return orre_guest_data(window, address, length);
}
void *orre_guest_checked(OrreGuestWindow *window, const void *pointer, size_t length, uint32_t *address) {
    uint32_t a;
    if (!orre_guest_logical(window, pointer, &a)) return NULL;
    void *p = orre_guest_pointer(window, a, length);
    if (p && address) *address = a;
    return p;
}
int orre_guest_string(OrreGuestWindow *window, const void *pointer, char *destination, size_t capacity) {
    uint32_t a;
    if (!destination || !capacity || !pointer || !orre_guest_logical(window, pointer, &a)) return 0;
    for (size_t i=0; i<capacity; ++i) {
        if (i > UINT32_MAX-a) return 0;
        const unsigned char *p = orre_guest_pointer(window, a+(uint32_t)i, 1);
        if (!p) return 0;
        destination[i]=(char)*p;
        if (!*p) return 1;
    }
    destination[capacity-1]=0; return 0;
}
