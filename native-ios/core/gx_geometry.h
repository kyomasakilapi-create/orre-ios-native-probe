#ifndef ORRE_GX_GEOMETRY_H
#define ORRE_GX_GEOMETRY_H
#include "runtime_core.h"
typedef struct OrreGXGeometry OrreGXGeometry;
typedef struct { float position[3]; unsigned char rgba[4]; } OrreGXVertex;
/* 三角形リストを一度だけ渡す。位置はモデル座標のまま。行列・クリップ・TEVは受信側の仕事。
 * verticesはコール中だけ有効。失敗時に部分描画を残さない責任も受信側が持つ。 */
typedef int (*OrreGXTriangles)(void *context,const OrreGXVertex *vertices,size_t count,char *error,size_t capacity);
OrreGXGeometry *orre_gx_geometry_bind(OrreRuntime *runtime,OrreGXTriangles triangles,void *context,char *error,size_t capacity);
/* 未完の命令/頂点、受信側の実行中は解放を拒否する。破棄する場合は明示的にresetする。 */
int orre_gx_geometry_shutdown(OrreGXGeometry *geometry);
int orre_gx_geometry_reset(OrreGXGeometry *geometry);
/* 同期コピー/完了通知の前に、未完の頂点列がないことを確認する。未接続時は1。 */
int orre_gx_geometry_ready(void);
/* 現在はNOPと三角形/帯/扇/四角形だけ。CP/BP/XF・入れ子の表示リストは未対応。
 * 受理済みの前の命令は戻さない。未完成/不正な一つの描画は受信側へ送らない。 */
int orre_gx_geometry_feed(OrreGXGeometry *geometry,const unsigned char *data,size_t size);
const char *orre_gx_geometry_error(OrreGXGeometry *geometry);
void GXClearVtxDesc(void);
void GXSetVtxDesc(uint32_t attribute,uint32_t mode);
void GXSetVtxAttrFmt(uint32_t format,uint32_t attribute,uint32_t components,uint32_t type,uint8_t fraction);
void GXSetArray(uint32_t attribute,const void *base,uint8_t stride);
void GXBegin(uint32_t primitive,uint32_t format,uint16_t count);
void GXEnd(void);
void GXCallDisplayList(const void *list,uint32_t size);
void colo_wgpipe_i8(uint8_t value);
void colo_wgpipe_i16(uint16_t value);
void colo_wgpipe_i32(uint32_t value);
void colo_wgpipe_i64(uint64_t value);
#endif
