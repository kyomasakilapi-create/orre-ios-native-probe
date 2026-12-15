#include "runtime_core.h"
#include <stdlib.h>
#include <string.h>

enum { VEC = 12, QUAT = 16, MTX = 48, MTX44 = 64 };

static uint32_t guest_address(const void *pointer, size_t size) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, size, &address)) abort();
    return address;
}

static unsigned char *guest_bytes(uint32_t address, size_t size) {
    OrreRuntime *runtime = orre_runtime_current();
    unsigned char *bytes = runtime ? orre_guest_pointer(runtime->window, address, size) : NULL;
    if (!bytes) abort();
    return bytes;
}

void orre_xd_matrix_write(uint32_t address, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    orre_write_be32(guest_bytes(address, 4), bits);
}

#if !defined(ORRE_GC6E01_PROJECTION_ONLY)
void *orre_xd_matrix_copy_buffer(uint32_t address) { return guest_bytes(address, MTX); }

float orre_xd_matrix_read(uint32_t address) {
    uint32_t bits = orre_read_be32(guest_bytes(address, 4));
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

#define BRIDGE_1(result, name, provider, A) \
    result orre_mtx_##provider(uint32_t); \
    result name(void *a) { return orre_mtx_##provider(guest_address(a, A)); }
#define BRIDGE_2(name, A, B) \
    void orre_mtx_##name(uint32_t, uint32_t); \
    void name(void *a, void *b) { orre_mtx_##name(guest_address(a, A), guest_address(b, B)); }
#define BRIDGE_INVERSE(name) \
    uint32_t orre_mtx_##name(uint32_t, uint32_t); \
    uint32_t name(void *a, void *b) { return orre_mtx_##name(guest_address(a, MTX), guest_address(b, MTX)); }
#define BRIDGE_VECTOR_SCALAR(name, provider) \
    float orre_mtx_##provider(uint32_t, uint32_t); \
    float name(void *a, void *b) { return orre_mtx_##provider(guest_address(a, VEC), guest_address(b, VEC)); }
#define BRIDGE_3(name, A, B, C) \
    void orre_mtx_##name(uint32_t, uint32_t, uint32_t); \
    void name(void *a, void *b, void *c) { orre_mtx_##name(guest_address(a, A), guest_address(b, B), guest_address(c, C)); }
#define BRIDGE_2F(name, A, B) \
    void orre_mtx_##name(uint32_t, uint32_t, float); \
    void name(void *a, void *b, float f) { orre_mtx_##name(guest_address(a, A), guest_address(b, B), f); }
#define BRIDGE_3F(name, A, B, C) \
    void orre_mtx_##name(uint32_t, uint32_t, uint32_t, float); \
    void name(void *a, void *b, void *c, float f) { orre_mtx_##name(guest_address(a, A), guest_address(b, B), guest_address(c, C), f); }

#if !defined(ORRE_GC6E01_G1_MATRIX)
void orre_mtx_PSMTXIdentity(uint32_t);
void PSMTXIdentity(void *matrix) { orre_mtx_PSMTXIdentity(guest_address(matrix, MTX)); }

#endif
BRIDGE_2(PSMTXCopy, MTX, MTX)
#if !defined(ORRE_GC6E01_G1_MATRIX)
BRIDGE_2(PSMTXTranspose, MTX, MTX)
#endif
BRIDGE_2(PSMTXQuat, MTX, QUAT)
#if !defined(ORRE_GC6E01_G1_MATRIX)
BRIDGE_INVERSE(PSMTXInverse)
BRIDGE_INVERSE(PSMTXInvXpose)
#endif
BRIDGE_3(PSMTXConcat, MTX, MTX, MTX)
BRIDGE_3(PSMTXMultVec, MTX, VEC, VEC)
BRIDGE_3(PSMTXMultVecSR, MTX, VEC, VEC)
BRIDGE_2F(PSMTXRotAxisRad, MTX, VEC)

void orre_mtx_PSMTXRotRad(uint32_t, signed char, float);
void PSMTXRotRad(void *matrix, signed char axis, float angle) {
    orre_mtx_PSMTXRotRad(guest_address(matrix, MTX), axis, angle);
}

void orre_xd_PSMTXRotRad_i32(void *matrix, int32_t axis, float angle) {
    PSMTXRotRad(matrix, (signed char)axis, angle);
}

BRIDGE_1(float, PSVECMag, PSVECMag, VEC)
BRIDGE_1(float, PSVECSquareMag, PSVECSquareMag, VEC)
#if !defined(ORRE_GC6E01_G1_MATRIX)
BRIDGE_VECTOR_SCALAR(C_VECDistance, PSVECDistance)
BRIDGE_VECTOR_SCALAR(PSVECDistance, PSVECDistance)
#endif
BRIDGE_VECTOR_SCALAR(PSVECDotProduct, PSVECDotProduct)
#if !defined(ORRE_GC6E01_G1_MATRIX)
BRIDGE_VECTOR_SCALAR(PSVECSquareDistance, PSVECSquareDistance)
#endif
BRIDGE_2(PSVECNormalize, VEC, VEC)
BRIDGE_3(PSVECAdd, VEC, VEC, VEC)
BRIDGE_3(PSVECSubtract, VEC, VEC, VEC)
BRIDGE_3(PSVECCrossProduct, VEC, VEC, VEC)
BRIDGE_2F(PSVECScale, VEC, VEC)
#if !defined(ORRE_GC6E01_G1_MATRIX)
BRIDGE_3(PSQUATMultiply, QUAT, QUAT, QUAT)
BRIDGE_2F(C_QUATRotAxisRad, QUAT, VEC)
BRIDGE_3F(C_QUATSlerp, QUAT, QUAT, QUAT)
BRIDGE_3F(C_QUATLerp, QUAT, QUAT, QUAT)
BRIDGE_2(C_QUATMtx, QUAT, MTX)
BRIDGE_2(PSQUATInverse, QUAT, QUAT)

void orre_mtx_C_MTXLookAt(uint32_t, uint32_t, uint32_t, uint32_t);
void C_MTXLookAt(void *matrix, void *eye, void *up, void *target) {
    orre_mtx_C_MTXLookAt(guest_address(matrix, MTX), guest_address(eye, VEC),
                        guest_address(up, VEC), guest_address(target, VEC));
}

#endif
void orre_mtx_PSMTXScale(uint32_t, float, float, float);
void PSMTXScale(void *matrix, float x, float y, float z) {
    orre_mtx_PSMTXScale(guest_address(matrix, MTX), x, y, z);
}

#if !defined(ORRE_GC6E01_G1_MATRIX)
void orre_mtx_PSMTXTrans(uint32_t, float, float, float);
void PSMTXTrans(void *matrix, float x, float y, float z) {
    orre_mtx_PSMTXTrans(guest_address(matrix, MTX), x, y, z);
}

void orre_mtx_PSMTXScaleApply(uint32_t, uint32_t, float, float, float);
void PSMTXScaleApply(void *source, void *target, float x, float y, float z) {
    orre_mtx_PSMTXScaleApply(guest_address(source, MTX), guest_address(target, MTX), x, y, z);
}

void orre_mtx_PSMTXTransApply(uint32_t, uint32_t, float, float, float);
void PSMTXTransApply(void *source, void *target, float x, float y, float z) {
    orre_mtx_PSMTXTransApply(guest_address(source, MTX), guest_address(target, MTX), x, y, z);
}
#endif
#endif

void orre_mtx_C_MTXFrustum(uint32_t, float, float, float, float, float, float);
void C_MTXFrustum(void *matrix, float t, float b, float l, float r, float n, float f) {
    orre_mtx_C_MTXFrustum(guest_address(matrix, MTX44), t, b, l, r, n, f);
}

void orre_mtx_C_MTXOrtho(uint32_t, float, float, float, float, float, float);
void C_MTXOrtho(void *matrix, float t, float b, float l, float r, float n, float f) {
    orre_mtx_C_MTXOrtho(guest_address(matrix, MTX44), t, b, l, r, n, f);
}

void orre_mtx_C_MTXPerspective(uint32_t, float, float, float, float);
void C_MTXPerspective(void *matrix, float vertical_fov, float aspect, float near_z, float far_z) {
    orre_mtx_C_MTXPerspective(guest_address(matrix, MTX44), vertical_fov, aspect, near_z, far_z);
}

#if !defined(ORRE_GC6E01_PROJECTION_ONLY) && !defined(ORRE_GC6E01_G1_MATRIX)
void orre_mtx_C_MTXLightFrustum(uint32_t, float, float, float, float, float, float, float, float, float);
void C_MTXLightFrustum(void *matrix, float t, float b, float l, float r, float n, float ss, float st, float ts, float tt) {
    orre_mtx_C_MTXLightFrustum(guest_address(matrix, MTX), t, b, l, r, n, ss, st, ts, tt);
}

void orre_mtx_C_MTXLightOrtho(uint32_t, float, float, float, float, float, float, float, float);
void C_MTXLightOrtho(void *matrix, float t, float b, float l, float r, float ss, float st, float ts, float tt) {
    orre_mtx_C_MTXLightOrtho(guest_address(matrix, MTX), t, b, l, r, ss, st, ts, tt);
}

void orre_mtx_C_MTXLightPerspective(uint32_t, float, float, float, float, float, float);
void C_MTXLightPerspective(void *matrix, float fov, float aspect, float ss, float st, float ts, float tt) {
    orre_mtx_C_MTXLightPerspective(guest_address(matrix, MTX), fov, aspect, ss, st, ts, tt);
}
#endif
