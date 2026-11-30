#include "gx_abi_compat.h"
#include "sms_gx/gx_pc.h"
extern "C" {
void orre_upstream_PSMTXIdentity(gptr);
static unsigned calls;
void orre_game_identity_reset(void) {calls=0;}
unsigned orre_game_identity_calls(void) {return calls;}
void PSMTXIdentity(void *matrix) {
    orre_upstream_PSMTXIdentity(orre_gx_abi_range(matrix,48));++calls;
}
void orre_game_colo_wgpipe_i8(u8 value) {GXPC_Write8(value);}
void orre_game_colo_wgpipe_i16(u16 value) {GXPC_Write16(value);}
void orre_game_colo_wgpipe_i32(u32 value) {GXPC_Write32(value);}
void orre_game_colo_wgpipe_i64(u64 value) {GXPC_Write32(u32(value>>32));GXPC_Write32(u32(value));}
}
