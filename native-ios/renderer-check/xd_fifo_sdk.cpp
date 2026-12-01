#include "xd_fifo_sdk.h"
#include <cstdio>
#include <cstdlib>
namespace {
OrreXdFifo *current;
OrreGuestWindow *window;
uint64_t generation;
[[noreturn]] void rejected() {std::fputs("FIFO SDK境界・所有・出力の条件を拒否しました。\n",stderr);std::abort();}
OrreXdFifo *state() {
    if(!current || orre_xd_fifo_window(current)!=window || !window || window->generation!=generation || orre_xd_fifo_fault(current))rejected();
    return current;
}
OrreXdFifoInfo info(void *object) {OrreXdFifoInfo result{};if(!orre_xd_fifo_info(state(),object,&result))rejected();return result;}
void *bound(int gpu) {auto *s=state();auto *p=orre_xd_fifo_bound(s,gpu);if(orre_xd_fifo_fault(s))rejected();return p;}
unsigned char *output(void *pointer,size_t length) {
    if(!pointer)return nullptr;
    uint32_t address=0;state();
    if(!orre_guest_checked(window,pointer,length,&address) || (length==4 && (address&3)))rejected();
    return static_cast<unsigned char*>(pointer);
}
void word(unsigned char *pointer,uint32_t value) {if(pointer)orre_write_be32(pointer,value);}
void byte(unsigned char *pointer,int value) {if(pointer)*pointer=static_cast<unsigned char>(value!=0);}
void *pointer(uint32_t address) {auto *p=orre_guest_pointer(window,address,0);if(!p)rejected();return p;}
}
extern "C" int orre_xd_fifo_sdk_bind(OrreXdFifo *s) {
    if(current || !orre_xd_fifo_window(s) || orre_xd_fifo_fault(s))return 0;
    current=s;window=orre_xd_fifo_window(s);generation=window->generation;return 1;
}
extern "C" int orre_xd_fifo_sdk_unbind(void) {
    if(!current || orre_xd_fifo_window(current)!=window || !window || generation!=window->generation)return 0;
    current=nullptr;window=nullptr;generation=0;return 1;
}
extern "C" void orre_xd_GXInitFifoBase(void *o,void *base,uint32_t size) {if(!orre_xd_fifo_init(state(),o,base,size))rejected();}
extern "C" void orre_xd_GXInitFifoPtrs(void *o,void *read,void *write) {if(!orre_xd_fifo_pointers(state(),o,read,write))rejected();}
extern "C" void orre_xd_GXInitFifoLimits(void *o,uint32_t hi,uint32_t lo) {if(!orre_xd_fifo_limits(state(),o,hi,lo))rejected();}
extern "C" void orre_xd_GXSetCPUFifo(void *o) {if(!orre_xd_fifo_cpu(state(),o))rejected();}
extern "C" void orre_xd_GXSetGPFifo(void *o) {if(!orre_xd_fifo_gpu(state(),o))rejected();}
extern "C" void *orre_xd_GXGetCPUFifo(void) {return bound(0);}
extern "C" void *orre_xd_GXGetGPFifo(void) {return bound(1);}
extern "C" void orre_xd_GXGetFifoPtrs(void *o,void *read,void *write) {
    auto v=info(o);auto *r=output(read,4),*w=output(write,4);word(r,v.read);word(w,v.write);
}
extern "C" void *orre_xd_GXGetFifoBase(void *o) {return pointer(info(o).base);}
extern "C" uint32_t orre_xd_GXGetFifoSize(void *o) {return info(o).size;}
extern "C" void orre_xd_GXGetFifoLimits(void *o,void *high,void *low) {
    auto v=info(o);auto *h=output(high,4),*l=output(low,4);word(h,v.high);word(l,v.low);
}
extern "C" void orre_xd_GXGetGPStatus(void *high,void *low,void *readIdle,void *commandIdle,void *breakpoint) {
    auto *o=bound(1);OrreXdFifoInfo v{};if(o)v=info(o);
    auto *h=output(high,1),*l=output(low,1),*r=output(readIdle,1),*c=output(commandIdle,1),*b=output(breakpoint,1);
    byte(h,o&&v.count>v.high);byte(l,o&&v.count<v.low);byte(r,!o||!v.count);byte(c,!o||!v.count);byte(b,v.breakpoint);
}
extern "C" void orre_xd_GXGetFifoStatus(void *o,void *high,void *low,void *count,void *cpu,void *gpu,void *wrap) {
    auto v=info(o);
    // 7引数のABIでも、全出力を先に確認してから書く。u8の隣接メモリーへu32を上書きしない。
    auto *h=output(high,1),*l=output(low,1),*n=output(count,4),*c=output(cpu,1),*g=output(gpu,1),*w=output(wrap,1);
    byte(h,v.count>v.high);byte(l,v.count<v.low);word(n,v.count);byte(c,v.cpu);byte(g,v.gpu);byte(w,v.wrapped);
}
