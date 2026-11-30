#ifndef ORRE_GX_ABI_COMPAT_H
#define ORRE_GX_ABI_COMPAT_H
#include "renderer_namespace.h"
#include <dolphin/gx.h>
#include "guest_bridge.h"
extern "C" {
#include "guest_access.h"
}
#include <cstdio>
#include <cstdlib>
#include <cstring>
using gptr=uint32_t;
[[noreturn]] inline void orre_gx_abi_fail() {
    std::fputs("GX ABI境界・所有スレッド・型の条件を拒否しました。\n",stderr);
    std::abort();
}
inline uint32_t orre_gx_abi_range(const void *pointer,size_t length) {
    uint32_t address=0;
    if(!pointer || !orre_guest_checked(orre_renderer_memory_window(),pointer,length,&address) ||
       (address&3)) orre_gx_abi_fail();
    return address;
}
inline unsigned char *orre_gx_abi_bytes(gptr address) {
    auto *p=static_cast<unsigned char*>(orre_guest_pointer(orre_renderer_memory_window(),address,4));
    if(!p || (address&3)) orre_gx_abi_fail();
    return p;
}
inline f32 rdf32(gptr address) {
    uint32_t bits=orre_read_be32(orre_gx_abi_bytes(address)); float result;
    std::memcpy(&result,&bits,4); return result;
}
inline void wrf32(gptr address,f32 value) {
    uint32_t bits; std::memcpy(&bits,&value,4); orre_write_be32(orre_gx_abi_bytes(address),bits);
}
#endif
