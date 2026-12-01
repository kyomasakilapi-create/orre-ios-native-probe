#include "extension_overlay.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char text[ORRE_OVERLAY_TEXT_CAPACITY];
    uint64_t revision;
} OrreOverlayPanel;

static pthread_mutex_t overlay_lock = PTHREAD_MUTEX_INITIALIZER;
static OrreOverlayPanel panels[ORRE_OVERLAY_PANELS];

void GXPC_ExtOverlaySet(int panel, const char *text) {
    if (panel < 0 || panel >= ORRE_OVERLAY_PANELS) return;
    char value[ORRE_OVERLAY_TEXT_CAPACITY];
    snprintf(value, sizeof value, "%s", text ? text : "");
    pthread_mutex_lock(&overlay_lock);
    if (strcmp(panels[panel].text, value)) {
        memcpy(panels[panel].text, value, strlen(value) + 1);
        ++panels[panel].revision;
    }
    pthread_mutex_unlock(&overlay_lock);
}

int orre_renderer_overlay_read(int panel, char text[ORRE_OVERLAY_TEXT_CAPACITY], uint64_t *revision) {
    if (panel < 0 || panel >= ORRE_OVERLAY_PANELS || !text || !revision) return 0;
    pthread_mutex_lock(&overlay_lock);
    int changed = *revision != panels[panel].revision;
    if (changed) {
        memcpy(text, panels[panel].text, strlen(panels[panel].text) + 1);
        *revision = panels[panel].revision;
    }
    pthread_mutex_unlock(&overlay_lock);
    return changed;
}

void orre_renderer_overlay_clear(void) {
    pthread_mutex_lock(&overlay_lock);
    for (int panel = 0; panel < ORRE_OVERLAY_PANELS; ++panel) {
        if (!panels[panel].text[0]) continue;
        panels[panel].text[0] = '\0';
        ++panels[panel].revision;
    }
    pthread_mutex_unlock(&overlay_lock);
}
