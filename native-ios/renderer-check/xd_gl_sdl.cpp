#include "xd_gl_sdl.h"
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "sms_gx/gx_pc.h"
#include <cstdio>
#include <new>

struct OrreXdGlSdl {
    SDL_Window *window = nullptr;
    SDL_GLContext context = nullptr;
    SDL_threadID owner = 0;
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

bool current(const OrreXdGlSdl *renderer, char *error, size_t capacity) {
    if (!renderer || renderer->owner != SDL_ThreadID()) {
        report(error, capacity, "OpenGLの呼び出しには映像を開いたスレッドが必要です。");
        return false;
    }
    if (SDL_GL_GetCurrentContext() == renderer->context && SDL_GL_GetCurrentWindow() == renderer->window) return true;
    report(error, capacity, "所有しているOpenGLコンテキストが現在の描画先ではありません。");
    return false;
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
    renderer->owner = SDL_ThreadID();
    *output = renderer;
    return 1;
}

OrreXdGlSdlPresent orre_xd_gl_sdl_present(OrreXdGlSdl *renderer, const void *xfb,
                                         char *error, size_t capacity) {
    if (!current(renderer, error, capacity)) return ORRE_XD_GL_SDL_ERROR;
    if (!xfb) {
        report(error, capacity, "表示するXFBが指定されていません。");
        return ORRE_XD_GL_SDL_ERROR;
    }
    if (SDL_GetWindowFlags(renderer->window) & SDL_WINDOW_MINIMIZED) return ORRE_XD_GL_SDL_SKIPPED;
    int width = 0, height = 0;
    SDL_GL_GetDrawableSize(renderer->window, &width, &height);
    if (width <= 0 || height <= 0) return ORRE_XD_GL_SDL_SKIPPED;
    if (!GXPC_PresentXFB(xfb, width, height)) {
        report(error, capacity, "表示するXFBが描画側に登録されていません。");
        return ORRE_XD_GL_SDL_ERROR;
    }
    // SDL2の公開APIは戻り値なし。WindowsのSwapBuffers失敗はSDLエラーに入る。
    SDL_ClearError();
    SDL_GL_SwapWindow(renderer->window);
    const char *swapError = SDL_GetError();
    const bool swapped = !*swapError;
    if (!swapped) report(error, capacity, "OpenGLの画面を更新できませんでした。", swapError);
    GXPC_EndPresent();
    return swapped ? ORRE_XD_GL_SDL_PRESENTED : ORRE_XD_GL_SDL_ERROR;
}

int orre_xd_gl_sdl_close(OrreXdGlSdl **renderer, char *error, size_t capacity) {
    if (!current(renderer ? *renderer : nullptr, error, capacity)) return 0;
    GXPC_Shutdown();
    destroy(*renderer);
    *renderer = nullptr;
    return 1;
}
