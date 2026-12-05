#include "xd_gl_sdl.h"
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "sms_gx/gx_pc.h"
#include "gl_funcs.h"
#include "gx_glcache.h"
#include "gx_glthread.h"
#include "gx_internal.h"
#ifdef ORRE_WINDOWS_RUNTIME
#include "guest_bridge.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <new>

struct OrreXdGlSdl {
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    SDL_threadID owner = 0;
#ifdef ORRE_WINDOWS_RUNTIME
    bool attached = false;
    char attachError[256] = {};
#endif
};

namespace {
SDL_atomic_t claimed;

void report(char *error, size_t capacity, const char *message, const char *detail = nullptr) {
    if (!error || !capacity) return;
    if (detail && *detail) std::snprintf(error, capacity, "%s (%s)", message, detail);
    else std::snprintf(error, capacity, "%s", message);
}

void destroy(OrreXdGlSdl *renderer) {
    if (renderer->context) SDL_GL_DeleteContext(renderer->context);
    if (renderer->window) SDL_DestroyWindow(renderer->window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    delete renderer;
    SDL_AtomicSet(&claimed, 0);
}

bool current(const OrreXdGlSdl *renderer, bool present, char *error, size_t capacity) {
    const bool owner = renderer && renderer->owner == SDL_ThreadID();
#ifdef ORRE_WINDOWS_RUNTIME
    const bool guest = present && renderer && orre_renderer_memory_window();
    if (owner || guest) {
        if (renderer->attached && gx::glt::active()) return true;
        report(error, capacity, "OpenGLの描画スレッドが起動していません。");
        return false;
    }
#else
    (void)present;
    if (owner) {
        if (SDL_GL_GetCurrentContext() == renderer->context && SDL_GL_GetCurrentWindow() == renderer->window) return true;
        report(error, capacity, "所有しているOpenGLコンテキストが現在の描画先ではありません。");
        return false;
    }
#endif
    report(error, capacity, "OpenGLの呼び出しには映像を開いたスレッドが必要です。");
    return false;
}

#ifdef ORRE_WINDOWS_RUNTIME
void bindContext(void *context) {
    auto *renderer = static_cast<OrreXdGlSdl *>(context);
    renderer->attached = SDL_GL_MakeCurrent(renderer->window, renderer->context) == 0;
    if (!renderer->attached)
        std::snprintf(renderer->attachError, sizeof renderer->attachError, "%s", SDL_GetError());
}
#endif

OrreXdGlSdlPresent presentFrame(OrreXdGlSdl *renderer, const void *xfb, char *error, size_t capacity) {
    if (!current(renderer, true, error, capacity)) return ORRE_XD_GL_SDL_ERROR;
    OrreXdGlSdlPresent result = ORRE_XD_GL_SDL_SKIPPED;
    gx::glt::sync([&] {
        if (SDL_GetWindowFlags(renderer->window) & SDL_WINDOW_MINIMIZED) return;
        int width = 0, height = 0;
        SDL_GL_GetDrawableSize(renderer->window, &width, &height);
        if (width <= 0 || height <= 0) return;
        if (xfb) {
            if (!GXPC_PresentXFB(xfb, width, height)) {
#ifndef ORRE_WINDOWS_RUNTIME
                report(error, capacity, "表示するXFBが描画側に登録されていません。");
                result = ORRE_XD_GL_SDL_ERROR;
#endif
                return;
            }
        } else {
            gx::flushBatch();
            gx::glcInvalidate();
            glBindFramebuffer(GL_FRAMEBUFFER, gx::g_presentFbo);
            glViewport(0, 0, width, height);
            glDisable(GL_SCISSOR_TEST);
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        // SDL2の公開APIは戻り値なし。WindowsのSwapBuffers失敗はSDLエラーに入る。
        SDL_ClearError();
        SDL_GL_SwapWindow(renderer->window);
        const char *swapError = SDL_GetError();
        result = *swapError ? ORRE_XD_GL_SDL_ERROR : ORRE_XD_GL_SDL_PRESENTED;
        if (*swapError) report(error, capacity, "OpenGLの画面を更新できませんでした。", swapError);
        GXPC_EndPresent();
    });
    return result;
}
}

int orre_xd_gl_sdl_open(OrreXdGlSdl **output, const char *title, int width, int height,
                        char *error, size_t capacity) {
    if (!output || *output || !title || !*title || width <= 0 || height <= 0) {
        report(error, capacity, "OpenGLのウィンドウ指定が不正です。");
        return 0;
    }
    if (SDL_GL_GetCurrentContext() || !SDL_AtomicCAS(&claimed, 0, 1)) {
        report(error, capacity, "他のOpenGL描画が使用中です。");
        return 0;
    }
    auto *renderer = new (std::nothrow) OrreXdGlSdl;
    if (!renderer) {
        SDL_AtomicSet(&claimed, 0);
        report(error, capacity, "OpenGLの管理領域を確保できませんでした。");
        return 0;
    }
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        report(error, capacity, "SDL2の映像を初期化できませんでした。", SDL_GetError());
        delete renderer;
        SDL_AtomicSet(&claimed, 0);
        return 0;
    }
    if (SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) != 0 ||
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1) != 0) {
        report(error, capacity, "OpenGL 3.3 Coreの設定に失敗しました。", SDL_GetError());
        destroy(renderer);
        return 0;
    }
    renderer->window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                        width, height, SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!renderer->window) {
        report(error, capacity, "SDL2の描画ウィンドウを開けませんでした。", SDL_GetError());
        destroy(renderer);
        return 0;
    }
    renderer->context = SDL_GL_CreateContext(renderer->window);
    if (!renderer->context || SDL_GL_MakeCurrent(renderer->window, renderer->context) != 0) {
        report(error, capacity, "現在のスレッドにOpenGLコンテキストを設定できませんでした。", SDL_GetError());
        destroy(renderer);
        return 0;
    }
    if (!GXPC_Init(SDL_GL_GetProcAddress, 1.0f)) {
        report(error, capacity, "OpenGL描画を初期化できませんでした。必要な機能とEFBを確認してください。");
        GXPC_Shutdown();
        destroy(renderer);
        return 0;
    }
    GXPC_SetAutoPresent(0);
#ifdef ORRE_WINDOWS_RUNTIME
    if (SDL_GL_MakeCurrent(renderer->window, nullptr) != 0) {
        report(error, capacity, "OpenGLを映像スレッドから切り離せませんでした。", SDL_GetError());
        GXPC_Shutdown();
        destroy(renderer);
        return 0;
    }
    if (!gx::glt::start(bindContext, renderer) || !renderer->attached) {
        report(error, capacity, "OpenGLを描画スレッドに接続できませんでした。", renderer->attachError);
        gx::glt::stop();
        if (SDL_GL_MakeCurrent(renderer->window, renderer->context) != 0) std::abort();
        GXPC_Shutdown();
        destroy(renderer);
        return 0;
    }
    gx::glt::installProxies();
#endif
    renderer->owner = SDL_ThreadID();
    *output = renderer;
    return 1;
}

OrreXdGlSdlPresent orre_xd_gl_sdl_present(OrreXdGlSdl *renderer, const void *xfb,
                                         char *error, size_t capacity) {
    if (!xfb) {
        report(error, capacity, "表示するXFBが指定されていません。");
        return ORRE_XD_GL_SDL_ERROR;
    }
    return presentFrame(renderer, xfb, error, capacity);
}

OrreXdGlSdlPresent orre_xd_gl_sdl_present_black(OrreXdGlSdl *renderer, char *error, size_t capacity) {
    return presentFrame(renderer, nullptr, error, capacity);
}

int orre_xd_gl_sdl_close(OrreXdGlSdl **renderer, char *error, size_t capacity) {
    if (!current(renderer ? *renderer : nullptr, false, error, capacity)) return 0;
#ifdef ORRE_WINDOWS_RUNTIME
    auto *ready = *renderer;
    gx::glt::sync([&] {
        GXPC_Shutdown();
        if (SDL_GL_MakeCurrent(ready->window, nullptr) != 0) std::abort();
    });
    gx::glt::stop();
#else
    GXPC_Shutdown();
#endif
    destroy(*renderer);
    *renderer = nullptr;
    return 1;
}
