/* Diagnostic samples are copied from translated guest data at the mix boundary.
 * Retain only short neighbourhoods of detected discontinuities for the report. */
enum { PROBE_WORDS = 5, PROBE_THRESHOLD = 16384 };
enum { PROBE_LEFT, PROBE_RIGHT, PROBE_ADDRESS, PROBE_PITCH, PROBE_FLAGS };

typedef struct {
    OrreMixVoiceNote note;
    uint32_t frame[ORRE_AI_BLOCK][PROBE_WORDS];
    int32_t tail[ORRE_MIX_PROBE_RADIUS][2];
    int present, before;
} ProbeVoice;

struct OrreMixProbe {
    ProbeVoice voices[ORRE_MIX_PROBE_VOICES];
    int64_t aux[ORRE_AI_BLOCK][2];
    int64_t tail[ORRE_MIX_PROBE_STAGES][ORRE_MIX_PROBE_RADIUS][2];
    int16_t limited[ORRE_AI_BLOCK * 2];
    OrreMixJumpNote pending[ORRE_MIX_PROBE_LIMIT];
    uint64_t now, second;
    struct {
        uint64_t at;
        uint32_t vid, sound, effect, cry, move, sequence;
        unsigned playing, seen, stopped;
    } cues[128];
    uint64_t cry_at;
    uint32_t cry_sound, cue_head;
    unsigned pending_count, samples_this_second;
    int capture, have_tail;
};

static int32_t probe_signed(uint32_t bits) {
    return bits <= INT32_MAX ? (int32_t)bits : (int32_t)((int64_t)bits - INT64_C(4294967296));
}

static uint64_t probe_delta(int64_t a, int64_t b) {
    return a >= b ? (uint64_t)a - (uint64_t)b : (uint64_t)b - (uint64_t)a;
}

static AudioInterface *probe_interface(void) {
    OrreRuntime *runtime = orre_runtime_current();
    return runtime && runtime->xd_diagnostic_mode ? runtime->audio.context : NULL;
}

static void trace_fx(AudioInterface *ai, unsigned kind, uint64_t at, unsigned sound,
                     unsigned effect, unsigned detail, unsigned move, unsigned sequence) {
    if (!ai->probe || !move) return;
    const uint64_t second = at / UINT64_C(1000000000);
    if (ai->fx_trace_second != second) {
        ai->fx_trace_second = second;
        ai->fx_trace_count = 0;
    }
    if (ai->fx_trace_count++ >= 12) {
        ++ai->metrics.trace_dropped;
        return;
    }
    trace_event(&ai->metrics, (OrreAudioTraceEvent){.first_ns=at, .last_ns=at, .kind=kind,
        .value=effect, .detail=detail, .move=move, .sequence=sequence, .sound=sound});
}

static unsigned recent_move(const AudioInterface *ai, uint64_t at) {
    return ai->diagnostic_move_at && at - ai->diagnostic_move_at < UINT64_C(5000000000)
        ? ai->diagnostic_move : 0;
}

void orre_xd_audio_fx_request(uint32_t sound, uint32_t effect) {
    AudioInterface *ai = probe_interface();
    if (!ai) return;
    ai->fx_failure = ORRE_FX_UNKNOWN;
    ++ai->metrics.fx_requested;
    const uint64_t at = orre_host_monotonic_ns(NULL);
    trace_fx(ai, ORRE_AUDIO_TRACE_FX_REQUEST, at, sound, effect, 0, recent_move(ai, at), ai->diagnostic_sequence);
}

void orre_xd_audio_fx_fail(uint32_t effect, uint32_t reason) {
    (void)effect;
    AudioInterface *ai = probe_interface();
    if (ai) ai->fx_failure = reason;
}

int orre_xd_audio_fx_load_begin(void) {
    return orre_runtime_work_begin(orre_runtime_current(), ORRE_WORK_FX_LOAD);
}

void orre_xd_audio_fx_load_end(int measured) {
    if (measured) orre_runtime_work_end(orre_runtime_current(), ORRE_WORK_FX_LOAD, measured);
}

void orre_xd_mix_probe_cry(uint32_t sound) {
    AudioInterface *ai = probe_interface();
    if (!ai || !ai->probe) return;
    ai->probe->cry_sound = sound;
    ai->probe->cry_at = orre_host_monotonic_ns(NULL);
}

void orre_xd_mix_probe_cue(uint32_t vid, uint32_t sound, uint32_t effect) {
    AudioInterface *ai = probe_interface();
    if (!ai || !ai->probe) return;
    const uint64_t now = orre_host_monotonic_ns(NULL);
    const unsigned move = recent_move(ai, now);
    if (vid == UINT32_MAX) {
        ++ai->metrics.fx_failed;
        trace_fx(ai, ORRE_AUDIO_TRACE_FX_FAILED, now, sound, effect, ai->fx_failure, move, ai->diagnostic_sequence);
        return;
    }
    trace_fx(ai, ORRE_AUDIO_TRACE_FX_ALLOCATED, now, sound, effect, vid, move, ai->diagnostic_sequence);
    OrreMixProbe *p = ai->probe;
    const unsigned i = p->cue_head++ % 128;
    p->cues[i].move = move;
    p->cues[i].sequence = ai->diagnostic_sequence;
    p->cues[i].playing = p->cues[i].seen = p->cues[i].stopped = 0;
    p->cues[i].at = now;
    p->cues[i].vid = vid;
    p->cues[i].sound = sound;
    p->cues[i].effect = effect;
    p->cues[i].cry = sound == p->cry_sound && p->cry_at && now - p->cry_at < UINT64_C(50000000);
    if (p->cues[i].cry) p->cry_at = 0;
}

int orre_xd_mix_probe_begin(void) {
    AudioInterface *ai = probe_interface();
    OrreMixProbe *p = ai ? ai->probe : NULL;
    if (!p) return 0;
    if (orre_xd_resume_fast_active()) {
        p->have_tail = 0;
        for (unsigned slot = 0; slot < ORRE_MIX_PROBE_VOICES; ++slot) p->voices[slot].present = 0;
        return 0;
    }
    p->capture = 1;
    p->now = orre_host_monotonic_ns(NULL);
    const uint64_t second = p->now / UINT64_C(1000000000);
    if (second != p->second) {
        p->second = second;
        p->samples_this_second = 0;
    }
    memset(p->aux, 0, sizeof p->aux);
    for (unsigned i = 0; i < 128; ++i) p->cues[i].seen = 0;
    for (unsigned i = 0; i < ORRE_MIX_PROBE_VOICES; ++i) {
        p->voices[i].before = p->voices[i].present;
        p->voices[i].present = 0;
    }
    return 1;
}

void orre_xd_mix_probe_voice(uint32_t slot, uint32_t voice, uint32_t sample, uint32_t format,
                             uint32_t kind, uint32_t end, uint32_t vid, const void *frames) {
    AudioInterface *ai = probe_interface();
    OrreMixProbe *p = ai ? ai->probe : NULL;
    if (!p || !p->capture || slot >= ORRE_MIX_PROBE_VOICES) return;
    ProbeVoice *v = &p->voices[slot];
    const unsigned char *bytes = orre_guest_checked(ai->runtime->window, frames, sizeof v->frame, NULL);
    if (!bytes) return;
    const int continued = v->before && v->note.voice == voice && v->note.sample == sample;
    const uint32_t age = continued ? v->note.since_start + ORRE_AI_BLOCK : 0;
    const uint32_t change = continued ? 0 : v->before ? ORRE_MIX_STEAL : ORRE_MIX_FIRST;
    const uint32_t sound = continued ? v->note.sound : UINT32_MAX;
    const uint32_t effect = continued ? v->note.effect : UINT32_MAX;
    if (continued) kind = v->note.kind;
    v->note = (OrreMixVoiceNote){.slot=slot, .voice=voice, .sample=sample, .format=format, .kind=kind,
                               .to_end=end, .since_start=age, .flags=change, .sound=sound, .effect=effect};
    if ((kind == 2 || kind == 3) && vid != UINT32_MAX)
        for (unsigned offset = 1; offset <= 128 && offset <= p->cue_head; ++offset) {
            const unsigned i = (p->cue_head - offset) % 128;
            if (p->cues[i].vid != vid) continue;
            v->note.sound = p->cues[i].sound;
            v->note.effect = p->cues[i].effect;
            if (p->cues[i].cry) v->note.kind = 3;
            if (p->cues[i].move && !p->cues[i].stopped) {
                for (unsigned frame = 0; frame < ORRE_AI_BLOCK; ++frame) {
                    const unsigned char *row = bytes + (frame * PROBE_WORDS + PROBE_FLAGS) * 4;
                    if (!(orre_read_be32(row) & ORRE_MIX_PLAYING)) continue;
                    p->cues[i].seen = 1;
                    if (!p->cues[i].playing) {
                        p->cues[i].playing = 1;
                        ++ai->metrics.fx_played;
                        trace_fx(ai, ORRE_AUDIO_TRACE_FX_PLAY, p->now, p->cues[i].sound, p->cues[i].effect,
                            vid, p->cues[i].move, p->cues[i].sequence);
                    }
                    break;
                }
            }
            break;
        }
    v->present = 1;
    for (unsigned i = 0; i < ORRE_AI_BLOCK; ++i)
        for (unsigned word = 0; word < PROBE_WORDS; ++word)
            v->frame[i][word] = orre_read_be32(bytes + (i * PROBE_WORDS + word) * 4);
}

void orre_xd_mix_probe_aux(const void *bus) {
    AudioInterface *ai = probe_interface();
    OrreMixProbe *p = ai ? ai->probe : NULL;
    if (!p || !p->capture) return;
    const unsigned char *bytes = orre_guest_checked(ai->runtime->window, bus, ORRE_AI_BLOCK * 8, NULL);
    if (!bytes) return;
    for (unsigned i = 0; i < ORRE_AI_BLOCK; ++i) {
        p->aux[i][0] += probe_signed(orre_read_be32(bytes + i * 4));
        p->aux[i][1] += probe_signed(orre_read_be32(bytes + (ORRE_AI_BLOCK + i) * 4));
    }
}

static int64_t probe_value(const OrreMixProbe *p, const int64_t *raw, unsigned stage,
                           unsigned source, int frame, unsigned channel) {
    if (stage == ORRE_MIX_VOICE && source < ORRE_MIX_PROBE_VOICES) {
        const ProbeVoice *v = &p->voices[source];
        if (frame < 0) return v->before ? v->tail[ORRE_MIX_PROBE_RADIUS + frame][channel] : 0;
        return v->present ? probe_signed(v->frame[frame][channel]) : 0;
    }
    if (frame < 0) return p->tail[stage][ORRE_MIX_PROBE_RADIUS + frame][channel];
    switch (stage) {
    case ORRE_MIX_VOICE: return raw[2 * frame + channel] - p->aux[frame][channel];
    case ORRE_MIX_AUX: return p->aux[frame][channel];
    case ORRE_MIX_SUM: return raw[2 * frame + channel];
    default: return p->limited[2 * frame + channel];
    }
}

static void probe_sample(OrreMixJumpNote *note, const OrreMixProbe *p, const int64_t *raw, unsigned i,
                         int frame, int next_block) {
    if (frame >= ORRE_AI_BLOCK || (frame < 0 && !p->have_tail)) return;
    note->valid |= 1u << i;
    for (unsigned stage = 0; stage < ORRE_MIX_PROBE_STAGES; ++stage) {
        unsigned slot = note->source_slot;
        if (next_block && slot < ORRE_MIX_PROBE_VOICES &&
            (p->voices[slot].note.flags & (ORRE_MIX_FIRST | ORRE_MIX_STEAL))) {
            if (stage == ORRE_MIX_VOICE) { note->points[stage][i] = 0; continue; }
        }
        note->points[stage][i] = probe_value(p, raw, stage, slot, frame, note->channel);
    }
}

static void publish_mix_jump(AudioInterface *ai, const OrreMixJumpNote *note) {
    OrreAudioMetrics *m = &ai->metrics;
    if (m->mix_jump_count == ORRE_MIX_PROBE_LIMIT) ++m->mix_jump_omitted;
    else m->mix_jumps[m->mix_jump_count++] = *note;
}

static void finish_mix_probe(AudioInterface *ai, const int64_t *raw) {
    OrreMixProbe *p = ai->probe;
    for (unsigned i = 0; i < p->pending_count; ++i) {
        OrreMixJumpNote *note = &p->pending[i];
        for (unsigned point = 0; point < ORRE_MIX_PROBE_POINTS; ++point) {
            const int frame = (int)note->frame_offset + (int)point - ORRE_MIX_PROBE_RADIUS;
            if (frame >= ORRE_AI_BLOCK) probe_sample(note, p, raw, point, frame - ORRE_AI_BLOCK, 1);
        }
        publish_mix_jump(ai, note);
    }
    p->pending_count = 0;
    for (unsigned frame = p->have_tail ? 0 : 1; frame < ORRE_AI_BLOCK; ++frame) {
        for (unsigned ch = 0; ch < 2; ++ch) {
            const int previous = (int)frame - 1;
            const int64_t before = probe_value(p, raw, ORRE_MIX_SUM, ORRE_MIX_PROBE_VOICES, previous, ch);
            const int64_t after = raw[2 * frame + ch];
            const int is_sum = probe_delta(after, before) >= PROBE_THRESHOLD;
            const int limited = probe_delta(p->limited[2 * frame + ch],
                probe_value(p, raw, ORRE_MIX_LIMITED, ORRE_MIX_PROBE_VOICES, previous, ch)) >= PROBE_THRESHOLD;
            if (!is_sum && !limited) continue;
            if (p->samples_this_second >= ORRE_MIX_PROBE_LIMIT) {
                ++ai->metrics.mix_jump_omitted;
                break;
            }
            ++p->samples_this_second;
            OrreMixJumpNote *note = &p->pending[p->pending_count++];
            *note = (OrreMixJumpNote){.time_ns=p->now, .frame_offset=frame, .channel=ch,
                                    .source_slot=ORRE_MIX_PROBE_VOICES,
                                    .stage=is_sum ? ORRE_MIX_SUM : ORRE_MIX_LIMITED};
            if (ai->diagnostic_move_at && p->now - ai->diagnostic_move_at < UINT64_C(3000000000))
                note->move = ai->diagnostic_move;
            uint64_t strongest = PROBE_THRESHOLD - 1;
            for (unsigned slot = 0; slot < ORRE_MIX_PROBE_VOICES; ++slot) {
                const ProbeVoice *v = &p->voices[slot];
                if (!v->present && (frame || !v->before)) continue;
                OrreMixVoiceNote *meta = &note->voices[note->count++];
                *meta = v->note;
                if (v->present) {
                    const uint32_t *entry = v->frame[frame];
                    meta->aram = entry[PROBE_ADDRESS];
                    meta->pitch = entry[PROBE_PITCH];
                    meta->since_start += frame;
                    uint32_t left = meta->to_end >= meta->aram ? meta->to_end - meta->aram : 0;
                    if (meta->format == 0) left = left / 16 * 14 + left % 16; // estimate near ADPCM headers
                    const uint64_t samples = meta->pitch ? ((uint64_t)left << 16) / meta->pitch : UINT32_MAX;
                    meta->to_end = samples > UINT32_MAX ? UINT32_MAX : (uint32_t)samples;
                    for (int at = (int)frame - ORRE_MIX_PROBE_RADIUS; at <= (int)frame + ORRE_MIX_PROBE_RADIUS; ++at)
                        if (at >= 0 && at < ORRE_AI_BLOCK) meta->flags |= v->frame[at][PROBE_FLAGS];
                } else {
                    meta->since_start += ORRE_AI_BLOCK;
                    meta->to_end = 0;
                    meta->flags |= ORRE_MIX_END;
                }
                const int64_t x = probe_value(p, raw, ORRE_MIX_VOICE, slot, previous, ch);
                const int64_t y = probe_value(p, raw, ORRE_MIX_VOICE, slot, frame, ch);
                if (is_sum && (y > x) == (after > before) && probe_delta(y, x) > strongest) {
                    strongest = probe_delta(y, x);
                    note->source_slot = slot;
                    note->stage = ORRE_MIX_VOICE;
                }
            }
            const int64_t aux_before = probe_value(p, raw, ORRE_MIX_AUX, ORRE_MIX_PROBE_VOICES, previous, ch);
            const int64_t aux_after = p->aux[frame][ch];
            if (is_sum && note->stage == ORRE_MIX_SUM && (aux_after > aux_before) == (after > before) &&
                probe_delta(aux_after, aux_before) >= PROBE_THRESHOLD)
                note->stage = ORRE_MIX_AUX;
            for (unsigned i = 0; i < ORRE_MIX_PROBE_POINTS; ++i)
                probe_sample(note, p, raw, i, (int)frame + (int)i - ORRE_MIX_PROBE_RADIUS, 0);
            if (frame + ORRE_MIX_PROBE_RADIUS < ORRE_AI_BLOCK) {
                publish_mix_jump(ai, note);
                --p->pending_count;
            }
            break;
        }
    }
    for (unsigned i = 0; i < ORRE_MIX_PROBE_RADIUS; ++i) {
        const unsigned frame = ORRE_AI_BLOCK - ORRE_MIX_PROBE_RADIUS + i;
        for (unsigned ch = 0; ch < 2; ++ch) {
            for (unsigned stage = 0; stage < ORRE_MIX_PROBE_STAGES; ++stage)
                p->tail[stage][i][ch] = probe_value(p, raw, stage, ORRE_MIX_PROBE_VOICES, frame, ch);
            for (unsigned slot = 0; slot < ORRE_MIX_PROBE_VOICES; ++slot)
                if (p->voices[slot].present)
                    p->voices[slot].tail[i][ch] = probe_signed(p->voices[slot].frame[frame][ch]);
        }
    }
    for (unsigned slot = 0; slot < ORRE_MIX_PROBE_VOICES; ++slot) {
        ProbeVoice *voice = &p->voices[slot];
        if (!voice->present) continue;
        for (unsigned frame = ORRE_AI_BLOCK; frame > 0; --frame) {
            const uint32_t *entry = voice->frame[frame - 1];
            if (!(entry[PROBE_FLAGS] & ORRE_MIX_PLAYING)) continue;
            voice->note.aram = entry[PROBE_ADDRESS];
            voice->note.pitch = entry[PROBE_PITCH];
            voice->note.flags |= entry[PROBE_FLAGS] & ORRE_MIX_LOOPING;
            break;
        }
    }
    for (unsigned i = 0; i < 128; ++i) {
        if (!p->cues[i].playing || p->cues[i].stopped || p->cues[i].seen) continue;
        p->cues[i].stopped = 1;
        ++ai->metrics.fx_stopped;
        trace_fx(ai, ORRE_AUDIO_TRACE_FX_STOP, p->now, p->cues[i].sound, p->cues[i].effect,
            p->cues[i].vid, p->cues[i].move, p->cues[i].sequence);
    }
    p->capture = 0;
    p->have_tail = 1;
}
