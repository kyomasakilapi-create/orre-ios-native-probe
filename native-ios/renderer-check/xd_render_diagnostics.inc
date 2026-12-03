// gx_render.cpp内のファイル。ここで使う状態はGX/VIの実行権で直列化される。
static bool s_diagnosticsEnabled, s_sampleNextCopy;
static OrreXdRenderSummary s_diagnostics;
static unsigned s_previousTextureUploads;
static std::atomic<void (*)(const char *, const void *)> s_reportFatal{nullptr};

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

static void recordDiagnosticCopy(const void *dest, int width, int height) {
    if (!s_diagnosticsEnabled) return;
    auto &s = s_diagnostics;
    if (!s.frames) s.min_draws = s_stats.draws;
    ++s.frames;
    s.draws += s_stats.draws;
    s.min_draws = std::min(s.min_draws, s_stats.draws);
    s.max_draws = std::max(s.max_draws, s_stats.draws);
    s.last_xfb = diagnosticGuestAddress(dest);
    if (!s.last_xfb) ++s.copies_without_destination;
    if (!s_sampleNextCopy) return;

    s_sampleNextCopy = false;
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
    s_diagnostics = {};
}

extern "C" int orre_sms_gx_diagnostics_take(const void *displayed, OrreXdRenderSummary *summary) {
    if (!s_diagnosticsEnabled || !summary) return 0;
    *summary = s_diagnostics;
    summary->texture_uploads = g_statTexUploads - s_previousTextureUploads;
    // 設定が前のフレームから維持された場合も現在有効なTEV段数と状態を確認する。
    summary->tev_stages = ((g.bp[BP_GENMODE] >> 10) & 15) + 1;
    uint32_t hash = 2166136261u;
    for (unsigned reg = BP_TEV_COLOR_ENV; reg < BP_TEV_REG + 8; ++reg)
        hash = (hash ^ g.bp[reg]) * 16777619u;
    for (unsigned reg = BP_TEV_KSEL; reg < BP_TEV_KSEL + 8; ++reg)
        hash = (hash ^ g.bp[reg]) * 16777619u;
    summary->tev_state_hash = hash;
    const auto xfb = displayed ? s_xfbs.find(displayed) : s_xfbs.end();
    if (xfb != s_xfbs.end()) {
        summary->displayed_xfb_exists = 1;
        glBindFramebuffer(GL_FRAMEBUFFER, s_tmpFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, xfb->second.tex, 0);
        summary->displayed_xfb = countDiagnosticPixels(xfb->second.w, xfb->second.h);
        glBindFramebuffer(GL_FRAMEBUFFER, s_efbFbo);
        glcInvalidate();
    }
    s_previousTextureUploads = g_statTexUploads;
    s_diagnostics = {};
    s_sampleNextCopy = true;
    return 1;
}
