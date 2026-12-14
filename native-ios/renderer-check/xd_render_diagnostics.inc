// gx_render.cpp内のファイル。ここで使う状態はGX/VIの実行権で直列化される。
static bool s_diagnosticsEnabled, s_sampleNextCopy, s_profileEnabled, s_optimizationEnabled;
static OrreXdRenderSummary s_diagnostics;
static unsigned s_previousTextureUploads, s_previousShaderCompiles;
static uint64_t s_profileFrameNs[ORRE_RENDER_STAGE_COUNT];
static std::vector<uint8_t> s_previousVertices;
static std::vector<uint32_t> s_previousIndices;
static bool s_previousGeometry;
static unsigned s_previousFmt;
static PrimClass s_previousClass;
static uint64_t s_frameSequence;
static GLuint s_xfbReadBuffer;
static GLsync s_xfbReadFence;
static size_t s_xfbReadBytes, s_xfbReadCapacity;
static int s_scaleRequest, s_scaleResult;
static OrreXdRenderQuality s_scaleActual;
extern "C" int orre_sms_mtl_supports_samples(unsigned count);
extern "C" void orre_sms_gx_reset_quality_filters();

extern "C" void orre_sms_gx_set_optimization(int enabled) { s_optimizationEnabled = !!enabled; }
extern "C" int orre_sms_gx_optimization(void) { return s_optimizationEnabled; }

extern "C" int orre_sms_gx_configure_quality(int scale, int anisotropy, int msaa, OrreXdRenderQuality *actual) {
    s_scaleRequest = s_scaleResult = 0;
    scale = scale == 2 || scale == 3 ? scale : 1;
    anisotropy = anisotropy == 4 || anisotropy == 16 ? anisotropy : 0;
    const int requestedMsaa = msaa == 2 || msaa == 4 ? msaa : 0;
    const int supportedMsaa = requestedMsaa && orre_sms_mtl_supports_samples(requestedMsaa) ? requestedMsaa : 0;
    const bool resized = rendererResize(static_cast<float>(scale), supportedMsaa);
    textureResetSamplers(resized ? static_cast<float>(anisotropy) : 0);
    orre_sms_gx_reset_quality_filters();
    actual->scale = static_cast<int>(efbScale());
    actual->anisotropy = static_cast<int>(textureAniso());
    actual->msaa = rendererMsaa();
    rendererEfbSize(&actual->efb_width, &actual->efb_height);
    return resized && actual->msaa == requestedMsaa && actual->anisotropy == anisotropy;
}

extern "C" void orre_sms_gx_request_scale(int scale) {
    if (scale >= 1 && scale <= 3) s_scaleRequest = scale;
}

extern "C" int orre_sms_gx_take_scale_result(OrreXdRenderQuality *actual) {
    const int result = s_scaleResult;
    s_scaleResult = 0;
    if (result) *actual = s_scaleActual;
    return result;
}

extern "C" void orre_sms_gx_cancel_xfb() {
    if (s_xfbReadFence) glDeleteSync(s_xfbReadFence);
    s_xfbReadFence = nullptr;
}

static void releaseAsyncXfb() {
    orre_sms_gx_cancel_xfb();
    if (s_xfbReadBuffer) glDeleteBuffers(1, &s_xfbReadBuffer);
    s_xfbReadBuffer = 0;
    s_xfbReadCapacity = 0;
}

static void applyScaleAtFrameBoundary() {
    if (!s_scaleRequest) return;
    const int scale = s_scaleRequest;
    s_scaleRequest = 0;
    s_scaleResult = rendererResize(static_cast<float>(scale), rendererMsaa()) ? 1 : -1;
    s_scaleActual.scale = int(efbScale());
    s_scaleActual.msaa = rendererMsaa();
    s_scaleActual.anisotropy = int(textureAniso());
    rendererEfbSize(&s_scaleActual.efb_width, &s_scaleActual.efb_height);
}

extern "C" int orre_sms_gx_queue_xfb(const void *address, int *width, int *height) {
    const auto xfb = s_xfbs.find(canonicalMemoryPointer(address));
    if (s_xfbReadFence || xfb == s_xfbs.end()) return 0;
    *width = xfb->second.w;
    *height = xfb->second.h;
    if (*width <= 0 || *width > 4096 || *height <= 0 || *height > 4096) return 0;
    s_xfbReadBytes = size_t(*width) * *height * 4;
    if (!s_xfbReadBuffer) glGenBuffers(1, &s_xfbReadBuffer);
    if (!s_xfbReadBuffer) return 0;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, s_xfbReadBuffer);
    if (s_xfbReadBytes > s_xfbReadCapacity) {
        glBufferData(GL_PIXEL_PACK_BUFFER, s_xfbReadBytes, nullptr, GL_STREAM_READ);
        s_xfbReadCapacity = s_xfbReadBytes;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, s_tmpFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, xfb->second.tex, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, *width, *height, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, s_efbFbo);
    glcInvalidate();
    s_xfbReadFence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (s_xfbReadFence) orre_sms_gx_render_event(ORRE_ASYNC_XFB, 1, 0);
    return s_xfbReadFence != nullptr;
}

extern "C" int orre_sms_gx_async_xfb_ready() {
    if (!s_xfbReadFence) return 0;
    const GLenum result = glClientWaitSync(s_xfbReadFence, 0, 0);
    return result == GL_ALREADY_SIGNALED || result == GL_CONDITION_SATISFIED;
}

extern "C" int orre_sms_gx_take_xfb(void *pixels, size_t bytes) {
    if (!pixels || bytes != s_xfbReadBytes || !orre_sms_gx_async_xfb_ready()) return 0;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, s_xfbReadBuffer);
    const void *mapped = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, s_xfbReadBytes, GL_MAP_READ_BIT);
    if (mapped) {
        std::memcpy(pixels, mapped, s_xfbReadBytes);
        glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    orre_sms_gx_cancel_xfb();
    return mapped != nullptr;
}

struct DiagnosticSubmission {
    uint64_t serial, first, last, draws;
};
static DiagnosticSubmission s_submissions[64];
static std::atomic<void (*)(const char *, const void *)> s_reportFatal{nullptr};

static thread_local OrreRenderAudioService s_audioService;
static thread_local void *s_audioContext;
static thread_local void (*s_waitCheckpoint)(void *, const char *);
static thread_local void *s_waitCheckpointContext;

extern "C" void orre_sms_gx_set_wait_checkpoint(void (*checkpoint)(void *, const char *), void *context) {
    s_waitCheckpoint = checkpoint;
    s_waitCheckpointContext = context;
}

extern "C" void orre_sms_gx_wait_checkpoint(const char *function) {
    if (s_waitCheckpoint) s_waitCheckpoint(s_waitCheckpointContext, function);
}

extern "C" void orre_sms_gx_set_audio_service(OrreRenderAudioService service, void *context) {
    s_audioContext = context;
    s_audioService = service;
}

static thread_local int s_stage = -1;
static thread_local uint64_t s_stageStarted;
static std::atomic<uint64_t> s_activeRenderStage;

static uint64_t renderClock() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

extern "C" void orre_sms_gx_set_profile(int enabled) {
    s_profileEnabled = !!enabled;
    std::fill(std::begin(s_profileFrameNs), std::end(s_profileFrameNs), 0);
    s_previousGeometry = false;
    s_sampleNextCopy = !s_profileEnabled;
}

extern "C" uint64_t orre_sms_gx_texture_begin(void) {
    return s_profileEnabled ? renderClock() : 0;
}

extern "C" void orre_sms_gx_texture_end(uint64_t start, int converted) {
    if (start) s_diagnostics.texture_cache_ns[!!converted] += renderClock() - start;
    orre_sms_gx_render_event(converted ? ORRE_TEXTURE_CONVERT : ORRE_TEXTURE_CACHE_HIT, 1, 0);
}

extern "C" unsigned orre_sms_gx_active_stage(uint64_t *elapsed_ms) {
    const uint64_t state = s_activeRenderStage.load(std::memory_order_relaxed);
    const uint64_t now = renderClock() / 1000000;
    const uint64_t started = state >> 8;
    *elapsed_ms = state && now >= started ? now - started : 0;
    return state & 0xff;
}

static void updateRenderStage(int stage) {
    const uint64_t now = renderClock();
    if (s_stage >= 0) {
        const uint64_t elapsed = now - s_stageStarted;
        s_diagnostics.time_ns[s_stage] += elapsed;
        if (s_profileEnabled) s_profileFrameNs[s_stage] += elapsed;
    }
    s_stageStarted = now;
    s_stage = stage;
    s_activeRenderStage.store(stage < 0 ? 0 :
        (now / 1000000 << 8) | static_cast<unsigned>(stage + 1), std::memory_order_relaxed);
}

extern "C" int orre_sms_gx_begin_stage(OrreRenderStage stage) {
    if (!s_diagnosticsEnabled || (s_stage < 0 && stage != ORRE_RENDER_FIFO)) return -2;
    const int previous = s_stage;
    updateRenderStage(stage);
    return previous;
}

extern "C" void orre_sms_gx_end_stage(int previous) {
    if (previous != -2) updateRenderStage(previous);
}

extern "C" uint64_t orre_sms_gx_service_audio(void) {
    if (!s_audioService) return 0;
    OrreRenderTimer measured(ORRE_RENDER_AUDIO);
    return s_audioService(s_audioContext);
}

extern "C" int orre_sms_gx_render_measuring(void) { return s_diagnosticsEnabled; }

static void recordProfileFrame() {
    if (!s_profileEnabled) return;
    if (s_stage >= 0) updateRenderStage(s_stage);
    for (unsigned i = 0; i < ORRE_RENDER_STAGE_COUNT; ++i) {
        s_diagnostics.peak_frame_ns[i] = std::max(s_diagnostics.peak_frame_ns[i], s_profileFrameNs[i]);
        s_profileFrameNs[i] = 0;
    }
    s_previousGeometry = false;
}

static void forgetProfileGeometry() { s_previousGeometry = false; }

static void recordProfileGeometry() {
    if (!s_profileEnabled) return;
    if (s_barenaIdx || !s_bidx.size || !s_bdata.size ||
        s_bdata.size > 65536 || s_bidx.size > 16384) {
        s_previousGeometry = false;
        return;
    }
    ++s_diagnostics.events[ORRE_GEOMETRY_CHECKED];
    if (s_previousGeometry && s_previousFmt == s_bfmt && s_previousClass == s_bclass &&
        s_previousVertices.size() == s_bdata.size && s_previousIndices.size() == s_bidx.size &&
        !std::memcmp(s_previousVertices.data(), s_bdata.data, s_bdata.size) &&
        !std::memcmp(s_previousIndices.data(), s_bidx.data, s_bidx.size * sizeof(uint32_t))) {
        ++s_diagnostics.events[ORRE_GEOMETRY_REPEAT];
        return;
    }
    s_previousVertices.assign(s_bdata.data, s_bdata.data + s_bdata.size);
    s_previousIndices.assign(s_bidx.data, s_bidx.data + s_bidx.size);
    s_previousFmt = s_bfmt;
    s_previousClass = s_bclass;
    s_previousGeometry = true;
}

static void recordDiagnosticDraw(uint32_t usedTextures) {
    if (!s_diagnosticsEnabled) return;
    auto &s = s_diagnostics;
    if (!(g.bp[BP_CMODE0] & 8)) ++s.events[ORRE_DRAW_COLOR_MASKED];
    if (!usedTextures) return;
    ++s.events[ORRE_DRAW_TEXTURED];
    s.textured_blend = g.bp[BP_CMODE0];
    s.textured_depth = g.bp[BP_ZMODE];
    s.textured_alpha_test = g.bp[BP_ALPHACOMPARE];
    s.textured_scissor_tl = g.bp[BP_SCISSOR_TL];
    s.textured_scissor_br = g.bp[BP_SCISSOR_BR];
    s.textured_tev_order = g.bp[BP_TREF];
}

extern "C" void orre_sms_gx_texture_probe(unsigned format, unsigned width, unsigned height, const OrreXdTexturePixels *pixels) {
    if (!s_diagnosticsEnabled) return;
    auto &s = s_diagnostics;
    ++s.events[ORRE_TEXTURE_BOUND];
    if (!pixels->sampled) return;
    s.events[ORRE_TEXTURE_TRANSPARENT] += pixels->nonzero_alpha == 0;
    s.events[ORRE_TEXTURE_BLACK] += pixels->nonblack == 0;
    s.last_texture_format = format;
    s.last_texture_width = width;
    s.last_texture_height = height;
    s.texture_pixels = *pixels;
}

extern "C" void orre_sms_gx_render_event(OrreXdRenderEvent event, uint32_t amount, uint64_t serial) {
    if (!s_diagnosticsEnabled) return;
    auto &s = s_diagnostics;
    s.events[event] += amount;
    if (!serial) return;
    auto &submission = s_submissions[serial % 64];
    if (event == ORRE_METAL_DRAW) {
        if (!s.first_draw_serial) s.first_draw_serial = serial;
        s.last_draw_serial = serial;
        if (submission.serial != serial) submission = {serial, s_frameSequence + 1, 0, 0};
        submission.last = s_frameSequence + 1;
        submission.draws += amount;
    } else if (event == ORRE_METAL_COMMIT) {
        s.last_committed_serial = serial;
    } else if (event == ORRE_METAL_ERROR) {
        s.last_error_serial = serial;
    } else if (event == ORRE_METAL_COMPLETE) {
        s.last_completed_serial = serial;
        if (submission.serial == serial) {
            if (!s.completed_draw_from_frame) s.completed_draw_from_frame = submission.first;
            s.completed_draw_through_frame = submission.last;
            s.completed_draws += submission.draws;
            submission = {};
        }
    }
}

extern "C" void orre_sms_gx_diagnostics_set_fatal(void (*report)(const char *, const void *)) {
    s_reportFatal.store(report);
}

extern "C" void orre_sms_gx_diagnostics_fatal(const char *format, va_list args, const void *caller) {
    const auto report = s_reportFatal.load();
    if (!report) return;
    char message[192];
    std::vsnprintf(message, sizeof message, format, args);
    report(message, caller);
}

static uint32_t diagnosticGuestAddress(const void *pointer) {
    pointer = canonicalMemoryPointer(pointer);
    const uint32_t physical = GXPC_PtrToPhys(pointer);
    return physical && GXPC_PhysToPtr(physical) == pointer ? 0x80000000u + physical : 0;
}

static OrreXdPixelCounts countDiagnosticPixels(int width, int height) {
    if (width <= 0 || height <= 0 || width > 2048 || height > 2048 ||
        glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) return {};
    const unsigned count = unsigned(width) * unsigned(height);
    // glReadPixelsはPBOを使わず、既存のRGBA読取と同じ形式で数える。
    auto *rgba = static_cast<uint8_t *>(std::calloc(count, 4));
    if (!rgba) return {};
    GLint packBuffer = 0, packAlignment = 4, packRowLength = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &packBuffer);
    glGetIntegerv(GL_PACK_ALIGNMENT, &packAlignment);
    glGetIntegerv(GL_PACK_ROW_LENGTH, &packRowLength);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glPixelStorei(GL_PACK_ROW_LENGTH, packRowLength);
    glPixelStorei(GL_PACK_ALIGNMENT, packAlignment);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, GLuint(packBuffer));
    unsigned nonblack = 0;
    for (unsigned i = 0; i < count * 4; i += 4)
        nonblack += bool(rgba[i] | rgba[i+1] | rgba[i+2]);
    std::free(rgba);
    return {nonblack, count};
}

static void recordDiagnosticCopy(const void *dest, Xfb &xfb, int width, int height) {
    xfb.diagnosticFrame = ++s_frameSequence;
    if (!s_diagnosticsEnabled) return;
    auto &s = s_diagnostics;
    if (!s.frames) {
        s.min_draws = s_stats.draws;
        s.frame_from = s_frameSequence;
    }
    s.frame_through = s_frameSequence;
    ++s.frames;
    s.draws += s_stats.draws;
    s.min_draws = std::min(s.min_draws, s_stats.draws);
    s.max_draws = std::max(s.max_draws, s_stats.draws);
    s.last_xfb = diagnosticGuestAddress(dest);
    if (!s.last_xfb) ++s.copies_without_destination;
    if (!s_sampleNextCopy) return;

    s_sampleNextCopy = false;
    s.sampled_frame = s_frameSequence;
    s.sampled_xfb = s.last_xfb;
    s.width = width;
    s.height = height;

    // 直前のブリットと同じ、クリア前のEFB。診断読出し後に結合を元へ戻す。
    const int ew = scaled(s_efbW), eh = scaled(EFB_H);
    const GLuint source = efbReadFbo(0, 0, ew, eh, GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    s.efb = countDiagnosticPixels(ew, eh);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, s_tmpFbo);
    s.copied_xfb = countDiagnosticPixels(width, height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, source);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_tmpFbo);
}

extern "C" void orre_sms_gx_diagnostics_bp(unsigned tev, unsigned texture, uint32_t physical, int mapped) {
    if (!s_diagnosticsEnabled) return;
    s_diagnostics.tev_writes += tev;
    if (!texture) return;
    ++s_diagnostics.texture_loads;
    s_diagnostics.texture_unmapped += !mapped;
    s_diagnostics.last_texture_physical = physical;
}

extern "C" void orre_sms_gx_diagnostics_enable(int enable) {
    s_diagnosticsEnabled = s_sampleNextCopy = !!enable;
    s_previousTextureUploads = g_statTexUploads;
    s_previousShaderCompiles = g_statShaderCompiles;
    orre_sms_gx_set_profile(0);
    s_diagnostics = {};
    s_frameSequence = 0;
    for (auto &submission : s_submissions) submission = {};
    for (auto &entry : s_xfbs) entry.second.diagnosticFrame = 0;
}

extern "C" uint64_t orre_sms_gx_displayed_frame(const void *displayed) {
    if (!displayed) return 0;
    const auto xfb = s_xfbs.find(canonicalMemoryPointer(displayed));
    return xfb == s_xfbs.end() ? 0 : xfb->second.diagnosticFrame;
}

extern "C" int orre_sms_gx_diagnostics_take(const void *displayed, OrreXdRenderSummary *summary) {
    if (!s_diagnosticsEnabled || !summary) return 0;
    *summary = s_diagnostics;
    summary->texture_uploads = g_statTexUploads - s_previousTextureUploads;
    summary->shader_compiles = g_statShaderCompiles - s_previousShaderCompiles;
    // 設定が前のフレームから維持された場合も現在有効なTEV段数と状態を確認する。
    summary->tev_stages = ((g.bp[BP_GENMODE] >> 10) & 15) + 1;
    uint32_t hash = 2166136261u;
    for (unsigned reg = BP_TEV_COLOR_ENV; reg < BP_TEV_REG + 8; ++reg)
        hash = (hash ^ g.bp[reg]) * 16777619u;
    for (unsigned reg = BP_TEV_KSEL; reg < BP_TEV_KSEL + 8; ++reg)
        hash = (hash ^ g.bp[reg]) * 16777619u;
    summary->tev_state_hash = hash;
    const auto xfb = displayed ? s_xfbs.find(canonicalMemoryPointer(displayed)) : s_xfbs.end();
    if (xfb != s_xfbs.end()) {
        summary->displayed_xfb_exists = 1;
        summary->displayed_frame = xfb->second.diagnosticFrame;
        if (!s_profileEnabled) {
            glBindFramebuffer(GL_FRAMEBUFFER, s_tmpFbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, xfb->second.tex, 0);
            summary->displayed_xfb = countDiagnosticPixels(xfb->second.w, xfb->second.h);
            glBindFramebuffer(GL_FRAMEBUFFER, s_efbFbo);
            glcInvalidate();
        }
    }
    // XFBの同期読出し自身が完了を取り込む。次の時間窓にずらさない。
    std::copy(std::begin(s_diagnostics.events), std::end(s_diagnostics.events), summary->events);
    summary->last_committed_serial = s_diagnostics.last_committed_serial;
    summary->last_completed_serial = s_diagnostics.last_completed_serial;
    summary->last_error_serial = s_diagnostics.last_error_serial;
    summary->completed_draw_from_frame = s_diagnostics.completed_draw_from_frame;
    summary->completed_draw_through_frame = s_diagnostics.completed_draw_through_frame;
    summary->completed_draws = s_diagnostics.completed_draws;
    s_previousTextureUploads = g_statTexUploads;
    s_previousShaderCompiles = g_statShaderCompiles;
    s_diagnostics = {};
    s_sampleNextCopy = !s_profileEnabled;
    return 1;
}
