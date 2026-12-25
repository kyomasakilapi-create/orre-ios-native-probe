#include "runtime_core.h"
#include "colosseum_boot_abi.h"
#include <stdio.h>

void orre_gc6e01_title_menu_requested(void) {
    const char *message = "GC6E01 タイトルメニュー0xAA 開始要求。";
    orre_gc6e01_boot_trace(message);
    orre_xd_startup_diagnostic(message);
}

void orre_gc6e01_title_menu_result(int32_t result) {
    char message[96];
    snprintf(message, sizeof message, "GC6E01 タイトルメニュー0xAA 選択処理から復帰（結果 %d）。", result);
    orre_gc6e01_boot_trace(message);
    orre_xd_startup_diagnostic(message);
}

void *windowSearchID(int32_t id);
int32_t menuGetCursor(int32_t id);

int32_t orre_gc6e01_title_cursor(const void *window) {
    const int32_t title_menu = 0xaa;
    if (!window || !orre_xd_diagnostics_enabled() || windowSearchID(title_menu) != window) return -1;
    return menuGetCursor(title_menu);
}

void orre_gc6e01_title_cursor_changed(const void *window, int32_t previous) {
    if (previous < 0) return;
    const int32_t current = orre_gc6e01_title_cursor(window);
    if (current < 0 || current == previous) return;
    char message[96];
    snprintf(message, sizeof message, "GC6E01 タイトルメニュー0xAA 選択位置 %d→%d。", previous, current);
    orre_gc6e01_boot_trace(message);
    orre_xd_startup_diagnostic(message);
}
