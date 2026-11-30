// 範囲と型を先に検査し、固定上流から抽出した変換処理をそのまま呼ぶ。
#include "gx_abi_compat.h"
extern "C" {
void colo_GXLoadPosMtxImm(gptr,u32);
void colo_GXLoadNrmMtxImm(gptr,u32);
void colo_GXLoadTexMtxImm(gptr,u32,u32);
void colo_GXSetProjection(gptr,u32);
void colo_GXGetProjectionv(gptr);
void colo_GXProject(f32,f32,f32,gptr,gptr,gptr,gptr,gptr,gptr);
void orre_abi_pos(const void *p,u32 id) {
    if(id>30 || id%3) orre_gx_abi_fail();
    colo_GXLoadPosMtxImm(orre_gx_abi_range(p,48),id);
}
void orre_abi_nrm(const void *p,u32 id) {
    if(id>30 || id%3) orre_gx_abi_fail();
    colo_GXLoadNrmMtxImm(orre_gx_abi_range(p,48),id);
}
void orre_abi_tex(const void *p,u32 id,u32 type) {
    if(type!=GX_MTX2x4 && type!=GX_MTX3x4) orre_gx_abi_fail();
    if(!((id<=60 && id%3==0) || (id>=64 && id<=121 && (id-64)%3==0))) orre_gx_abi_fail();
    colo_GXLoadTexMtxImm(orre_gx_abi_range(p,type==GX_MTX2x4?32:48),id,type);
}
void orre_abi_projection(const void *p,u32 type) {
    if(type!=GX_ORTHOGRAPHIC && type!=GX_PERSPECTIVE) orre_gx_abi_fail();
    colo_GXSetProjection(orre_gx_abi_range(p,64),type);
}
void orre_abi_get_projection(void *p) { colo_GXGetProjectionv(orre_gx_abi_range(p,28)); }
void orre_abi_project(f32 x,f32 y,f32 z,const void *m,const void *p,const void *v,void *sx,void *sy,void *sz) {
    // 全引数を先に確認し、途中の書込やアドレスの桁あふれを防ぐ。
    u32 a=orre_gx_abi_range(m,48),b=orre_gx_abi_range(p,28),c=orre_gx_abi_range(v,24);
    u32 ox=sx?orre_gx_abi_range(sx,4):0,oy=sy?orre_gx_abi_range(sy,4):0,oz=sz?orre_gx_abi_range(sz,4):0;
    colo_GXProject(x,y,z,a,b,c,ox,oy,oz);
}
}
