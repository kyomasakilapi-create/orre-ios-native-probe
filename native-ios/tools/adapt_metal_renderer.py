"""固定ソースの一致を確認して、一時取得先だけへiOS適応を適用する。"""
import hashlib
from pathlib import Path

GC6E01_CLOCK_METRIC_SOURCE = '''
extern "C" void orre_sms_GXSetClockMetricGC6E01(GXPerf0 first, GXPerf1 second) {
    static_assert(GX_PERF0_CLOCKS == 34 && GX_PERF1_NONE == 22, "fixed GC6E01 metric selectors");
    if (first != GX_PERF0_CLOCKS || second != GX_PERF1_NONE)
        fatal("GC6E01: unsupported GP counter selectors");
    const auto &fifo = *reinterpret_cast<const FifoObjInt *>(&s_fifo);
    if (!rendererReady() || !fifo.base || !fifo.size || physToPtr(ptrToPhys(fifo.base)) != fifo.base)
        fatal("GC6E01: GP counter setup requires GXInit and bound MEM1");
    // 固定XDのdolphin/gx/GXPerf.cと同じXF選択値を、通常のFIFO順で適用する。
    constexpr uint16_t xfPerf = 6;
    constexpr uint32_t clocks = 0x21;
    const uint32_t previous = ST.xfReg[xfPerf];
    if (previous && previous != clocks)
        fatal("GC6E01: unexpected prior XF counter selector");
    if (previous == clocks)
        apiXF1(XF_REG_BASE + xfPerf, 0);
    apiXF1(XF_REG_BASE + xfPerf, clocks);
}
'''

def adapt(source,pins,bridge=False,fifo=False,gc6e01=False):
    if fifo and not bridge:raise ValueError('FIFOには動的メモリー接続が必要です')
    if gc6e01 and not fifo:raise ValueError('GC6E01の描画接続にはFIFOが必要です')
    source=Path(source)
    patches=[]
    def patch(relative,old,new,count=1):
        path=source/relative; text=path.read_text(encoding='utf-8')
        previous=next((row for row in patches if row['ファイル']==relative),None)
        expected=previous['変更後SHA256'] if previous else pins['ファイル'][relative]['SHA256']
        if hashlib.sha256(path.read_bytes()).hexdigest()!=expected or text.count(old)!=count: raise ValueError('固定ソースの変更位置が一致しません: '+relative)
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
    if gc6e01:
        # 画素モードを再送する。記録中は apiBP がCPU側の値をFIFOへ書く。
        patch('ext/sms_gx/src/gx_api.cpp', 'void GXPixModeSync(void) {}',
              'void GXPixModeSync(void) {}\nextern "C" void orre_sms_GXPixModeSyncGC6E01(void) {\n'
              '    apiBP(BP_PE_CONTROL, ST.bp[BP_PE_CONTROL]);\n}')
        metric = 'void GXSetGPMetric(GXPerf0, GXPerf1) {}'
        patch('ext/sms_gx/src/gx_api.cpp', metric, metric + GC6E01_CLOCK_METRIC_SOURCE)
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
                  '#include "gx_game_panel.h"\n#include "xd_render_diagnostics.h"\n#include <chrono>\n#include <cstdarg>\n#include <cstdio>\n#include <cstdlib>\n#include <cstring>')
            patch('ext/sms_gx/src/gx_render.cpp', 'void primitiveEnd(uint8_t op, uint32_t n) {\n    if (!s_ready || n == 0) return;',
                  'void primitiveEnd(uint8_t op, uint32_t n) {\n    if (!s_ready || n == 0) {\n'
                  '        orre_sms_gx_render_event(ORRE_PRIMITIVE_EMPTY, 1, 0); return;\n    }')
            patch('ext/sms_gx/src/gx_render.cpp', '    uint32_t k = primitiveIndices(op, n, base, w);',
                  '    uint32_t k = primitiveIndices(op, n, base, w);\n'
                  '    orre_sms_gx_render_event(k ? ORRE_PRIMITIVE_INDICES : ORRE_PRIMITIVE_EMPTY, k ? k : 1, 0);')
            patch('ext/sms_gx/src/gx_render.cpp', 'static void copyEfb(uint32_t ctrl) {',
                  '#include "xd_render_diagnostics.inc"\n\nstatic void copyEfb(uint32_t ctrl) {')
            patch('ext/sms_gx/src/mtl/glmtl_device.mm', 'Device D;', '''Device D;
extern "C" int orre_sms_mtl_supports_samples(unsigned count) {
    return D.dev && [D.dev supportsTextureSampleCount:count];
}''')
            patch('ext/sms_gx/src/gx_texture.cpp', 'static GLuint samplerFor(uint32_t mode0',
                  '''static unsigned s_qualityFilters;
extern "C" unsigned orre_sms_gx_quality_filters() { return s_qualityFilters; }
extern "C" void orre_sms_gx_reset_quality_filters() { s_qualityFilters = 0; }
static GLuint samplerFor(uint32_t mode0''')
            patch('ext/sms_gx/src/gx_texture.cpp', '    glSamplerParameteri(smp, GL_TEXTURE_MIN_FILTER, minf);',
                  '''    s_qualityFilters |= ((mode0 >> 4) & 1 ? ORRE_MAG_LINEAR : ORRE_MAG_NEAREST) |
        (lin ? ORRE_MIN_LINEAR : ORRE_MIN_NEAREST) |
        (levels <= 1 || !mip ? ORRE_MIP_NONE : mip == 1 ? ORRE_MIP_NEAREST : ORRE_MIP_LINEAR);
    if (effectMips) s_qualityFilters |= ORRE_MIP_EFFECT;
    glSamplerParameteri(smp, GL_TEXTURE_MIN_FILTER, minf);''')
            patch('ext/sms_gx/src/gx_render.cpp', 'void flushBatch() {',
                  'static int (*s_resumeFast)();\n'
                  'extern "C" void orre_sms_gx_set_resume_fast(int (*active)()) { s_resumeFast = active; }\n'
                  'static bool skipHiddenResumeDraw() { return s_resumeFast && s_resumeFast(); }\n\n'
                  'void flushBatch() {\n    if (skipHiddenResumeDraw()) { resetBatch(); return; }')
            patch('ext/sms_gx/src/gx_render.cpp', 'void executeCopy(uint32_t ctrl) {\n    if (!s_ready) return;\n    flushBatch();',
                  'void executeCopy(uint32_t ctrl) {\n    if (!s_ready) return;\n    flushBatch();\n'
                  '    if ((ctrl & (1u << 14)) && skipHiddenResumeDraw()) return;')
            render = 'ext/sms_gx/src/gx_render.cpp'
            patch(render, 'void onStateChange() {\n    if (s_bidx.size || s_barenaIdx) flushBatch();',
                  '''static void forgetProfileGeometry();
void onStateChange() {
    orre_sms_gx_render_event(ORRE_GX_STATE_CHANGES, 1, 0);
    if (s_bidx.size || s_barenaIdx) {
        orre_sms_gx_render_event(ORRE_GX_STATE_SPLITS, 1, 0);
        flushBatch();
    }
    forgetProfileGeometry();''')
            patch(render, 'static void forgetProfileGeometry();\nvoid onStateChange() {',
                  '''static void forgetProfileGeometry();
void orreProfileStateChange(OrreXdRenderEvent type) {
    if (s_bidx.size || s_barenaIdx) orre_sms_gx_render_event(type, 1, 0);
    onStateChange();
}
void onStateChange() {''')
            patch(render, 'PrimClass primClass(uint8_t op) {',
                  '''// The default matrix indices are constant across this pending batch.
// Explicit per-vertex indices and extended layouts keep the conservative barrier.
bool orreBatchUsesXfWord(uint32_t addr) {
    if (!s_bidx.size && !s_barenaIdx) return true;
    if ((s_bfmt & VF_MTX) || s_efbW != EFB_W || s_split.on) return true;
    const uint32_t a = g.xfReg[XFR_MATIDX_A], b = g.xfReg[XFR_MATIDX_B];
    const uint32_t position = a & 63;
    // The shader's XF upload packs only the first 96 normal words.
    if (position >= 30) return true;
    const uint32_t matrices[9] = {position, (a >> 6) & 63, (a >> 12) & 63, (a >> 18) & 63,
        (a >> 24) & 63, b & 63, (b >> 6) & 63, (b >> 12) & 63, (b >> 18) & 63};
    if (addr >= 0x400 && addr < 0x460) {
        for (uint32_t index : matrices)
            if (index >= 62) return true; // A texture matrix may read across the packed boundary.
        return addr >= 0x400 + position * 3 && addr < 0x400 + position * 3 + 9;
    }
    if (addr >= 256) return true;
    for (uint32_t index : matrices)
        if (addr >= index * 4 && addr < index * 4 + 12) return true;
    return false;
}

PrimClass primClass(uint8_t op) {''')
            patch(render, 'if (batchHasVertices() && (cls != s_bclass || fmt != s_bfmt)) flushBatch();',
                  '''if (batchHasVertices() && (cls != s_bclass || fmt != s_bfmt)) {
        orre_sms_gx_render_event(ORRE_FORMAT_BATCH_SPLIT, 1, 0);
        flushBatch();
    }''', count=3)
            patch(render, 'static void drawBatch() {\n    GxTimer timer;',
                  'static void recordProfileGeometry();\nstatic void drawBatch() {\n'
                  '    recordProfileGeometry();\n    GxTimer timer;')
            patch(render, '    StreamPiece pc[3];',
                  '''    const bool earlyFallback = !shaderHasEarlyFragmentTests() && earlyZWritesRejected();
    const uint32_t step = s_bclass == PRIM_TRIS ? 3 : s_bclass == PRIM_LINES ? 2 : 1;
    bool pack = orre_sms_gx_optimization() && !earlyFallback && !s_bidx.size &&
                s_segs.size() > 1 && s_barenaIdx <= 65536 && s_barenaVerts <= 65536;
    if (pack) {
        for (const BatchSeg& seg : s_segs)
            if (!seg.arena || !seg.verts || !seg.idx || seg.count % step) { pack = false; break; }
    }
    const uint32_t packedRanges = pack ? uint32_t(s_segs.size()) : 0;
    if (pack) {
        // Use the regular streamed upload for both vertices and indices. Keep
        // decoded vertices in FIFO order and use indices relative to this upload.
        for (const BatchSeg& seg : s_segs) {
            const size_t bytes = size_t(seg.nverts) * s_bstride;
            memcpy(s_bdata.reserve(bytes), seg.verts, bytes);
            s_bdata.size += bytes;
            uint32_t* indices = s_bidx.reserve(seg.count);
            for (uint32_t i = 0; i < seg.count; ++i) indices[i] = s_bcount + seg.idx[i];
            s_bidx.size += seg.count;
            s_bcount += seg.nverts;
        }
        s_segs.clear();
        s_barenaIdx = s_barenaVerts = 0;
        orre_sms_gx_render_event(ORRE_ARENA_PACKED, packedRanges - 1, 0);
    }
    StreamPiece pc[3];''')
            patch(render, '    bool earlyFallback = !shaderHasEarlyFragmentTests() && earlyZWritesRejected();',
                  '    // earlyFallback was evaluated before planning the shared upload.')
            patch(render, '    if (earlyFallback) {\n        const ShaderProgram* depthSp',
                  '''    orre_sms_gx_render_event(ORRE_GX_RANGES, uint32_t(pack ? packedRanges : ranges.size()), 0);
    if (orre_sms_gx_optimization() && !earlyFallback && ranges.size() > 1) {
        const GLsizei step = s_bclass == PRIM_TRIS ? 3 : s_bclass == PRIM_LINES ? 2 : 1;
        size_t kept = 0;
        for (const Range& range : ranges) {
            if (kept) {
                Range& prev = ranges[kept - 1];
                if (prev.vao == range.vao && prev.base == range.base &&
                    prev.iOff + size_t(prev.count) * 4 == range.iOff &&
                    prev.count % step == 0 && range.count % step == 0 &&
                    range.count <= INT32_MAX - prev.count) {
                    prev.count += range.count;
                    continue;
                }
            }
            ranges[kept++] = range;
        }
        orre_sms_gx_render_event(ORRE_GX_RANGES_MERGED, uint32_t(ranges.size() - kept), 0);
        ranges.resize(kept);
    }
    if (earlyFallback) {
        const ShaderProgram* depthSp''')
            patch(render, '            for (size_t i = 0; i < size_t(r.count); i += step) {',
                  '            orre_sms_gx_render_event(ORRE_ORDERED_DEPTH_CALLS, uint32_t(r.count / step), 0);\n'
                  '            for (size_t i = 0; i < size_t(r.count); i += step) {')
            patch(render, 'struct Xfb {\n    GLuint tex;',
                  '''static uint64_t s_efbStorageGeneration;
struct Xfb {
    uint64_t storageGeneration = 0;
    uint32_t drawGeneration = 0;
    uint32_t copiedAtFrame = 0;
    int sourceX = 0, sourceY = 0;
    GLuint tex;''')
            patch(render, 'static void efbFree() {',
                  'static void efbFree() {\n    ++s_efbStorageGeneration;')
            patch(render, '    s_xfbs.clear();\n    s_ready = false;',
                  '    releaseAsyncXfb();\n    s_xfbs.clear();\n    s_ready = false;')
            patch(render, '    if (disp) {\n        Xfb& xfb = s_xfbs[dest];',
                  '''    if (disp) {
        orre_sms_gx_render_event(ORRE_EFB_COPY_DISPLAY, 1, 0);
        Xfb& xfb = s_xfbs[dest];''')
            patch(render, '        const int y0 = scaled(y), sw = x1 - x0, sh = scaled(y + h) - y0;',
                  '''        const int y0 = scaled(y), sw = x1 - x0, sh = scaled(y + h) - y0;
        const bool reuse = orre_sms_gx_optimization() && xfb.tex && xfb.w == sw && xfb.h == sh &&
            xfb.storageGeneration == s_efbStorageGeneration && xfb.drawGeneration == s_drawGen &&
            xfb.sourceX == x0 && xfb.sourceY == y0 && s_frameNo - xfb.copiedAtFrame <= 3;
        xfb.storageGeneration = s_efbStorageGeneration;
        xfb.drawGeneration = s_drawGen;
        xfb.sourceX = x0;
        xfb.sourceY = y0;
        xfb.copiedAtFrame = s_frameNo;''')
            patch(render, '        glBindFramebuffer(GL_READ_FRAMEBUFFER, efbReadFbo(x0, y0, x0 + sw, y0 + sh, GL_COLOR_BUFFER_BIT));',
                  '        if (!reuse) glBindFramebuffer(GL_READ_FRAMEBUFFER, efbReadFbo(x0, y0, x0 + sw, y0 + sh, GL_COLOR_BUFFER_BIT));')
            patch(render, '        glBlitFramebuffer(x0, y0, x0 + sw, y0 + sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);',
                  '''        if (reuse) orre_sms_gx_render_event(ORRE_EFB_COPY_REUSE, 1, 0);
        else glBlitFramebuffer(x0, y0, x0 + sw, y0 + sh, 0, 0, sw, sh, GL_COLOR_BUFFER_BIT, GL_NEAREST);''')
            patch(render, '    } else {\n        uint32_t fmt = ((ctrl >> 3) & 1)',
                  '    } else {\n        orre_sms_gx_render_event(ORRE_EFB_COPY_TEXTURE, 1, 0);\n'
                  '        uint32_t fmt = ((ctrl >> 3) & 1)')
            patch(render, '    copyEfb(ctrl);\n    if (disp) pixMetricFrameShown();',
                  '''    {
        OrreRenderTimer copy(ORRE_RENDER_EFB_COPY);
        copyEfb(ctrl);
    }
    if (disp) {
        pixMetricFrameShown();
        recordProfileFrame();
        applyScaleAtFrameBoundary();
    }''')
            patch('ext/sms_gx/src/gx_render.cpp', 'static void drawBatch() {',
                  'static void recordDiagnosticDraw(uint32_t usedTextures);\n\nstatic void drawBatch() {')
            patch('ext/sms_gx/src/gx_render.cpp', '    for (int m = 0; m < 8; m++) {\n        if (!(used & (1u << m))) continue;',
                  '    recordDiagnosticDraw(used);\n    for (int m = 0; m < 8; m++) {\n        if (!(used & (1u << m))) continue;')
            patch('ext/sms_gx/src/gx_render.cpp', '    int w, h;\n};\nstatic std::unordered_map<const void*, Xfb>',
                  '    int w, h;\n    uint64_t diagnosticFrame = 0;\n};\nstatic std::unordered_map<const void*, Xfb>')
            patch('ext/sms_gx/src/gx_render.cpp', '        s_lastXfb = dest;',
                  '        recordDiagnosticCopy(dest, xfb, sw, sh);\n        s_lastXfb = dest;')
            patch('ext/sms_gx/src/gx_render.cpp', 'static bool s_xfDirty = true;',
                  'void orreWaitDrawSync() { glFinish(); }\nstatic bool s_xfDirty = true;')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'void (*drawSyncCallback)(uint16_t) = nullptr;',
                  '''void (*drawSyncCallback)(uint16_t) = nullptr;
void orreWaitDrawSync();
static bool s_batchFifoSync;
static std::vector<uint16_t> s_fifoSyncTokens;
extern "C" void orre_sms_gx_begin_fifo_sync_batch() {
    s_batchFifoSync = true;
}
extern "C" void orre_sms_gx_end_fifo_sync_batch() {
    s_batchFifoSync = false;
    if (s_fifoSyncTokens.empty()) return;
    if (orre_sms_gx_optimization()) flushBatch();
    orre_sms_gx_render_event(ORRE_FIFO_SYNC_TOKENS, static_cast<uint32_t>(s_fifoSyncTokens.size()), 0);
    orre_sms_gx_render_event(ORRE_FIFO_SYNC_WAITS, 1, 0);
    orreWaitDrawSync();
    for (uint16_t token : s_fifoSyncTokens) drawSyncCallback(token);
    s_fifoSyncTokens.clear();
}''')
            patch('ext/sms_gx/src/gx_fifo.cpp',
                  '            flushBatch();\n            drawSyncCallback(g.drawSyncToken);',
                  '''            if (s_batchFifoSync) {
                if (!orre_sms_gx_optimization()) flushBatch();
                else orre_sms_gx_render_event(ORRE_TOKEN_BATCH_JOIN, 1, 0);
                s_fifoSyncTokens.push_back(g.drawSyncToken);
            } else {
                flushBatch();
                orreWaitDrawSync();
                drawSyncCallback(g.drawSyncToken);
            }''')
            patch('ext/sms_gx/src/gx_fifo.cpp', '#include "gx_internal.h"',
                  '#include "gx_internal.h"\n#include "xd_render_diagnostics.h"')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    const uint8_t* end = p + n;\n    while (p < end) {\n        uint8_t op = p[0];',
                  '    const uint8_t* end = p + n;\n    unsigned audioCommands = 0;\n    while (p < end) {\n'
                  '        if ((audioCommands++ & 15u) == 0) orre_sms_gx_service_audio();\n'
                  '        uint8_t op = p[0];')
            patch('ext/sms_gx/src/gx_fifo.cpp', '        for (DlRun& r : e.runs) {',
                  '        for (DlRun& r : e.runs) {\n            orre_sms_gx_service_audio();')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    ArenaRef arena;             // where it is stored for drawing in place',
                  '    ArenaRef arena;             // where it is stored for drawing in place\n'
                  '    uint32_t primitives = 0;')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    DlRun& r = e.runs.back();',
                  '    DlRun& r = e.runs.back();\n    ++r.primitives;')
            patch('ext/sms_gx/src/gx_fifo.cpp',
                  '    bool unwritten = trustWriteStamps() && !e.hashAlways && unwrittenSince(data, size, e.checkedClock);',
                  '    // Native guest stores to FIFO lists may bypass write stamps. Verify the list and indexed inputs.\n'
                  '    bool unwritten = !s_dlDepth && trustWriteStamps() && !e.hashAlways && unwrittenSince(data, size, e.checkedClock);')
            patch('ext/sms_gx/src/gx_fifo.cpp', '            const uint32_t nidx = uint32_t(r.idx.size());',
                  '            orre_sms_gx_render_event(ORRE_PRIMITIVE, r.primitives, 0);\n'
                  '            const uint32_t nidx = uint32_t(r.idx.size());')
            patch('ext/sms_gx/src/gx_fifo.cpp', '            g_traceLastVat = op & 7;',
                  '            g_traceLastVat = op & 7;\n            OrreRenderTimer vertex(ORRE_RENDER_VERTEX);')
            patch('ext/sms_gx/src/gx_render.cpp',
                  '    const ShaderProgram* sp = shaderForCurrentState(false, s_bclass == PRIM_LINES);',
                  '    const ShaderProgram* sp;\n    {\n        OrreRenderTimer tev(ORRE_RENDER_TEV);\n'
                  '        sp = shaderForCurrentState(false, s_bclass == PRIM_LINES);\n    }')
            patch('ext/sms_gx/src/gx_render.cpp', '        GxTimer tt(&s_texSeconds);',
                  '        OrreRenderTimer texture(ORRE_RENDER_TEXTURE);\n        GxTimer tt(&s_texSeconds);')
            patch('ext/sms_gx/src/gx_render.cpp', '    uploadUniforms(sp, texW, texH);',
                  '    {\n        OrreRenderTimer tev(ORRE_RENDER_TEV);\n        uploadUniforms(sp, texW, texH);\n    }')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    primitiveEnd(opcode, kept);',
                  '    primitiveEnd(opcode, kept);\n'
                  '    orre_sms_gx_render_event(ORRE_PRIMITIVE, 1, 0);\n'
                  '    orre_sms_gx_render_event(ORRE_VERTICES_INPUT, count, 0);\n'
                  '    orre_sms_gx_render_event(ORRE_VERTICES_KEPT, kept, 0);\n'
                  '    if (!L.pos.mode) orre_sms_gx_render_event(ORRE_PRIMITIVE_NO_POSITION, 1, 0);')
            patch('ext/sms_gx/src/gx_fifo.cpp', '            const uint8_t* dl = callableList(be32(p + 1), sz);\n            if (s_dlDepth < 4 && dl) {',
                  '            const uint8_t* dl = callableList(be32(p + 1), sz);\n'
                  '            orre_sms_gx_render_event(ORRE_LIST_FIFO, 1, 0);\n'
                  '            if (!dl || s_dlDepth >= 4) orre_sms_gx_render_event(ORRE_LIST_REJECT, 1, 0);\n'
                  '            if (s_dlDepth < 4 && dl) {')
            patch('ext/sms_gx/src/gx_fifo.cpp', '                runCommands(dl, sz);',
                  '                if (orre_sms_gx_optimization()) callDisplayList(dl, sz);\n'
                  '                else runCommands(dl, sz);')
            patch('ext/sms_gx/src/gx_fifo.cpp', '            logmsg("unknown FIFO opcode',
                  '            orre_sms_gx_render_event(ORRE_FIFO_UNKNOWN, 1, 0);\n            logmsg("unknown FIFO opcode')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    return uint32_t(p - start);',
                  '    orre_sms_gx_render_event(ORRE_FIFO_PLAYED_BYTES, uint32_t(p - start), 0);\n'
                  '    return uint32_t(p - start);')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    if (used < size) logmsg("display list ends inside a command (%u of %u bytes used)", used, size);\n}\n// (debugging)',
                  '    if (used < size) {\n        orre_sms_gx_render_event(ORRE_FIFO_TRUNCATED, 1, 0);\n'
                  '        logmsg("display list ends inside a command (%u of %u bytes used)", used, size);\n    }\n}\n// (debugging)')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    if (dlReusable(e, data, size)) {',
                  '    if (dlReusable(e, data, size)) {\n'
                  '        orre_sms_gx_render_event(ORRE_LIST_CACHED_RUN, uint32_t(e.runs.size()), 0);')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'void fatal(const char* fmt, ...) {\n    va_list ap;\n    va_start(ap, fmt);',
                  'extern "C" void orre_sms_gx_diagnostics_fatal(const char *, va_list, const void *);\n'
                  'void fatal(const char* fmt, ...) {\n    va_list ap, diagnostic;\n    va_start(ap, fmt);\n'
                  '    va_copy(diagnostic, ap);\n    orre_sms_gx_diagnostics_fatal(fmt, diagnostic, '
                  '__builtin_extract_return_addr(__builtin_return_address(0)));\n    va_end(diagnostic);')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'void writeBP(uint32_t value) {',
                  'extern "C" void orre_sms_gx_diagnostics_bp(unsigned, unsigned, uint32_t, int);\n'
                  'void orreProfileStateChange(OrreXdRenderEvent type);\n'
                  'bool orreBatchUsesXfWord(uint32_t addr);\n'
                  '''static bool unusedTextureRegister(uint32_t reg) {
    // Mode/image/palette selector only. TLUT memory load is handled separately.
    const uint32_t low = reg & ~0x20u;
    if (low < BP_TX_MODE0 || low >= BP_TX_TLUT + 4) return false;
    const uint32_t map = (reg & 3) + ((reg & 0x20) ? 4 : 0);
    const uint32_t gen = g.bp[BP_GENMODE];
    for (unsigned i = 0; i < ((gen >> 10) & 15) + 1; ++i) {
        const uint32_t order = g.bp[BP_TREF + i / 2] >> ((i & 1) * 12);
        if ((order & 64) && (order & 7) == map) return false;
    }
    for (unsigned i = 0; i < 4 && i < ((gen >> 16) & 7); ++i)
        if (((g.bp[BP_RAS1_IREF] >> (6 * i)) & 7) == map) return false;
    return true;
}
'''
                  'void writeBP(uint32_t value) {')
            fifo_path = 'ext/sms_gx/src/gx_fifo.cpp'
            patch(fifo_path, '    for (uint32_t i = 0; i < count; i++, addr++) {\n        uint32_t v = words[i];',
                  '''    bool needsFlush = true;
    const bool combine = orre_sms_gx_optimization();
    for (uint32_t i = 0; i < count; i++, addr++) {
        uint32_t v = words[i];
        const bool changesMemory = addr < XF_MEM_WORDS && g.xfMem[addr] != v;
        const bool changesRegister = addr >= XF_REG_BASE && addr < XF_REG_BASE + XF_REG_COUNT &&
                                    g.xfReg[addr - XF_REG_BASE] != v;
        const bool unused = combine && changesMemory && !orreBatchUsesXfWord(addr);
        if (unused) orre_sms_gx_render_event(ORRE_XF_UNUSED_WRITE, 1, 0);
        if ((!combine || needsFlush) && (changesRegister || (changesMemory && !unused))) {
            orreProfileStateChange(ORRE_XF_BATCH_SPLIT);
            needsFlush = false;
        }''')
            patch(fifo_path, '            if (g.xfMem[addr] != v) {\n                onStateChange();',
                  '            if (changesMemory) {')
            patch(fifo_path, '            if (g.xfReg[r] != v) {\n                onStateChange();',
                  '            if (changesRegister) {')
            patch('ext/sms_gx/src/gx_fifo.cpp', '    if (reg >= BP_TEV_REG && reg < BP_TEV_REG + 8 && (data & 0x800000)) {',
                  '    if ((reg >= BP_TEV_COLOR_ENV && reg < BP_TEV_REG + 8) ||\n'
                  '        (reg >= BP_TEV_KSEL && reg < BP_TEV_KSEL + 8))\n'
                  '        orre_sms_gx_diagnostics_bp(1, 0, 0, 0);\n'
                  '    if (reg >= BP_TEV_REG && reg < BP_TEV_REG + 8 && (data & 0x800000)) {')
            # These registers are consumed at copy/palette execution, after its existing ordering barrier.
            patch('ext/sms_gx/src/gx_fifo.cpp', '    if (g.bp[reg] != data) {\n        onStateChange();',
                  '    if (g.bp[reg] != data) {\n'
                  '        switch (reg) {\n'
                  '        case BP_COPY_SRC_TL: case BP_COPY_SRC_WH: case BP_COPY_DST:\n'
                  '        case BP_COPY_STRIDE: case BP_COPY_YSCALE: case BP_LOADTLUT0:\n'
                  '            orre_sms_gx_render_event(ORRE_COPY_SETUP_NO_FLUSH, 1, 0);\n'
                  '            break;\n'
                  '        case BP_CLEAR_AR: case BP_CLEAR_GB: case BP_CLEAR_Z:\n'
                  '            if (orre_sms_gx_optimization()) {\n'
                  '                orre_sms_gx_render_event(ORRE_COPY_SETUP_NO_FLUSH, 1, 0);\n'
                  '                break;\n'
                  '            }\n'
                  '            orreProfileStateChange(ORRE_BP_BATCH_SPLIT); break;\n'
                  '        default:\n'
                  '            if (orre_sms_gx_optimization() && unusedTextureRegister(reg))\n'
                  '                orre_sms_gx_render_event(ORRE_BP_UNUSED_TEXTURE_WRITE, 1, 0);\n'
                  '            else orreProfileStateChange(ORRE_BP_BATCH_SPLIT);\n'
                  '            break;\n'
                  '        }')
            patch('ext/sms_gx/src/gx_fifo.cpp', '        g.texImage[map] = static_cast<const uint8_t*>(physToPtr(data << 5));',
                  '        g.texImage[map] = static_cast<const uint8_t*>(physToPtr(data << 5));\n'
                  '        orre_sms_gx_diagnostics_bp(0, 1, data << 5, g.texImage[map] != nullptr);')
            patch('ext/sms_gx/src/gx_internal.h', 'void setPipeRedirect(uint8_t* dest);', '''void setPipeRedirect(uint8_t* dest);
bool canRecordDisplayList(const void* dest, uint32_t size);
bool recordingDisplayList();
void startDisplayList(uint8_t* dest, uint32_t size);
uint32_t finishDisplayList(bool complete);''')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'static uint8_t* s_redirect = nullptr;', '''static uint8_t* s_redirect = nullptr;
static int (*s_orreFifoGuard)(uint32_t) = nullptr;
static int (*s_orreDisplayListGuard)(const void*, uint32_t) = nullptr;
static uint8_t* s_displayListLimit = nullptr;
static bool s_displayListOverflow = false;''')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'void setPipeRedirect(uint8_t* dest) {',
                  'void setPipeRedirect(uint8_t* dest) {\n'
                  '    if (recordingDisplayList()) fatal("GX cannot redirect an active display list");')
            patch('ext/sms_gx/src/gx_fifo.cpp', 'bool pipeIdle() { return s_pipeLen == 0; }', '''bool pipeIdle() { return s_pipeLen == 0; }

bool recordingDisplayList() { return s_displayListLimit != nullptr; }
bool canRecordDisplayList(const void* dest, uint32_t size) {
    return dest && size && size <= UINTPTR_MAX - reinterpret_cast<uintptr_t>(dest) &&
           (!s_orreDisplayListGuard || s_orreDisplayListGuard(dest, size));
}
void startDisplayList(uint8_t* dest, uint32_t size) {
    setPipeRedirect(dest);
    s_displayListLimit = dest + size;
    s_displayListOverflow = false;
}
uint32_t finishDisplayList(bool complete) {
    uint32_t size = 0;
    if (complete && !s_displayListOverflow) {
        const uint32_t used = uint32_t(s_redirect - s_redirectStart);
        const uint32_t padding = (0u - used) & 31;
        if (padding <= size_t(s_displayListLimit - s_redirect)) {
            memset(s_redirect, 0, padding);
            s_redirect += padding;  // Include the padding when stamping the writes on restore.
            size = used + padding;
        }
    }
    s_displayListLimit = nullptr;
    s_displayListOverflow = false;
    return size;
}''')
            patch('ext/sms_gx/src/gx_fifo.cpp','    if (s_redirect) {\n        if (s_ringEnd && s_redirect + n >= s_ringEnd)',
                  '''    if (recordingDisplayList()) {
        if (s_displayListOverflow || n > size_t(s_displayListLimit - s_redirect)) {
            s_displayListOverflow = true;
            return;
        }
        memcpy(s_redirect, bytes, n);
        s_redirect += n;
        orre_sms_gx_render_event(ORRE_FIFO_RECORDED_BYTES, n, 0);
        return;
    }
    if (s_redirect) {
        if (s_orreFifoGuard && !s_orreFifoGuard(n)) return;
'''
                  '        orre_sms_gx_render_event(ORRE_FIFO_RECORDED_BYTES, n, 0);\n'
                  '        if (s_ringEnd && s_redirect + n >= s_ringEnd)')
            path=source/'ext/sms_gx/src/gx_fifo.cpp'
            with path.open('a',encoding='utf-8',newline='\n') as f:
                f.write('\nextern "C" void orre_sms_fifo_set_guard(int (*guard)(uint32_t), '
                        'int (*displayListGuard)(const void*, uint32_t)) {\n'
                        '    gx::s_orreFifoGuard = guard;\n'
                        '    gx::s_orreDisplayListGuard = displayListGuard;\n}\n')
                f.write('extern "C" int orre_sms_fifo_guard_active(void) { return gx::s_orreFifoGuard != nullptr; }\n')
            next(row for row in patches if row['ファイル']=='ext/sms_gx/src/gx_fifo.cpp')['変更後SHA256']=hashlib.sha256(path.read_bytes()).hexdigest()
            patch('ext/sms_gx/src/gx_api.cpp','static bool s_recording = false;',
                  'static bool s_recording = false;\nextern "C" int orre_sms_fifo_recording(void) { return s_recording; }')
            patch('ext/sms_gx/src/gx_api.cpp', 'static uint8_t* s_dlBegin = nullptr;\nstatic uint32_t s_dlSize = 0;\n', '')
            patch('ext/sms_gx/src/gx_api.cpp', 'void GXBeginDisplayList(void* list, u32 size) {\n    flushDirtyVtx();',
                  'void GXBeginDisplayList(void* list, u32 size) {\n'
                  '    if (recordingDisplayList() || !canRecordDisplayList(list, size))\n'
                  '        fatal("GX display-list recording buffer is invalid or already in use");\n'
                  '    flushDirtyVtx();')
            patch('ext/sms_gx/src/gx_api.cpp', '''    s_dlBegin = static_cast<uint8_t*>(list);
    s_dlSize = size;
    setPipeRedirect(s_dlBegin);
}
u32 GXEndDisplayList(void) {
    uint8_t* end = getPipeRedirect();''', '''    startDisplayList(static_cast<uint8_t*>(list), size);
}
static u32 restoreAfterDisplayList(bool complete) {
    const u32 n = finishDisplayList(complete);''')
            patch('ext/sms_gx/src/gx_api.cpp', '''    uint32_t n = uint32_t(end - s_dlBegin);
    while (n & 31) s_dlBegin[n++] = 0;  // pad with NOPs to 32 bytes
    if (n > s_dlSize) logmsg("display list overflow (%u > %u)", n, s_dlSize);
    return n;
}''', '''    return n;
}
u32 GXEndDisplayList(void) {
    if (!recordingDisplayList()) fatal("GX has no active display list to end");
    return restoreAfterDisplayList(true);
}
extern "C" int orre_sms_display_list_recording(void) { return recordingDisplayList(); }
extern "C" void orre_sms_cancel_display_list(void) {
    if (recordingDisplayList()) restoreAfterDisplayList(false);
}''')
            patch('ext/sms_gx/src/gx_api.cpp', '#include "gx_internal.h"',
                  '#include "gx_internal.h"\n#include "xd_render_diagnostics.h"')
            patch('ext/sms_gx/src/gx_api.cpp', '    traceNoteBegin();',
                  '    traceNoteBegin();\n    orre_sms_gx_render_event(ORRE_GX_BEGIN, 1, 0);')
            patch('ext/sms_gx/src/gx_api.cpp', 'void GXCallDisplayList(void* list, u32 nbytes) {',
                  'void GXCallDisplayList(void* list, u32 nbytes) {\n'
                  '    orre_sms_gx_render_event(ORRE_LIST_API, 1, 0);')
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
                file.write('\n#include "xd_texture_objects.inc"\n#include "xd_color_abi.inc"\n')
            next(row for row in patches if row['ファイル'] == 'ext/sms_gx/src/gx_api.cpp')['変更後SHA256'] = hashlib.sha256(api_path.read_bytes()).hexdigest()
            texture = 'ext/sms_gx/src/gx_texture.cpp'
            patch(texture, '#include "gx_internal.h"', '#include "gx_internal.h"\n#include "xd_render_diagnostics.h"')
            patch(texture, '    TexEntry& e = s_cache[key];',
                  '    const uint64_t profileStarted = orre_sms_gx_texture_begin();\n    TexEntry& e = s_cache[key];')
            patch(texture, '    uint32_t total = 0;\n    {\n        uint32_t lw = w, lh = h;',
                  '    uint32_t total = orre_sms_gx_optimization() ? e.bytes : 0;\n'
                  '    if (!total) {\n        uint32_t lw = w, lh = h;')
            patch(texture, '    bool plain = false;  // not Mario',
                  '    orre_sms_gx_texture_end(profileStarted, upload);\n    bool plain = false;  // not Mario')
            patch(texture, 'struct TexEntry {\n    GLuint tex = 0;',
                  'struct TexEntry {\n    GLuint tex = 0;\n    OrreXdTexturePixels diagnosticPixels{};')
            patch(texture, '    if (GLuint ct = efbCopyLookup(ptr, &cw, &ch)) {',
                  '    if (GLuint ct = efbCopyLookup(ptr, &cw, &ch)) {\n'
                  '        orre_sms_gx_render_event(ORRE_TEXTURE_FROM_EFB, 1, 0);')
            patch(texture, '    if (!ptr) {\n        if (!s_whiteTex) {',
                  '    if (!ptr) {\n        orre_sms_gx_render_event(ORRE_TEXTURE_FALLBACK, 1, 0);\n        if (!s_whiteTex) {')
            patch(texture, '            decodeTexture(src, fmt, lw, lh, tlut, (tlutReg >> 10) & 3, s_decodeBuf.data());',
                  '            decodeTexture(src, fmt, lw, lh, tlut, (tlutReg >> 10) & 3, s_decodeBuf.data());\n'
                  '            if (l == 0 && orre_sms_gx_render_measuring()) {\n'
                  '                e.diagnosticPixels = {};\n'
                  '                const uint32_t stride = (lw * lh + 511) / 512;\n'
                  '                for (uint32_t i = stride / 2; i < lw * lh; i += stride) {\n'
                  '                    const uint8_t *pixel = s_decodeBuf.data() + 4 * i;\n'
                  '                    ++e.diagnosticPixels.sampled;\n'
                  '                    e.diagnosticPixels.nonblack += bool(pixel[0] | pixel[1] | pixel[2]);\n'
                  '                    e.diagnosticPixels.nonzero_alpha += pixel[3] != 0;\n'
                  '                }\n'
                  '            }')
            patch(texture, '    return e.tex;',
                  '    orre_sms_gx_texture_probe(fmt, w, h, &e.diagnosticPixels);\n    return e.tex;')
            for file in ('glmtl_device.mm', 'glmtl_draw.mm'):
                patch(f'ext/sms_gx/src/mtl/{file}', '#include "glmtl_impl.h"',
                      '#include "glmtl_impl.h"\n#include "xd_render_diagnostics.h"')
            device = 'ext/sms_gx/src/mtl/glmtl_device.mm'
            patch(device, '#include "xd_render_diagnostics.h"',
                  '#include "xd_render_diagnostics.h"\n#include <dispatch/dispatch.h>')
            patch(device, '    id<MTLCommandBuffer> cb;\n};\nstd::deque<InFlight>',
                  '    id<MTLCommandBuffer> cb;\n    dispatch_group_t completion;\n};\nstd::deque<InFlight>')
            patch(device, '    if (serial == 0 || serial <= D.completed) return;\n    if (serial > D.submitted) submit();',
                  '    if (serial == 0 || serial <= D.completed) return;\n'
                  '    orre_sms_gx_wait_checkpoint("glmtl::waitSerial");\n    if (serial > D.submitted) submit();')
            patch(device, """    for (const InFlight& f : s_inFlight)
        if (f.serial >= serial) {
            [f.cb waitUntilCompleted];
            break;
        }""", """    id<MTLCommandBuffer> cb = nil;
    dispatch_group_t completion = nil;
    for (const InFlight& f : s_inFlight) {
        if (f.serial < serial) continue;
        cb = f.cb;
        completion = f.completion;
        break;
    }
    if (cb) {
        // Keep the selected buffer alive independently of the in-flight deque during audio callbacks.
        OrreRenderTimer waiting(ORRE_RENDER_WAIT);
        if (cb.status < MTLCommandBufferStatusCompleted) {
            orre_sms_gx_wait_with_audio([](void *context, uint64_t ns) -> int {
                orre_sms_gx_wait_checkpoint("glmtl::waitSerial");
                auto group = (__bridge dispatch_group_t)context;
                return dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, ns)) == 0;
            }, (__bridge void *)completion);
        }
        [cb waitUntilCompleted];
    }""")
            patch(device, '        D.completed = f.serial;',
                  '        orre_sms_gx_render_event(st == MTLCommandBufferStatusError ? ORRE_METAL_ERROR : ORRE_METAL_COMPLETE, 1, f.serial);\n'
                  '        D.completed = f.serial;')
            patch(device, '    [cb commit];\n    s_inFlight.push_back(InFlight{serial, cb});',
                  """    dispatch_group_t completion = dispatch_group_create();
    dispatch_group_enter(completion);
    [cb addCompletedHandler:^(id<MTLCommandBuffer>) { dispatch_group_leave(completion); }];
    [cb commit];
    orre_sms_gx_render_event(ORRE_METAL_COMMIT, 1, serial);
    s_inFlight.push_back(InFlight{serial, cb, completion});""")
            patch(device, '                [mainCmd() presentDrawable:drawable];',
                  '                [mainCmd() presentDrawable:drawable];\n'
                  '                orre_sms_gx_render_event(ORRE_METAL_PRESENT, 1, currentSerial());')
            draw = 'ext/sms_gx/src/mtl/glmtl_draw.mm'
            patch(draw, '#include "xd_render_diagnostics.h"',
                  '#include "xd_render_diagnostics.h"\n#include <dispatch/dispatch.h>')
            patch(draw, 'id<MTLRenderPipelineState> createPipeline(Program* p, const VertexLayout* vl, const PipeKey& k) {',
                  """static id<MTLRenderPipelineState> orreCreatePipeline(MTLRenderPipelineDescriptor *descriptor,
                                                       NSError **error) {
    OrreRenderTimer timing(ORRE_RENDER_PIPELINE);
    orre_sms_gx_render_event(ORRE_PIPELINE_CREATE, 1, 0);
    if (!orre_sms_gx_service_audio())
        return [D.dev newRenderPipelineStateWithDescriptor:descriptor error:error];

    dispatch_semaphore_t finished = dispatch_semaphore_create(0);
    __block id<MTLRenderPipelineState> pipeline = nil;
    __block NSError *failure = nil;
    [D.dev newRenderPipelineStateWithDescriptor:descriptor
                              completionHandler:^(id<MTLRenderPipelineState> result, NSError *err) {
        pipeline = result;
        failure = err;
        dispatch_semaphore_signal(finished);
    }];
    for (;;) {
        const uint64_t ns = orre_sms_gx_service_audio();
        if (dispatch_semaphore_wait(finished, ns ? dispatch_time(DISPATCH_TIME_NOW, ns) : DISPATCH_TIME_FOREVER) == 0)
            break;
    }
    *error = failure;
    return pipeline;
}

id<MTLRenderPipelineState> createPipeline(Program* p, const VertexLayout* vl, const PipeKey& k) {""")
            patch(draw, '    id<MTLRenderPipelineState> pipe = [D.dev newRenderPipelineStateWithDescriptor:d error:&err];\n'
                        '    g_stats.pipelineSeconds += now() - t0;',
                  '    id<MTLRenderPipelineState> pipe = orreCreatePipeline(d, &err);\n'
                  '    g_stats.pipelineSeconds += now() - t0;')
            shader = 'ext/sms_gx/src/mtl/glmtl_shader.mm'
            patch(shader, '#include "glmtl_impl.h"',
                  '#include "glmtl_impl.h"\n#include "xd_render_diagnostics.h"\n#include <chrono>')
            patch(shader, """    int waiting = 0;
    if (j->state.compare_exchange_strong(waiting, 1)) {
        runJob(*j);  // not started yet: compile it here rather than wait for a thread
    } else {
        std::unique_lock<std::mutex> lk(j->m);
        j->cv.wait(lk, [&] { return j->state.load() == 2; });
    }""", """    OrreRenderTimer timing(ORRE_RENDER_SHADER);
    int waiting = 0;
    // When AI is active, leave an enqueued compile job on the existing shader workers.
    if ((!orre_sms_gx_service_audio() || s_threads <= 0) &&
        j->state.compare_exchange_strong(waiting, 1)) {
        runJob(*j);
    } else {
        std::unique_lock<std::mutex> lk(j->m);
        const auto completed = [&] { return j->state.load() == 2; };
        while (!completed()) {
            lk.unlock();
            const uint64_t ns = orre_sms_gx_service_audio();
            lk.lock();
            if (ns) j->cv.wait_for(lk, std::chrono::nanoseconds(ns), completed);
            else j->cv.wait(lk, completed);
        }
    }""")
            patch(draw, '    Program* p = g_programs.get(S.program);\n    if (!p) return false;\n    finishLink(p);\n    if (!p->linked) return false;',
                  '    Program* p = g_programs.get(S.program);\n'
                  '    if (!p) { orre_sms_gx_render_event(ORRE_METAL_NO_PROGRAM, 1, 0); return false; }\n'
                  '    finishLink(p);\n'
                  '    if (!p->linked) { orre_sms_gx_render_event(ORRE_METAL_LINK, 1, 0); return false; }')
            patch(draw, '    if (S.cullFace && S.cullMode == GL_FRONT_AND_BACK && mode != GL_POINTS && mode != GL_LINES && mode != GL_LINE_STRIP) return false;\n'
                        '    gatherTextures(p);\n    if (!ensureRendering()) return false;',
                  '    if (S.cullFace && S.cullMode == GL_FRONT_AND_BACK && mode != GL_POINTS && mode != GL_LINES && mode != GL_LINE_STRIP) {\n'
                  '        orre_sms_gx_render_event(ORRE_METAL_CULL, 1, 0); return false;\n    }\n'
                  '    gatherTextures(p);\n'
                  '    if (!ensureRendering()) { orre_sms_gx_render_event(ORRE_METAL_TARGET, 1, 0); return false; }')
            patch(draw, '    if (!pipe) return false;\n    if (!applyDynamicState()) return false;',
                  '    if (!pipe) { orre_sms_gx_render_event(ORRE_METAL_PIPELINE, 1, 0); return false; }\n'
                  '    if (!applyDynamicState()) { orre_sms_gx_render_event(ORRE_METAL_SCISSOR, 1, 0); return false; }')
            patch(draw, '        s_cc.pipeline = pipe;',
                  '        s_cc.pipeline = pipe;\n        orre_sms_gx_render_event(ORRE_METAL_PIPELINE_BIND, 1, 0);')
            patch(draw, '    return bindVertexInput(vl);',
                  '    const bool bound = bindVertexInput(vl);\n'
                  '    if (!bound) orre_sms_gx_render_event(ORRE_METAL_VERTEX, 1, 0);\n    return bound;')
            patch(draw, 'bool prepareDraw(GLenum mode) {',
                  'bool prepareDraw(GLenum mode) {\n    OrreRenderTimer encoding(ORRE_RENDER_METAL);')
            patch(draw, '    for (uint32_t slot = 0; slot < kSamplerArrayMax + B_SAMPLER_COUNT; slot++) {\n'
                        '        if (!(s_bind.used & (1u << slot))) continue;',
                  '    for (uint32_t remaining = s_bind.used; remaining; remaining &= remaining - 1) {\n'
                  '        const uint32_t slot = uint32_t(__builtin_ctz(remaining));')
            for empty in ('count <= 0', 'drawcount <= 0'):
                patch(draw, f'    if ({empty} || !prepareDraw(mode)) return;\n    id<MTLBuffer> ib = indexBuffer();\n    if (!ib) return;',
                      f'    if ({empty} || !prepareDraw(mode)) return;\n    OrreRenderTimer encoding(ORRE_RENDER_METAL);\n    id<MTLBuffer> ib = indexBuffer();\n'
                      '    if (!ib) { orre_sms_gx_render_event(ORRE_METAL_INDEX, 1, 0); return; }')
            patch(draw, '    if (!ib) { orre_sms_gx_render_event(ORRE_METAL_INDEX, 1, 0); return; }',
                  '    if (!ib) { orre_sms_gx_render_event(ORRE_METAL_INDEX, 1, 0); return; }\n'
                  '    orre_sms_gx_render_event(ORRE_METAL_DRAW_CALL, 1, 0);', count=2)
            for suffix in ('\n}\n\n// ------------------------------------------------------------------ glmtl', '\n}\nGLAPI_FN(void, x_glDrawElements)', '\n        }\n}\n\n// shaders'):
                patch(draw, 'g_stats.draws++;' + suffix,
                      'g_stats.draws++;\n        orre_sms_gx_render_event(ORRE_METAL_DRAW, 1, currentSerial());' + suffix)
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
        if fifo:
            impl = 'ext/sms_gx/src/mtl/glmtl_impl.h'
            patch(impl, 'struct Program {', '''struct Program {
    uint64_t recentPipelineKey = 0;
    __unsafe_unretained id<MTLRenderPipelineState> recentPipeline = nil;''')
            patch(shader, 'void destroyProgramObjects(Program* p) {',
                  'void destroyProgramObjects(Program* p) {\n    p->recentPipeline = nil;')
            patch(draw, '    auto it = p->pipelines.find(h);',
                  '    if (orre_sms_gx_optimization() && p->recentPipeline && p->recentPipelineKey == h) return p->recentPipeline;\n'
                  '    auto it = p->pipelines.find(h);')
            patch(draw, ' : (p->pipelines[h] = createPipeline(p, vl, k));\n    return pipe;',
                  ' : (p->pipelines[h] = createPipeline(p, vl, k));\n'
                  '    if (orre_sms_gx_optimization()) { p->recentPipelineKey = h; p->recentPipeline = pipe; }\n    return pipe;')
            patch(draw, 'std::unordered_map<LayoutKey, VertexLayout*, LayoutKeyHash> s_layouts;',
                  'std::unordered_map<LayoutKey, VertexLayout*, LayoutKeyHash> s_layouts;\n'
                  'static LayoutKey s_hotLayoutKey;\nstatic const VertexLayout* s_hotLayout;')
            patch(draw, '    auto it = s_layouts.find(key);\n    if (it != s_layouts.end()) return it->second;',
                  '''    if (orre_sms_gx_optimization() && s_hotLayout && key == s_hotLayoutKey) return s_hotLayout;
    auto it = s_layouts.find(key);
    if (it != s_layouts.end()) {
        if (orre_sms_gx_optimization()) {
            s_hotLayoutKey = key;
            s_hotLayout = it->second;
        }
        return it->second;
    }''')
            patch(draw, '    s_layouts[key] = L;\n    return L;',
                  '    s_layouts[key] = L;\n'
                  '    if (orre_sms_gx_optimization()) { s_hotLayoutKey = key; s_hotLayout = L; }\n    return L;')
            patch(draw, '    for (auto& kv : s_layouts) delete kv.second;',
                  '    s_hotLayout = nullptr;\n    for (auto& kv : s_layouts) delete kv.second;')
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
              'static uint8_t* s_memBase = nullptr; // 初期化後に実際のMEM1を接続する。')
        patch('ext/sms_gx/src/gx_fifo.cpp','static uint32_t s_memSize = 0x02000000;', '''static uint32_t s_memSize = 0;
static const void* s_memAlias = nullptr;

const void* canonicalMemoryPointer(const void* pointer) {
    if (s_memAlias) {
        const uintptr_t offset = reinterpret_cast<uintptr_t>(pointer) - reinterpret_cast<uintptr_t>(s_memAlias);
        if (offset < s_memSize) return s_memBase + offset;
    }
    return pointer;
}''')
        patch('ext/sms_gx/src/gx_fifo.cpp','    if (!phys) return nullptr;\n    return s_memBase + phys;',
              '    if (!phys || !s_memBase || phys >= s_memSize) return nullptr;\n    return s_memBase + phys;')
        patch('ext/sms_gx/src/gx_internal.h', 'uint32_t ptrToPhys(const void* p);',
              'uint32_t ptrToPhys(const void* p);\nconst void* canonicalMemoryPointer(const void* pointer);')
        patch('ext/sms_gx/src/gx_fifo.cpp', '    uintptr_t off = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(s_memBase);',
              '    uintptr_t off = reinterpret_cast<uintptr_t>(canonicalMemoryPointer(p)) - reinterpret_cast<uintptr_t>(s_memBase);')
        for entry in ('void memoryWritten(const void* p, size_t n) {',
                      'bool unwrittenSince(const void* p, size_t n, uint32_t since) {',
                      'bool isBigEndianData(const void* p) {'):
            patch('ext/sms_gx/src/gx_fifo.cpp', entry, entry + '\n    p = canonicalMemoryPointer(p);')
        patch('ext/sms_gx/src/gx_fifo.cpp', '    s_memSize = size;\n}',
              '    s_memSize = size;\n    s_memAlias = nullptr;\n}\n\n'
              'void orre_sms_GXSetMemoryAlias(const void* alias) { s_memAlias = s_memBase ? alias : nullptr; }')
        for entry in ('void GXPC_AddBigEndianRange(const void* p, uint32_t size) {',
                      'void GXPC_RemoveBigEndianRange(const void* p) {'):
            patch('ext/sms_gx/src/gx_fifo.cpp', entry, entry + '\n    p = canonicalMemoryPointer(p);')

        api = 'ext/sms_gx/src/gx_api.cpp'
        patch(api, '    callDisplayList(static_cast<const uint8_t*>(list), uint32_t(nbytes));',
              '    callDisplayList(static_cast<const uint8_t*>(canonicalMemoryPointer(list)), uint32_t(nbytes));')
        patch(api, '    ST.arrayBase[slot] = static_cast<const uint8_t*>(base);',
              '    base = canonicalMemoryPointer(base);\n    ST.arrayBase[slot] = static_cast<const uint8_t*>(base);')
        patch(api, '    if (!s_recording) ST.copyDest = dest;  // keep the full host pointer (64-bit hosts)',
              '    if (!s_recording) ST.copyDest = const_cast<void*>(canonicalMemoryPointer(dest));')
        patch(api, '    if (!s_recording) ST.texImage[map] = static_cast<const uint8_t*>(static_cast<const void*>(t->image));',
              '    if (!s_recording) ST.texImage[map] = static_cast<const uint8_t*>(canonicalMemoryPointer(t->image));')
        copy = 'ext/sms_gx/src/gx_render.cpp'
        patch(copy, 'void GXPC_InvalidateRange(const void* p, uint32_t size) {',
              'void GXPC_InvalidateRange(const void* p, uint32_t size) {\n    p = canonicalMemoryPointer(p);')
        for entry in ('int GXPC_PresentXFB(const void* xfb, int winW, int winH) {',
                      'int GXPC_ReadXFB(const void* xfb, uint8_t* rgba, int* w, int* h) {'):
            patch(copy, entry, entry + '\n    xfb = canonicalMemoryPointer(xfb);')
        if gc6e01:
            fifo_source = 'ext/sms_gx/src/gx_fifo.cpp'
            patch(fifo_source, 'void (*drawSyncCallback)(uint16_t) = nullptr;',
                  'void (*drawSyncCallback)(uint16_t) = nullptr;\n'
                  'static void (*s_gc6e01DrawDone)(void) = nullptr;\n'
                  'static void (*s_gc6e01DrawSync)(uint16_t) = nullptr;\n'
                  'extern "C" void orre_sms_GXObserveDrawDoneGC6E01(void (*observer)(void)) {\n'
                  '    s_gc6e01DrawDone = observer;\n}\n'
                  'extern "C" void orre_sms_GXObserveDrawSyncGC6E01(void (*observer)(uint16_t)) {\n'
                  '    s_gc6e01DrawSync = observer;\n}')
            patch(fifo_source, '        if (reg == BP_PE_TOKEN_INT && drawSyncCallback && !g_gxReplay) {',
                  '        if (reg == BP_PE_TOKEN_INT && s_gc6e01DrawSync) {\n'
                  '            flushBatch();\n'
                  '            s_gc6e01DrawSync(g.drawSyncToken);\n'
                  '        } else if (reg == BP_PE_TOKEN_INT && drawSyncCallback && !g_gxReplay) {')
            patch(fifo_source, '    case BP_DRAWDONE:\n        flushBatch();\n        g.bp[reg] = data;\n        return;',
                  '    case BP_DRAWDONE:\n        flushBatch();\n        g.bp[reg] = data;\n'
                  '        if (data == 2 && s_gc6e01DrawDone) s_gc6e01DrawDone();\n        return;')
            patch('ext/sms_gx/src/gx_render.cpp', 'uint32_t g_statTexUploads, g_statShaderCompiles;',
                  '''extern "C" void* orre_sms_GXCreateDrawFenceGC6E01() {
    return glFenceSync ? glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0) : nullptr;
}
extern "C" int orre_sms_GXPollDrawFenceGC6E01(void* fence) {
    const GLenum status = glClientWaitSync(static_cast<GLsync>(fence), GL_SYNC_FLUSH_COMMANDS_BIT, 0);
    if (status == GL_ALREADY_SIGNALED || status == GL_CONDITION_SATISFIED) return 1;
    return status == GL_TIMEOUT_EXPIRED ? 0 : -1;
}
extern "C" void orre_sms_GXDestroyDrawFenceGC6E01(void* fence) {
    glDeleteSync(static_cast<GLsync>(fence));
}

uint32_t g_statTexUploads, g_statShaderCompiles;''')
            patch('ext/sms_gx/src/mtl/glmtl_impl.h', 'struct Sync {\n    uint64_t serial;\n};',
                  'struct Sync {\n    uint64_t serial;\n    id<MTLCommandBuffer> command;\n};')
            patch('ext/sms_gx/src/mtl/glmtl_objects.mm', '    Sync* s = new Sync{currentSerial()};',
                  '    id<MTLCommandBuffer> command = mainCmd();\n'
                  '    if (!command) return nullptr;\n'
                  '    Sync* s = new Sync{currentSerial(), command};')
            patch('ext/sms_gx/src/mtl/glmtl_objects.mm',
                  '    if (serialDone(y->serial)) return GL_ALREADY_SIGNALED;',
                  '    if (serialDone(y->serial)) return y->command.status == MTLCommandBufferStatusCompleted\n'
                  '        ? GL_ALREADY_SIGNALED : GL_WAIT_FAILED;')
            patch('ext/sms_gx/src/mtl/glmtl_objects.mm',
                  '    waitSerial(y->serial);\n    return GL_CONDITION_SATISFIED;',
                  '    waitSerial(y->serial);\n'
                  '    return y->command.status == MTLCommandBufferStatusCompleted\n'
                  '        ? GL_CONDITION_SATISFIED : GL_WAIT_FAILED;')
            patch(fifo_source, 'static uint32_t s_memSize = 0;', '''static uint32_t s_memSize = 0;
// GPのテクスチャアドレスで表現でき、32MiBのMEM1窓とは重ならない固定スロット。
static constexpr uint32_t kGc6e01DepthTexture = 0x03ffffe0;
static const uint8_t* s_gc6e01DepthTexture = nullptr;

uint32_t gc6e01TexturePhysical(const void* image) {
    return image && image == s_gc6e01DepthTexture ? kGc6e01DepthTexture : ptrToPhys(image);
}
static const uint8_t* gc6e01TexturePointer(uint32_t physical) {
    return physical == kGc6e01DepthTexture ? s_gc6e01DepthTexture : static_cast<const uint8_t*>(physToPtr(physical));
}''')
            patch(fifo_source,
                  '        g.texImage[map] = static_cast<const uint8_t*>(physToPtr(data << 5));',
                  '        g.texImage[map] = gc6e01TexturePointer(data << 5);')
            patch(fifo_source,
                  'void GXPC_SetMemoryWindow(void* base, uint32_t size) {\n    s_memBase',
                  'void orre_sms_GXMapDepthTextureGC6E01(const uint8_t* image) { s_gc6e01DepthTexture = image; }\n\n'
                  'void GXPC_SetMemoryWindow(void* base, uint32_t size) {\n    s_gc6e01DepthTexture = nullptr;\n    s_memBase')
            api_source = 'ext/sms_gx/src/gx_api.cpp'
            patch(api_source, 'void GXWaitDrawDone(void) { flushBatch(); }',
                  'void GXWaitDrawDone(void) { flushBatch(); }\n'
                  'extern "C" void orre_sms_GXIssueDrawDoneGC6E01(void) { apiBP(BP_DRAWDONE, 2); }\n'
                  'extern "C" void orre_sms_GXIssueDrawSyncGC6E01(uint16_t token) {\n'
                  '    apiBP(BP_PE_TOKEN_INT, token);\n'
                  '    apiBP(BP_PE_TOKEN, token);\n}')
            patch(api_source, 'using namespace gx;',
                  'namespace gx { uint32_t gc6e01TexturePhysical(const void*); }\nusing namespace gx;')
            patch(api_source,
                  '    apiBP(bpTexReg(BP_TX_IMAGE3, map), ptrToPhys(t->image) >> 5);',
                  '    apiBP(bpTexReg(BP_TX_IMAGE3, map), gc6e01TexturePhysical(t->image) >> 5);')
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
