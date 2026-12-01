#include "runtime_core.h"
#include <stdlib.h>

void *orre_rules_online_memory(uint32_t address);
void colo_starters_ask(void);
void *GSmemAllocAlign(uint32_t size, uint16_t alignment);
void GSmemFree(void *pointer);
void *GSmsgGetGSchar(uint32_t key);
void *GSgfxVFBuildTemp(int32_t position_type, int32_t dimensions, uint8_t normals, int32_t normal_type,
                       uint8_t colors, int32_t color_type, uint8_t textures, int32_t texture_type, int32_t format);
void GSgfxSelectTexture(uint8_t map, void *texture);
void GSgfxSetupRenderAndSelect(void *format);
uint16_t GStextureGetXsize(const void *texture);
uint16_t GStextureGetYsize(const void *texture);
void windowDrawSprite(int16_t x, int16_t y, void *window, uint16_t sprite, uint32_t flags, int32_t layer);
uint16_t zokuseiBiosGetSpriteID(uint16_t type);

static uint32_t address_of(const void *pointer, size_t length) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, length, &address)) abort();
    return address;
}

void orre_xd_starters_before_save(const void *save, const void *name) {
    if (!save && name) colo_starters_ask();
}

uint32_t orre_rules_GSmemAllocAlign(uint32_t size, uint16_t alignment) {
    return address_of(GSmemAllocAlign(size, alignment), size);
}
void orre_rules_GSmemFree(uint32_t pointer) { GSmemFree(orre_rules_online_memory(pointer)); }

uint32_t orre_rules_GSmsgGetGSchar(uint32_t key) { return address_of(GSmsgGetGSchar(key), 2); }

uint32_t orre_rules_GSgfxVFBuildTemp(int32_t position_type, int32_t dimensions, int32_t normals, int32_t normal_type,
                                    int32_t colors, int32_t color_type, int32_t textures, int32_t texture_type, int32_t format) {
    return address_of(GSgfxVFBuildTemp(position_type, dimensions, (uint8_t)normals, normal_type,
                                       (uint8_t)colors, color_type, (uint8_t)textures, texture_type, format), 1);
}
void orre_rules_GSgfxSelectTexture(uint8_t map, uint32_t texture) {
    GSgfxSelectTexture(map, texture ? orre_rules_online_memory(texture) : NULL);
}
void orre_rules_GSgfxSetupRenderAndSelect(uint32_t format) {
    GSgfxSetupRenderAndSelect(orre_rules_online_memory(format));
}
uint16_t orre_rules_GStextureGetXsize(uint32_t texture) {
    return GStextureGetXsize(orre_rules_online_memory(texture));
}
uint16_t orre_rules_GStextureGetYsize(uint32_t texture) {
    return GStextureGetYsize(orre_rules_online_memory(texture));
}
void orre_rules_windowDrawSprite(int16_t x, int16_t y, uint32_t window, uint16_t sprite, uint32_t flags, int32_t layer) {
    windowDrawSprite(x, y, window ? orre_rules_online_memory(window) : NULL, sprite, flags, layer);
}
uint32_t orre_rules_zokuseiBiosGetSpriteID(uint32_t type) {
    return zokuseiBiosGetSpriteID((uint16_t)type);
}
