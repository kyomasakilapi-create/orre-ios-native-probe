#include "runtime_core.h"

uint32_t colo_msg_glyph_pad(uint32_t source, int32_t width, int32_t height);
void colo_msg_glyph_at(uint32_t source, int32_t width, int32_t height, int32_t x, int32_t y, uint32_t image);
void orre_rules_font_opened(uint32_t first);
void orre_rules_font_closing(uint32_t first);

static int valid_glyph(OrreRuntime *runtime, uint32_t source, int32_t width, int32_t height) {
    return runtime && width > 0 && width <= 255 && height > 0 && height <= 255 &&
           orre_guest_pointer(runtime->window, source, (size_t)((width + 1) / 2) * height);
}

/* 原作IRのC++名と、移植後の32ビット引数をそのまま公開する。 */
uint32_t _Z18colo_msg_glyph_padmll(uint32_t source, int32_t width, int32_t height) {
    if (!valid_glyph(orre_runtime_current(), source, width, height)) return 0;
    return colo_msg_glyph_pad(source, width, height);
}

void _Z17colo_msg_glyph_atmllllm(uint32_t source, int32_t width, int32_t height, int32_t x, int32_t y, uint32_t image) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!valid_glyph(runtime, source, width, height) ||
        x < 0 || x >= 512 || y < 0 || y >= 512 || !orre_guest_pointer(runtime->window, image, 1)) return;
    colo_msg_glyph_at(source, width, height, x, y, image);
}

void orre_xd_font_opened(const void *first) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (runtime && orre_guest_checked(runtime->window, first, 8, &address)) orre_rules_font_opened(address);
}

void orre_xd_font_closing(const void *first) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (runtime && orre_guest_checked(runtime->window, first, 8, &address)) orre_rules_font_closing(address);
}
