#include "extension_overlay.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <pthread.h>
#endif
#include <stdio.h>
#include <string.h>

typedef struct {
    char text[ORRE_OVERLAY_TEXT_CAPACITY];
    uint64_t revision;
} OrreOverlayPanel;

#ifdef _WIN32
static SRWLOCK overlay_lock = SRWLOCK_INIT;
static void lock_overlay(void) { AcquireSRWLockExclusive(&overlay_lock); }
static void unlock_overlay(void) { ReleaseSRWLockExclusive(&overlay_lock); }
#else
static pthread_mutex_t overlay_lock = PTHREAD_MUTEX_INITIALIZER;
static void lock_overlay(void) { pthread_mutex_lock(&overlay_lock); }
static void unlock_overlay(void) { pthread_mutex_unlock(&overlay_lock); }
#endif
static OrreOverlayPanel panels[ORRE_OVERLAY_PANELS];

void GXPC_ExtOverlaySet(int panel, const char *text) {
    if (panel < 0 || panel >= ORRE_OVERLAY_PANELS) return;
    char value[ORRE_OVERLAY_TEXT_CAPACITY];
    snprintf(value, sizeof value, "%s", text ? text : "");
    lock_overlay();
    if (strcmp(panels[panel].text, value)) {
        memcpy(panels[panel].text, value, strlen(value) + 1);
        ++panels[panel].revision;
    }
    unlock_overlay();
}

int orre_renderer_overlay_read(int panel, char text[ORRE_OVERLAY_TEXT_CAPACITY], uint64_t *revision) {
    if (panel < 0 || panel >= ORRE_OVERLAY_PANELS || !text || !revision) return 0;
    lock_overlay();
    int changed = *revision != panels[panel].revision;
    if (changed) {
        memcpy(text, panels[panel].text, strlen(panels[panel].text) + 1);
        *revision = panels[panel].revision;
    }
    unlock_overlay();
    return changed;
}

void orre_renderer_overlay_clear(void) {
    lock_overlay();
    for (int panel = 0; panel < ORRE_OVERLAY_PANELS; ++panel) {
        if (!panels[panel].text[0]) continue;
        panels[panel].text[0] = '\0';
        ++panels[panel].revision;
    }
    unlock_overlay();
}
