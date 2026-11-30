// 固定gx_render.cppの末尾へ含める。GLコンテキストを閉じる前に所有資源とキャッシュを破棄する。
namespace gx {
void rendererContextShutdown() {
    for(auto& write:s_writeBacks)write.cancelled=true;
    resolveWriteBacks(true);
    for(GLuint pbo:s_freePbos)glDeleteBuffers(1,&pbo);
    s_freePbos.clear();s_nativeCopies.clear();s_lastXfb=nullptr;
    peekReset();
    if(s_pixActive)glEndQuery(GL_SAMPLES_PASSED);
    std::vector<GLuint> queries;
    auto remember=[&](GLuint q){if(q && std::find(queries.begin(),queries.end(),q)==queries.end())queries.push_back(q);};
    remember(s_pixCur);
    for(GLuint q:s_queryPool)remember(q);
    for(const auto& q:s_pixPending)remember(q.first);
    for(int parity=0;parity<2;++parity)for(int slot=0;slot<kMetricSlots;++slot) {
        if(s_mqFetching[parity][slot])takeFetchedMetric(parity,slot);
        remember(s_mq[parity][slot]);s_mq[parity][slot]=0;s_mqUsed[parity][slot]=false;
        s_mqTris[parity][slot]=s_mqFrame[parity][slot]=s_mqResult[parity][slot]=0;
        s_mqReady[parity][slot].store(0);s_mqFetching[parity][slot]=false;
    }
    if(!queries.empty())glDeleteQueries(GLsizei(queries.size()),queries.data());
    s_queryPool.clear();s_pixPending.clear();s_pixCur=0;s_pixActive=s_pixStopped=s_pixReadSince=s_pixTaint=false;
    s_pixCurPooled=false;s_pixSamples=0;s_pixTris=s_pixClearFrame=0;s_mqSlot=-1;s_mqSlotFrame=~0u;
    for(const auto& item:s_fmtVaos)glDeleteVertexArrays(1,&item.second);
    s_fmtVaos.clear();
    for(auto& fence:s_stream.fence)if(fence){glDeleteSync(fence);fence=nullptr;}
    if(s_stream.buf) {
        glBindBuffer(GL_ARRAY_BUFFER,s_stream.buf);
        if(s_stream.persistent)glUnmapBuffer(GL_ARRAY_BUFFER);
        glBindBuffer(GL_ARRAY_BUFFER,0);glDeleteBuffers(1,&s_stream.buf);
    }
    s_stream=StreamBuffer{};
    auto vao=[](GLuint& id){if(id)glDeleteVertexArrays(1,&id);id=0;};
    auto program=[](GLuint& id){if(id)glDeleteProgram(id);id=0;};
    auto texture=[](GLuint& id){if(id)glDeleteTextures(1,&id);id=0;};
    auto framebuffer=[](GLuint& id){if(id)glDeleteFramebuffers(1,&id);id=0;};
    vao(s_vao);vao(s_copyVao);program(s_copyProg);program(s_encProg);program(s_fxaaProg);program(s_scaleProg);
    program(s_easuProg);program(s_rcasProg);program(s_nisProg);
    texture(s_encTex);texture(s_postTex);texture(s_fsrTex);texture(s_nisCoef);
    framebuffer(s_tmpFbo);framebuffer(s_encFbo);framebuffer(s_postFbo);framebuffer(s_fsrFbo);
    efbFree();s_encRows=s_postW=s_postH=s_fsrW=s_fsrH=0;
    resetBatch();free(s_bdata.data);free(s_bidx.data);s_bdata=GrowBuf<uint8_t>{};s_bidx=GrowBuf<uint32_t>{};
    s_arenaPos=0;++s_arenaGen;s_xfDirty=true;++s_contextGeneration;
    s_edgeQuads.clear();s_edgeShapes.clear();s_hudPanes.clear();s_hudPieceInHud.clear();
    s_frameNo=s_drawGen=0;forgetResolvedEfb();resetState();glcInvalidate();
}
}
extern "C" int orre_sms_renderer_context_released(void) {
    using namespace gx;
    return !s_ready && s_fmtVaos.empty() && !s_stream.buf && !s_stream.persistent && !s_bdata.data && !s_bidx.data &&
           !s_efbFbo && !s_efbColor && !s_efbDepth && !s_efbResolveFbo && !s_vao && !s_copyVao && !s_copyProg &&
           !s_tmpFbo && !s_encProg && !s_encFbo && !s_encTex && !s_postTex && !s_postFbo && !s_fsrTex && !s_fsrFbo &&
           s_xfbs.empty() && !s_lastXfb && s_nativeCopies.empty() && s_writeBacks.empty() && s_freePbos.empty() &&
           s_queryPool.empty() && s_pixPending.empty() && !s_peekFbo;
}
