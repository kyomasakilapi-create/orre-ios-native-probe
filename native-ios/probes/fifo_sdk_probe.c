/* SDKと同じ32bit ABI。生ポインター出力は4バイト、GXBool出力は1バイト。 */
typedef unsigned int u32;
extern void GXInitFifoBase(void *,void *,u32),GXInitFifoPtrs(void *,void *,void *),GXInitFifoLimits(void *,u32,u32);
extern void GXSetCPUFifo(void *),GXSetGPFifo(void *),GXGetFifoPtrs(void *,void **,void **),GXGetFifoLimits(void *,u32 *,u32 *);
extern void *GXGetCPUFifo(void),*GXGetGPFifo(void),*GXGetFifoBase(void *);
extern void *GXInit(void *,u32);
extern void GXAbortFrame(void);
extern u32 GXGetFifoSize(void *);
extern void GXGetGPStatus(unsigned char *,unsigned char *,unsigned char *,unsigned char *,unsigned char *);
extern void GXGetFifoStatus(void *,unsigned char *,unsigned char *,u32 *,unsigned char *,unsigned char *,unsigned char *);
extern void GXSaveCPUFifo(void *),GXSaveGPFifo(void *),GXEnableBreakPt(void *),GXDisableBreakPt(void),GXFlush(void);
extern void *GXSetBreakPtCallback(void *);
extern u32 orre_fifo_poll_bridge(void),orre_fifo_callback_guard_bridge(void);
extern u32 orre_fifo_callback_rearm_bridge(void);
void orre_fifo_sdk_read_probe(void *object,u32 *out) {
    out[0]=(u32)(unsigned long)GXGetFifoBase(object);out[1]=GXGetFifoSize(object);
    GXGetFifoPtrs(object,(void **)(out+2),(void **)(out+3));GXGetFifoLimits(object,out+4,out+5);
    out[6]=(u32)(unsigned long)GXGetCPUFifo();out[7]=(u32)(unsigned long)GXGetGPFifo();
    unsigned char *b=(unsigned char *)out;
    GXGetGPStatus(b+64,b+66,b+68,b+70,b+72);
    GXGetFifoStatus(object,b+74,b+76,out+8,b+78,b+80,b+82);
    out[9]=out[2]^out[3]^out[4]^out[5];
    out[10]=*(volatile unsigned short *)0xcc000000u;
    out[11]=*(volatile u32 *)0xcc003014u;
    GXGetFifoPtrs(object,(void **)0,(void **)0);GXGetFifoLimits(object,(u32 *)0,(u32 *)0);
    GXGetGPStatus((unsigned char *)0,(unsigned char *)0,(unsigned char *)0,(unsigned char *)0,(unsigned char *)0);
    GXGetFifoStatus(object,(unsigned char *)0,(unsigned char *)0,(u32 *)0,(unsigned char *)0,(unsigned char *)0,(unsigned char *)0);
}
void orre_fifo_sdk_probe(void *object,unsigned char *buffer,u32 *out) {
    GXInitFifoBase(object,buffer,1024);
    GXInitFifoPtrs(object,buffer+992,buffer+992);
    GXInitFifoLimits(object,768,256);
    GXSetGPFifo(object);GXSetCPUFifo(object);
    orre_fifo_sdk_read_probe(object,out);
}
void orre_fifo_sdk_save_probe(void *cpu,void *gpu,u32 *out) {
    GXFlush();GXSaveCPUFifo(cpu);GXSaveGPFifo(gpu);
    out[0]=(u32)(unsigned long)GXGetFifoBase(cpu);out[1]=(u32)(unsigned long)GXGetFifoBase(gpu);
    GXGetFifoPtrs(cpu,(void **)(out+2),(void **)(out+3));
}
void orre_fifo_sdk_callback_probe(void *callback,void *stop,u32 *out) {
    out[0]=(u32)(unsigned long)GXSetBreakPtCallback(callback);
    if(stop)GXEnableBreakPt(stop);else GXDisableBreakPt();
}
void orre_fifo_sdk_replace_probe(void *callback,u32 *out){out[0]=(u32)(unsigned long)GXSetBreakPtCallback(callback);}
void orre_fifo_sdk_callback_one(void) {
    volatile u32 local=0x13579bdfu;u32 *out=(u32 *)0x80008000u;
    out[0]++;out[1]=(u32)(unsigned long)&local;out[2]=local;out[3]=orre_fifo_callback_guard_bridge();
    GXDisableBreakPt();
}
void orre_fifo_sdk_callback_two(void) {
    volatile u32 local=0x2468ace0u;u32 *out=(u32 *)0x80008000u;
    out[0]++;out[1]=(u32)(unsigned long)&local;out[2]=local;out[3]=orre_fifo_callback_guard_bridge();
    GXDisableBreakPt();
}
void orre_fifo_sdk_callback_three(void) {
    volatile u32 local=0xdeadbeefu;u32 *out=(u32 *)0x80008000u;
    out[0]++;out[1]=(u32)(unsigned long)&local;out[2]=local;out[3]=orre_fifo_callback_rearm_bridge();
}
void orre_fifo_sdk_poll_probe(u32 *out){out[0]=orre_fifo_poll_bridge();}
void orre_fifo_sdk_init_probe(void *base,u32 *out) {
    out[0]=(u32)(unsigned long)GXInit(base,0x10000);
    out[1]=(u32)(unsigned long)GXGetCPUFifo();
    out[2]=(u32)(unsigned long)GXGetGPFifo();
}
void orre_fifo_sdk_abort_probe(void) { GXAbortFrame(); }
