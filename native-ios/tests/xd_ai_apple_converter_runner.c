/* Exercise the production converter and output counters without opening an AudioQueue. */
#include "../core/xd_ai_apple.c"
#include <inttypes.h>
#include <stdio.h>

enum { DEVICE_RATE = 48000, INPUT_FRAMES = 120 * ORRE_AI_BLOCK, BUFFER_FRAMES = 2 * INPUT_FRAMES };

uint64_t orre_host_monotonic_ns(void *context) { (void)context; return 0; }
void orre_xd_startup_checkpoint(uint32_t phase) { (void)phase; }
OrreRuntime *orre_runtime_current(void) { return NULL; }

static int check_signal(OrreAudioMetrics *result, int square) {
    static const int16_t sine[] = {0, 16970, 24000, 16970, 0, -16970, -24000, -16970};
    AppleAudio audio = {.device_rate = DEVICE_RATE, .queue_frames = BUFFER_FRAMES, .measure_output = 1};
    const AudioStreamBasicDescription output = pcm_format(DEVICE_RATE);
    const OSStatus create = prepare_converter(&audio, &output);
    if (create) {
        fprintf(stderr, "AudioConverterNew: %" PRId32 "\n", (int32_t)create);
        stop(&audio);
        return 0;
    }
    audio.staged = malloc(BUFFER_FRAMES * FRAME_BYTES);
    if (!audio.staged) {
        stop(&audio);
        return 0;
    }
    for (uint32_t at = 0; at < INPUT_FRAMES; at += ORRE_AI_BLOCK) {
        int16_t input[ORRE_AI_BLOCK * CHANNELS];
        for (uint32_t i = 0; i < ORRE_AI_BLOCK; ++i) {
            const uint32_t phase = (at + i) % 8;
            const int16_t sample = square ? (phase < 4 ? 20000 : -20000) : sine[phase];
            input[i * CHANNELS] = sample;
            input[i * CHANNELS + 1] = -sample;
        }
        const OSStatus error = convert(&audio, input, ORRE_AI_BLOCK);
        if (error) {
            fprintf(stderr, "AudioConverterFillComplexBuffer: %" PRId32 "\n", (int32_t)error);
            stop(&audio);
            return 0;
        }
    }
    int peak = 0;
    for (uint32_t i = 0; i < audio.staged_frames * CHANNELS; ++i) {
        const int value = abs(audio.staged[i]);
        if (value > peak) peak = value;
    }
    metrics(&audio, result);
    stop(&audio);
    const uint64_t expected = INPUT_FRAMES * DEVICE_RATE * (uint64_t)CHANNELS / ORRE_AI_RATE;
    return !result->output_rail_positive && !result->output_rail_negative &&
        result->output_samples <= expected && result->output_samples >= expected - 512 && peak >= 12000;
}

static int check_rails(void) {
    const int32_t simulated[] = {INT16_MAX - 1, INT16_MIN + 1, INT16_MAX + 500, INT16_MIN - 500, INT16_MAX, 0};
    int16_t staged[sizeof simulated / sizeof *simulated];
    for (size_t i = 0; i < sizeof simulated / sizeof *simulated; ++i) {
        int32_t sample = simulated[i];
        if (sample > INT16_MAX) sample = INT16_MAX;
        if (sample < INT16_MIN) sample = INT16_MIN;
        staged[i] = (int16_t)sample;
    }
    AppleAudio audio = {.device_rate = DEVICE_RATE, .queue_frames = 4, .staged = staged, .measure_output = 1};
    stage(&audio, 1);
    stage(&audio, 2);
    OrreAudioMetrics first = {0}, next = {0};
    metrics(&audio, &first);
    metrics(&audio, &next);
    return first.output_samples == 6 && first.output_rail_positive == 2 && first.output_rail_negative == 1 &&
        !next.output_samples && !next.output_rail_positive && !next.output_rail_negative;
}

int main(void) {
    OrreAudioMetrics sine = {0}, square = {0};
    const int sine_ok = check_signal(&sine, 0);
    const int square_ok = check_signal(&square, 1);
    const int rails_ok = check_rails();
    printf("{\"input_hz\":32000,\"output_hz\":48000,\"signed_rail_check\":%s,"
           "\"sine\":{\"samples\":%" PRIu64 ",\"positive\":%" PRIu64 ",\"negative\":%" PRIu64 "},"
           "\"square\":{\"samples\":%" PRIu64 ",\"positive\":%" PRIu64 ",\"negative\":%" PRIu64 "}}\n",
           rails_ok ? "true" : "false",
           sine.output_samples, sine.output_rail_positive, sine.output_rail_negative,
           square.output_samples, square.output_rail_positive, square.output_rail_negative);
    return !(sine_ok && square_ok && rails_ok);
}
