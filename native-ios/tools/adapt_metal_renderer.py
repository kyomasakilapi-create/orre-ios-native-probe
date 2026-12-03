"""固定ソースの一致を確認して、一時取得先だけへiOS適応を適用する。"""
import hashlib
from pathlib import Path

def adapt(source,pins,bridge=False,fifo=False):
    if fifo and not bridge:raise ValueError('FIFOには動的メモリー接続が必要です')
    source=Path(source)
    patches=[]
    def patch(relative,old,new):
        path=source/relative; text=path.read_text(encoding='utf-8')
        previous=next((row for row in patches if row['ファイル']==relative),None)
        expected=previous['変更後SHA256'] if previous else pins['ファイル'][relative]['SHA256']
        if hashlib.sha256(path.read_bytes()).hexdigest()!=expected or text.count(old)!=1: raise ValueError('固定ソースの変更位置が一致しません: '+relative)
        path.write_text(text.replace(old,new),encoding='utf-8',newline='\n')
        if previous: previous['変更後SHA256']=hashlib.sha256(path.read_bytes()).hexdigest()
        else: patches.append({'ファイル':relative,'変更前SHA256':expected,'変更後SHA256':hashlib.sha256(path.read_bytes()).hexdigest()})
    patch('ext/sms_gx/src/gx_platform.cpp','#include <SDL_metal.h>','#ifdef SMS_GX_HAVE_SDL2\n#include <SDL_metal.h>\n#endif')
    patch('ext/sms_gx/src/gx_platform.cpp','int GXPC_GameInputBlocked(void) { return menuVisible(); }',
          'int GXPC_GameInputBlocked(void) {\n#ifdef SMS_GX_HAVE_SDL2\n    return menuVisible();\n#else\n    return 0; // SDLなしではデスクトップメニューは存在しない。\n#endif\n}')
    patch('ext/sms_gx/src/mtl/glmtl_impl.h','#include <GL/glcorearb.h>','#include <GL/glcorearb.h>\n#include <TargetConditionals.h>')
    patch('ext/sms_gx/src/mtl/glmtl_device.mm','#include <objc/objc-runtime.h>','#include <objc/runtime.h>')
    patch('ext/sms_gx/src/mtl/glmtl_device.mm','    if (s_layer) s_layer.displaySyncEnabled = s_vsync != 0;',
          '#if TARGET_OS_OSX\n    if (s_layer) s_layer.displaySyncEnabled = s_vsync != 0;\n#endif // iOSの表示周期はホストの画面側で制御する。')
    patch('ext/sms_gx/src/mtl/glmtl_shader.mm','        o.platform = spirv_cross::CompilerMSL::Options::macOS;',
          '#if TARGET_OS_IPHONE\n        o.platform = spirv_cross::CompilerMSL::Options::iOS;\n#else\n        o.platform = spirv_cross::CompilerMSL::Options::macOS;\n#endif')
    patch('host/bundle.c','#include "colo.h"','#include "bundle_compat.h"')
    if bridge:
        if fifo:
            patch('ext/sms_gx/CMakeLists.txt', 'else()\n    message(STATUS "sms_gx: SDL2 not found - no window support")',
                  'else()\n    if(APPLE)\n        target_sources(sms_gx PRIVATE src/gx_game_panel.cpp)\n    endif()\n'
                  '    message(STATUS "sms_gx: SDL2 not found - no window support")')
            patch('ext/sms_gx/src/gx_game_panel.h', '#ifdef SMS_GX_HAVE_SDL2',
                  '#if defined(SMS_GX_HAVE_SDL2) || defined(__APPLE__)')
            patch('ext/sms_gx/src/gx_render.cpp', '#include "gx_internal.h"',
                  '#include "gx_internal.h"\n#include "gx_game_panel.h"')
            patch('ext/sms_gx/src/gx_render.cpp',
                  '    glBindFramebuffer(GL_FRAMEBUFFER, g_presentFbo);\n    memset(&s_stats, 0, sizeof(s_stats));',
                  '    glBindFramebuffer(GL_FRAMEBUFFER, g_presentFbo);\n'
                  '#ifndef SMS_GX_HAVE_SDL2\n    gx::gamePanelRender(winW, winH);\n#endif\n'
                  '    memset(&s_stats, 0, sizeof(s_stats));')
            patch('ext/sms_gx/src/gx_render.cpp', '#include "gx_game_panel.h"',
                  '#include "gx_game_panel.h"\n#include "xd_render_diagnostics.h"\n#include <cstdarg>\n#include <cstdio>\n#include <cstdlib>')
            patch('ext/sms_gx/src/gx_render.cpp', 'static void copyEfb(uint32_t ctrl) {',
                  '#include "xd_render_diagnostics.inc"\n\nstatic void copyEfb(uint32_t ctrl) {')
            patch('ext/sms_gx/src/gx_render.cpp', '        s_lastXfb = dest;',
                  '        recordDiagnosticCopy(dest, sw, sh);\n        s_lastXfb = dest;')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'void fatal(const char* fmt, ...) {\n    va_list ap;\n    va_start(ap, fmt);',
                  'extern "C" void orre_sms_gx_diagnostics_fatal(const char *, va_list, const void *);\n'
                  'void fatal(const char* fmt, ...) {\n    va_list ap, diagnostic;\n    va_start(ap, fmt);\n'
                  '    va_copy(diagnostic, ap);\n    orre_sms_gx_diagnostics_fatal(fmt, diagnostic, '
                  '__builtin_extract_return_addr(__builtin_return_address(0)));\n    va_end(diagnostic);')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'void writeBP(uint32_t value) {',
                  'extern "C" void orre_sms_gx_diagnostics_bp(unsigned, unsigned, uint32_t, int);\n'
                  'void writeBP(uint32_t value) {')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    if (reg >= BP_TEV_REG && reg < BP_TEV_REG + 8 && (data & 0x800000)) {',
                  '    if ((reg >= BP_TEV_COLOR_ENV && reg < BP_TEV_REG + 8) ||\n'
                  '        (reg >= BP_TEV_KSEL && reg < BP_TEV_KSEL + 8))\n'
                  '        orre_sms_gx_diagnostics_bp(1, 0, 0, 0);\n'
                  '    if (reg >= BP_TEV_REG && reg < BP_TEV_REG + 8 && (data & 0x800000)) {')
            patch('ext/sms_gx/src/gx_fifo.cpp', '        g.texImage[map] = static_cast<const uint8_t*>(physToPtr(data << 5));',
                  '        g.texImage[map] = static_cast<const uint8_t*>(physToPtr(data << 5));\n'
                  '        orre_sms_gx_diagnostics_bp(0, 1, data << 5, g.texImage[map] != nullptr);')
            patch('ext/sms_gx/src/gx_fifo.cpp','static uint8_t* s_redirect = nullptr;',
                  'static uint8_t* s_redirect = nullptr;\nstatic int (*s_orreFifoGuard)(uint32_t) = nullptr;')
            patch('ext/sms_gx/src/gx_fifo.cpp','    if (s_redirect) {\n        if (s_ringEnd && s_redirect + n >= s_ringEnd)',
                  '    if (s_redirect) {\n        if (s_orreFifoGuard && !s_orreFifoGuard(n)) return;\n        if (s_ringEnd && s_redirect + n >= s_ringEnd)')
            path=source/'ext/sms_gx/src/gx_fifo.cpp'
            with path.open('a',encoding='utf-8',newline='\n') as f:
                f.write('\nextern "C" void orre_sms_fifo_set_guard(int (*guard)(uint32_t)) { gx::s_orreFifoGuard = guard; }\n')
                f.write('extern "C" int orre_sms_fifo_guard_active(void) { return gx::s_orreFifoGuard != nullptr; }\n')
            next(row for row in patches if row['ファイル']=='ext/sms_gx/src/gx_fifo.cpp')['変更後SHA256']=hashlib.sha256(path.read_bytes()).hexdigest()
            patch('ext/sms_gx/src/gx_api.cpp','static bool s_recording = false;',
                  'static bool s_recording = false;\nextern "C" int orre_sms_fifo_recording(void) { return s_recording; }')
            patch('ext/sms_gx/src/gx_api.cpp','void GXAbortFrame(void) {}', '''extern "C" void orre_sms_gx_restore_revision_state(void) {
    // 実行済みの描画を確定し、別のCPU FIFOを記録中でも変更はGPへ直接適用する。
    flushBatch();
    for (unsigned format = 0; format < 8; ++format) {
        writeCP(CP_VAT_A + format, g.cpVatA[format] | (1u << 30));
        writeCP(CP_VAT_B + format, g.cpVatB[format] | (1u << 31));
    }
    const uint32_t revision = 0x3f;
    const uint32_t dualTexture = 1;
    writeXF(XF_REG_BASE, 1, &revision);
    writeXF(XF_REG_BASE + XFR_DUALTEX, 1, &dualTexture);
    g.bpMask = 0xffffff;
    writeBP(0x5800000f);
}
void GXAbortFrame(void) {}''')
            api_path = source / 'ext/sms_gx/src/gx_api.cpp'
            with api_path.open('a', encoding='utf-8', newline='\n') as file:
                file.write('\n#include "xd_texture_objects.inc"\n')
            next(row for row in patches if row['ファイル'] == 'ext/sms_gx/src/gx_api.cpp')['変更後SHA256'] = hashlib.sha256(api_path.read_bytes()).hexdigest()
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','    @autoreleasepool {\n        D = Device();',
              '    @autoreleasepool {\n        S = State{}; // 新しい文脈へ前回の書込マスクや結合状態を持ち越さない。\n        for (auto& attribute : S.attrib) attribute[3] = 1.0f;\n        D = Device();')
        # 終了時に破棄される実体を関数staticが借用し続けないようにする。
        # 所有元のマップは既にキャッシュなので、毎回その寿命に従って取得する。
        patch('ext/sms_gx/src/mtl/glmtl_draw.mm',
              '    static LayoutKey lastKey{~0u, 0, 0, 0};\n    static const VertexLayout* last = nullptr;\n    if (last && key == lastKey) return last;\n    auto it = s_layouts.find(key);\n    if (it != s_layouts.end()) {\n        lastKey = key;\n        return last = it->second;\n    }',
              '    auto it = s_layouts.find(key);\n    if (it != s_layouts.end()) return it->second;')
        patch('ext/sms_gx/src/mtl/glmtl_draw.mm','    s_layouts[key] = L;\n    lastKey = key;\n    return last = L;',
              '    s_layouts[key] = L;\n    return L;')
        patch('ext/sms_gx/src/mtl/glmtl_draw.mm',
              '    static PipeKey lastKey;\n    static Program* lastProgram = nullptr;\n    static __unsafe_unretained id<MTLRenderPipelineState> last = nil;\n    if (p == lastProgram && last && !memcmp(&k, &lastKey, sizeof k)) return last;\n', '')
        patch('ext/sms_gx/src/mtl/glmtl_draw.mm','    lastKey = k;\n    lastProgram = p;\n    last = pipe;\n    return pipe;', '    return pipe;')
        patch('ext/sms_gx/src/gx_render.cpp','void shaderShutdown();','void shaderShutdown();\nvoid rendererContextShutdown();')
        patch('ext/sms_gx/src/gx_render.cpp','static bool s_xfDirty = true;','static bool s_xfDirty = true;\nstatic uint64_t s_contextGeneration = 1;')
        patch('ext/sms_gx/src/gx_render.cpp','        static uint32_t cur[3] = {~0u, ~0u, ~0u};',
              '        static uint32_t cur[3] = {~0u, ~0u, ~0u};\n        static uint64_t generation = 0;\n        if (generation != s_contextGeneration) { cur[0]=cur[1]=cur[2]=~0u; generation=s_contextGeneration; }')
        patch('ext/sms_gx/src/gx_render.cpp','void GXPC_Shutdown(void) {\n    if (!s_ready) return;',
              'void GXPC_Shutdown(void) {\n    if (!s_ready) return;\n    flushBatch();\n    glFinish();')
        patch('ext/sms_gx/src/gx_render.cpp','    s_xfbs.clear();\n    s_ready = false;',
              '    s_xfbs.clear();\n    rendererContextShutdown();\n    s_ready = false;')
        patch('ext/sms_gx/src/gx_render.cpp','void GXPC_GetStats(GXPCStats* out) {\n    *out = s_stats;\n    out->shaderCompiles = g_statShaderCompiles;\n    out->textureUploads = g_statTexUploads;\n}\n\n}  // extern "C"',
              'void GXPC_GetStats(GXPCStats* out) {\n    *out = s_stats;\n    out->shaderCompiles = g_statShaderCompiles;\n    out->textureUploads = g_statTexUploads;\n}\n\n}  // extern "C"\n#include "renderer_cleanup.inc"')
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','bool s_active = false;',
              'bool s_active = false;\nbool s_externalLayer = false;')
        patch('ext/port_headers/port_include/dolphin/types.h',
              '#if defined(__APPLE__) && defined(__aarch64__)\n/* (Pokémon Colosseum: one window, host/colo.h\'s COLO_BASE, for both halves) */\n#define PORT_GAME_LO 0x10000000000ull\n#define PORT_GAME_HI 0x10000000000ull\n#else\n#define PORT_GAME_LO 0ull\n#define PORT_GAME_HI 0ull\n#endif',
              '#include <stdint.h>\n#ifdef __cplusplus\nextern "C" {\n#endif\nextern uint64_t orre_guest_base;\n#ifdef __cplusplus\n}\n#endif\n#define PORT_GAME_LO orre_guest_base\n#define PORT_GAME_HI orre_guest_base')
        patch('ext/sms_gx/src/gx_fifo.cpp',
              'static uint8_t* s_memBase = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(PORT_GAME_HI + 0x80000000u));',
              'static uint8_t* s_memBase = nullptr; // 初期化後に実際のiPhone用MEM1を接続する。')
        patch('ext/sms_gx/src/gx_fifo.cpp','static uint32_t s_memSize = 0x02000000;', 'static uint32_t s_memSize = 0;')
        patch('ext/sms_gx/src/gx_fifo.cpp','    if (!phys) return nullptr;\n    return s_memBase + phys;',
              '    if (!phys || !s_memBase || phys >= s_memSize) return nullptr;\n    return s_memBase + phys;')
        patch('ext/sms_gx/src/mtl/glmtl.h','    int vsync = 0;',
              '    void* metalLayer = nullptr; // UIKitが所有するCAMetalLayer。SDLとの同時指定は禁止。\n    int vsync = 0;')
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','    if (s_active) return true;',
              '    if (s_active) return !info.sdlWindow && info.metalLayer == (__bridge void*)s_layer;\n    if (info.sdlWindow && info.metalLayer) return false;')
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','        s_active = true;',
              '        if (info.metalLayer) {\n            CAMetalLayer* layer = (__bridge CAMetalLayer*)info.metalLayer;\n            if (![layer isKindOfClass:[CAMetalLayer class]]) return false;\n            s_layer = layer; // ARCで描画終了まで保持する。\n            s_layer.device = D.dev;\n            s_layer.pixelFormat = MTLPixelFormatBGRA8Unorm;\n            s_layer.framebufferOnly = YES;\n            s_layer.maximumDrawableCount = 3;\n            CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);\n            s_layer.colorspace = srgb;\n            CGColorSpaceRelease(srgb);\n            applyVsync();\n        }\n        s_active = true;')
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','        if (info.metalLayer) {',
              '        s_externalLayer = info.metalLayer != nullptr;\n        if (info.metalLayer) {')
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','    s_pool = objc_autoreleasePoolPush();',
              '    s_pool = s_externalLayer ? nullptr : objc_autoreleasePoolPush(); // UIKitのpoolをフレーム間でまたがない。')
        patch('ext/sms_gx/src/mtl/glmtl_device.mm','    s_active = false;\n}',
              '    if (s_pool) { objc_autoreleasePoolPop(s_pool); s_pool = nullptr; }\n    s_frame = 0;\n    for (auto& serial : s_frameSerial) serial = 0;\n    s_active = false;\n}')
    return patches
