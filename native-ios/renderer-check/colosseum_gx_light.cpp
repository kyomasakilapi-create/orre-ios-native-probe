#include <dolphin/gx.h>
#include <cstdlib>

extern "C" {
#include "runtime_core.h"
}

namespace {
constexpr unsigned color = 3, attenuation = 4, position = 10, direction = 13, words = 16;
static_assert(sizeof(GXLightObj) == words * sizeof(uint32_t));

unsigned char *lightBytes(const void *object) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address = 0;
    auto *bytes = runtime ? static_cast<unsigned char *>(
        orre_guest_checked(runtime->window, object, sizeof(GXLightObj), &address)) : nullptr;
    if (bytes && !(address & 3)) return bytes;
    orre_xd_startup_diagnostic("照明記述子の読取り・書込み先が範囲外または非整列です。");
    std::abort();
}

void storeWords(unsigned char *guest, const GXLightObj &native, unsigned start, unsigned count) {
    for (unsigned i = start; i < start + count; ++i) orre_write_be32(guest + 4 * i, native.dummy[i]);
}
}

extern "C" void orre_gc6e01_GXInitLightColor(void *object, uint32_t rgba) {
    auto *guest = lightBytes(object);
    GXLightObj native{};
    GXInitLightColor(&native, {uint8_t(rgba >> 24), uint8_t(rgba >> 16), uint8_t(rgba >> 8), uint8_t(rgba)});
    storeWords(guest, native, color, 1);
}

extern "C" void orre_gc6e01_GXInitLightAttn(void *object, float a0, float a1, float a2, float k0, float k1, float k2) {
    auto *guest = lightBytes(object);
    GXLightObj native{};
    GXInitLightAttn(&native, a0, a1, a2, k0, k1, k2);
    storeWords(guest, native, attenuation, 6);
}

extern "C" void orre_gc6e01_GXInitLightSpot(void *object, float cutoff, uint32_t function) {
    auto *guest = lightBytes(object);
    GXLightObj native{};
    GXInitLightSpot(&native, cutoff, GXSpotFn(function));
    storeWords(guest, native, attenuation, 3);
}

extern "C" void orre_gc6e01_GXInitLightDistAttn(void *object, float distance, float brightness, uint32_t function) {
    auto *guest = lightBytes(object);
    GXLightObj native{};
    GXInitLightDistAttn(&native, distance, brightness, GXDistAttnFn(function));
    storeWords(guest, native, attenuation + 3, 3);
}

extern "C" void orre_gc6e01_GXInitLightPos(void *object, float x, float y, float z) {
    auto *guest = lightBytes(object);
    GXLightObj native{};
    GXInitLightPos(&native, x, y, z);
    storeWords(guest, native, position, 3);
}

extern "C" void orre_gc6e01_GXInitLightDir(void *object, float x, float y, float z) {
    auto *guest = lightBytes(object);
    GXLightObj native{};
    GXInitLightDir(&native, x, y, z);
    storeWords(guest, native, direction, 3);
}

extern "C" void orre_gc6e01_GXLoadLightObjImm(const void *object, uint32_t mask) {
    const auto *guest = lightBytes(object);
    GXLightObj native{};
    for (unsigned i = color; i < words; ++i) native.dummy[i] = orre_read_be32(guest + 4 * i);
    // 固定版のGXは最上位の点灯ビットを使い、ハードウェアレジスターの8灯へ折り返す。
    const unsigned index = (31u - (mask ? __builtin_clz(mask) : 32u)) & 7u;
    GXLoadLightObjImm(&native, GXLightID(1u << index));
}
