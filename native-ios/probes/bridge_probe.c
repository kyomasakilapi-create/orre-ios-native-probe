/* ゲストの関数アドレスを、静的にリンクした関数テーブルで解決する検証。 */
typedef unsigned int u32;
typedef unsigned short u16;
extern u16 GSrand(void);
u32 orre_bridge_rand_address(void) { return (u32)GSrand; }
u32 orre_bridge_call_rand(u32 address) { return ((u16 (*)(void))address)(); }
