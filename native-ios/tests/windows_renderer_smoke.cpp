#include "guest_bridge.h"
#include "xd_gl_sdl.h"
#include <dolphin/gx.h>
#include "sms_gx/gx_pc.h"
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

namespace {
char error[512];
thread_local bool guestExecution;
int ownsGuestExecution(const void *) { return guestExecution; }
}

#define CHECK(test) do { \
    if (!(test)) { std::fprintf(stderr, "Windows GX %d: %s: %s\n", __LINE__, #test, error); std::exit(1); } \
} while (false)

int main() {
    OrreGuestWindow window{};
    CHECK(orre_guest_window_open(&window) && window.mem1_uncached);
    CHECK(orre_renderer_memory_acquire(&window));
    OrreXdGlSdl *renderer = nullptr;
    CHECK(orre_xd_gl_sdl_open(&renderer, "Orre GX smoke", 64, 64, error, sizeof error));
    void *xfb = window.mem1 + 0x40000;
    void *alias = window.mem1_uncached + 0x40000;
    CHECK(orre_xd_gl_sdl_present(renderer, xfb, error, sizeof error) == ORRE_XD_GL_SDL_SKIPPED);
    CHECK(orre_xd_gl_sdl_present_black(renderer, error, sizeof error) == ORRE_XD_GL_SDL_PRESENTED);
    CHECK(GXInit(window.mem1 + 0x30000, 0x10000));
    CHECK(orre_renderer_memory_set_execution_check(ownsGuestExecution, &window));
    std::thread guest([&] {
        CHECK(orre_xd_gl_sdl_present_black(renderer, error, sizeof error) == ORRE_XD_GL_SDL_ERROR);
        guestExecution = true;
        GXSetColorUpdate(GX_TRUE);
        GXSetAlphaUpdate(GX_TRUE);
        GXSetDispCopySrc(0, 0, 64, 64);
        GXSetDispCopyDst(64, 64);
        GXSetDispCopyYScale(1);
        GXSetCopyClear(GXColor{0x8a, 0x65, 0x21, 0xff}, 0xffffff);
        GXCopyDisp(alias, GX_TRUE);
        GXCopyDisp(alias, GX_FALSE);
        int width = 0, height = 0;
        std::vector<unsigned char> pixels(64 * 64 * 4);
        CHECK(GXPC_ReadXFB(xfb, pixels.data(), &width, &height) && width == 64 && height == 64);
        CHECK(std::abs(int(pixels[0]) - 0x8a) < 4 && std::abs(int(pixels[1]) - 0x65) < 4 &&
              std::abs(int(pixels[2]) - 0x21) < 4);
        const uint8_t panel[] = {0xff, 0, 0, 0xff};
        GXPC_GamePanel(panel, 1, 1, 0);
        GXPC_GamePanelTop(0);
        CHECK(orre_xd_gl_sdl_present(renderer, xfb, error, sizeof error) == ORRE_XD_GL_SDL_PRESENTED);
        GXPC_GamePanelSize(&width, &height);
        CHECK(width > 0 && height > 0);
        GXPC_GamePanel(nullptr, 0, 0, 0);
        GXPC_GamePanelTop(-1);
    });
    guest.join();
    CHECK(orre_renderer_memory_set_execution_check(nullptr, nullptr));
    CHECK(orre_xd_gl_sdl_close(&renderer, error, sizeof error) && !renderer);
    CHECK(orre_xd_gl_sdl_open(&renderer, "Orre GX reopen", 64, 64, error, sizeof error));
    CHECK(orre_xd_gl_sdl_present_black(renderer, error, sizeof error) == ORRE_XD_GL_SDL_PRESENTED);
    CHECK(orre_xd_gl_sdl_close(&renderer, error, sizeof error) && !renderer);
    CHECK(orre_renderer_memory_release());
    orre_guest_window_close(&window);
    CHECK(!window.reservation);
    std::puts("Windows SDL/GX black, copy, paint, worker and reopen passed.");
}
