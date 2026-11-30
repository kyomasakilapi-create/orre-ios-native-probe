/* 原作素材を含まない。新しいpthreadの自動変数が32bit窓内にあることを検証する。 */
typedef unsigned int u32;
u32 orre_thread_probe(u32 *words) {
    volatile u32 local[4];
    local[0]=words[0]^0x12345678u;
    words[1]=(u32)&local[0];
    words[2]=local[0]+words[3];
    return (u32)&local[0];
}
