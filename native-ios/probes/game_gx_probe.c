/* 原作の行列初期化結果を使う。頂点と投影は自作の合成試験データ。 */
typedef unsigned int u32;typedef unsigned short u16;typedef unsigned char u8;
extern float mtxIdent[3][4];
extern void orre_abi_pos(const void *,u32),orre_abi_projection(const void *,u32);
extern void GXClearVtxDesc(void),GXSetVtxDesc(u32,u32),GXSetVtxAttrFmt(u32,u32,u32,u32,u8),GXBegin(u32,u32,u16);
static void vertex(float x,float y,u32 color) {
    *(volatile float *)0xcc008000u=x;*(volatile float *)0xcc008000u=y;
    *(volatile float *)0xcc008000u=0.5f;*(volatile u32 *)0xcc008000u=color;
}
void orre_game_gx_draw(void) {
    float projection[4][4]={{0.03125f,0,0,-1},{0,-0.03125f,0,1},{0,0,-1,0},{0,0,0,1}};
    orre_abi_pos(mtxIdent,0);orre_abi_projection(projection,1);
    GXClearVtxDesc();GXSetVtxDesc(9,1);GXSetVtxDesc(11,1);
    GXSetVtxAttrFmt(0,9,1,4,0);GXSetVtxAttrFmt(0,11,1,5,0);
    GXBegin(0x90,0,3);vertex(8,8,0xff0000ffu);vertex(56,8,0x00ff00ffu);vertex(8,56,0x0000ffffu);
}
