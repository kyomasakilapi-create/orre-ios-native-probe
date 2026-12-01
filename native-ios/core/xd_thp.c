#include "runtime_core.h"
#include <string.h>

int orre_rules_THPInit(void);
int32_t orre_rules_THPVideoDecode(void *, void *, void *, void *, void *);
uint32_t orre_rules_THPAudioDecode(int16_t *, unsigned char *, int32_t);

void orre_rules_thp_zero(void *workspace, uint32_t size) {
    memset(workspace, 0, size);
}

int THPInit(void) {
    return orre_rules_THPInit();
}

int32_t THPVideoDecode(void *file, void *y, void *u, void *v, void *work) {
    // 固定版のホスト用デコーダーは作業領域に64ビットのポインターを持つ。
    static _Alignas(32) unsigned char native_work[0x2000];
    return orre_rules_THPVideoDecode(file, y, u, v, work ? native_work : NULL);
}

uint32_t THPAudioDecode(void *buffer, void *frame, int32_t layout) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !buffer || !frame) return 0;
    OrreGuestWindow *window = runtime->window;
    const unsigned char *header = orre_guest_checked(window, frame, 0x50, NULL);
    if (!header) return 0;

    uint32_t right_offset = orre_read_be32(header);
    uint32_t samples = orre_read_be32(header + 4);
    if (!samples) return 0;
    // DSP ADPCMは14サンプルにつきヘッダー1バイトと圧縮データ7バイト。
    size_t tail = samples % 14;
    size_t encoded = (size_t)(samples / 14) * 8 + (tail ? 1 + (tail + 1) / 2 : 0);
    if (right_offset && right_offset < encoded) return 0;
    unsigned char *encoded_frame = orre_guest_checked(window, frame, 0x50 + right_offset + encoded, NULL);
    int16_t *pcm = orre_guest_checked(window, buffer, (size_t)samples * 4, NULL);
    if (!encoded_frame || !pcm || (uintptr_t)pcm % _Alignof(int16_t)) return 0;

    uint32_t decoded = orre_rules_THPAudioDecode(pcm, encoded_frame, layout);
    unsigned char *bytes = (unsigned char *)pcm;
    for (size_t i = 0; i < (size_t)decoded * 2; ++i) {
        uint16_t sample = (uint16_t)pcm[i];
        bytes[i * 2] = (unsigned char)(sample >> 8);
        bytes[i * 2 + 1] = (unsigned char)sample;
    }
    return decoded;
}
