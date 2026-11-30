/* 原作素材を含まない。volatileな書込をbefixで実際のcolo_wgpipe_*呼出へ変換する。 */
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
extern void GXClearVtxDesc(void),GXSetVtxDesc(u32,u32),GXSetVtxAttrFmt(u32,u32,u32,u32,u8),GXBegin(u32,u32,u16),GXEnd(void),GXCallDisplayList(const void *,u32);
static volatile u32 checks,failure;
static void check(u32 condition,u32 line) { ++checks; if(!condition && !failure) failure=line; }
#define ASSERT(x) do { check((x),__LINE__); if(failure) return failure; } while(0)
static void vertex(float x,float y,float z,u32 rgba) {
    *(volatile float *)0xcc008000u=x; *(volatile float *)0xcc008000u=y;
    *(volatile float *)0xcc008000u=z; *(volatile u32 *)0xcc008000u=rgba;
}
u32 orre_gx_geometry_probe(void) {
    checks=failure=0; GXClearVtxDesc(); GXSetVtxDesc(9,1); GXSetVtxDesc(11,1);
    GXSetVtxAttrFmt(0,9,1,4,0); GXSetVtxAttrFmt(0,11,1,5,0);
    GXBegin(0x90,0,3); vertex(2,2,0.5f,0xff0000ffu); vertex(60,2,0.5f,0x00ff00ffu); vertex(2,30,0.5f,0x0000ffffu); GXEnd();
    ASSERT(failure==0); /* 呼出先が頂点値・色・受信回数を別に照合する。 */
    GXBegin(0x80,0,4); vertex(4,4,0,0xffffffffu); vertex(8,4,0,0xffffffffu); vertex(8,8,0,0xffffffffu); vertex(4,8,0,0xffffffffu); GXEnd();
    ASSERT(failure==0); return failure;
}
u32 orre_gx_geometry_checks(void) { return checks; }
