/* SDKと同じ32bit ABI。生ポインター出力は4バイト、GXBool出力は1バイト。 */
typedef unsigned int u32;
extern void GXInitFifoBase(void *,void *,u32),GXInitFifoPtrs(void *,void *,void *),GXInitFifoLimits(void *,u32,u32);
extern void GXSetCPUFifo(void *),GXSetGPFifo(void *),GXGetFifoPtrs(void *,void **,void **),GXGetFifoLimits(void *,u32 *,u32 *);
extern void *GXGetCPUFifo(void),*GXGetGPFifo(void),*GXGetFifoBase(void *);
extern u32 GXGetFifoSize(void *);
extern void GXGetGPStatus(unsigned char *,unsigned char *,unsigned char *,unsigned char *,unsigned char *);
extern void GXGetFifoStatus(void *,unsigned char *,unsigned char *,u32 *,unsigned char *,unsigned char *,unsigned char *);
void orre_fifo_sdk_read_probe(void *object,u32 *out) {
    out[0]=(u32)(unsigned long)GXGetFifoBase(object);out[1]=GXGetFifoSize(object);
    GXGetFifoPtrs(object,(void **)(out+2),(void **)(out+3));GXGetFifoLimits(object,out+4,out+5);
    out[6]=(u32)(unsigned long)GXGetCPUFifo();out[7]=(u32)(unsigned long)GXGetGPFifo();
    unsigned char *b=(unsigned char *)out;
    GXGetGPStatus(b+64,b+66,b+68,b+70,b+72);
    GXGetFifoStatus(object,b+74,b+76,out+8,b+78,b+80,b+82);
    out[9]=out[2]^out[3]^out[4]^out[5];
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
