/* 自作コールバック。スタックのアドレスとBE書込を実行側で照合する。 */
typedef unsigned int u32;
void orre_fifo_callback_probe(u32 *out,u32 token) {
    volatile u32 local=token^0x13579bdfu;
    out[0]=local;out[1]=(u32)(unsigned long)&local;out[2]=token+1;
}
