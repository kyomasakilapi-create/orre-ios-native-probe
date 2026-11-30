#include "os_context.h"
#include <stdlib.h>
static OrreRuntime *required(void) {
    OrreRuntime *r=orre_runtime_current(); if(!r) abort(); return r;
}
void orre_context_switch(OrreRuntime *r,uint32_t address) {
    if(!orre_runtime_active(r)) abort();
    unsigned char *p=address ? orre_guest_pointer(r->window,address,ORRE_CONTEXT_SIZE) : NULL;
    if(address && !p) abort();
    orre_write_be32(r->window->mem1+0xd4,address);
    orre_write_be32(r->window->mem1+0xc0,address&0x3fffffff);
    if(p) {
        uint32_t status=orre_read_be32(p+0x19c);
        if(orre_read_be32(r->window->mem1+0xd8)==address) status|=0x2000;
        else status&=~UINT32_C(0x2000);
        orre_write_be32(p+0x19c,status);
    }
}
void *OSGetCurrentContext(void) {
    OrreRuntime *r=required(); uint32_t address=orre_read_be32(r->window->mem1+0xd4);
    if(!address) return NULL;
    void *p=orre_guest_pointer(r->window,address,ORRE_CONTEXT_SIZE); if(!p) abort(); return p;
}
void OSSetCurrentContext(void *context) {
    OrreRuntime *r=required(); uint32_t address;
    if(!context || !orre_guest_checked(r->window,context,ORRE_CONTEXT_SIZE,&address)) abort();
    orre_context_switch(r,address);
}
void OSClearContext(void *context) {
    OrreRuntime *r=required(); uint32_t address;
    unsigned char *p=orre_guest_checked(r->window,context,ORRE_CONTEXT_SIZE,&address);
    if(!p || !context) abort();
    p[0x1a0]=p[0x1a1]=p[0x1a2]=p[0x1a3]=0;
    if(orre_read_be32(r->window->mem1+0xd8)==address) orre_write_be32(r->window->mem1+0xd8,0);
}
