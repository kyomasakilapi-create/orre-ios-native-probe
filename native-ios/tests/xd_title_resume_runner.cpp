extern "C" {
#include "runtime_core.h"
}
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <vector>

using s32 = int32_t;
using u32 = uint32_t;
using u8 = uint8_t;
using f32 = float;
struct WinWorkLayout { u32 menuID; u8 pad_a4; u8 done; };
using tagWINDOW_WORK = WinWorkLayout;
struct Gamedata {};
struct KeyInfo { unsigned trg, buttons; };

static OrreRuntime runtime;
static uint8_t live[ORRE_XD_FIELD_SAVE_BYTES], slot[ORRE_XD_FIELD_SAVE_BYTES];
static OrreXdFieldState saved;
static bool pending, cancelDuringTitle;
static std::vector<unsigned> phases;
static unsigned frame, frameEnd, titleEffects, cardReads, userPresses, copies, verifications;
static s32 _menuTitleStatus, _menuTitleStartStatus, _menuTitleType, _menuTitleSeCount, _menuTitleSkipFlag;
static s32 _warningSeq;
static f32 _menuTitleTimer, _menuTitleSeFrame, _menuTitleAutoDemoCount;
static KeyInfo keys;

extern "C" OrreRuntime *orre_runtime_current() { return &runtime; }
extern "C" void *orre_guest_checked(OrreGuestWindow *, const void *data, size_t bytes, uint32_t *) {
    assert(data == live && bytes == sizeof live);
    return live;
}
extern "C" void orre_xd_startup_diagnostic(const char *message) { assert(message && *message); }

static uint32_t load(void *, void *data) {
    if (!pending) return 0;
    if (data) {
        assert(cardReads == 1 && live[0x140] == 0x36);
        ++copies;
        std::memcpy(data, slot, sizeof slot);
    }
    return saved.floor;
}
static void observeCapture(void *, const void *, const OrreXdFieldState *value) { saved = *value; }
static void verify(void *, const OrreXdFieldState *value) {
    assert(orre_xd_field_differences(&saved, value) == 0);
    ++verifications;
}
static void progress(void *, uint32_t value) { phases.push_back(value); }
static const OrreXdFieldSave save = {nullptr, nullptr, observeCapture, load, nullptr, nullptr, verify, progress};

static void menuDataBiosGetPtr(u32) {}
static KeyInfo *windowGetKeyInfo() { return &keys; }
static void _menuTitleSetSE(u32) { ++titleEffects; }
static void dbgMenuSetEnable(u32) {}
static int fadeCheck(int) { return frame == 0; }
static void menuTitlePlayBGM() {}
static void menuTitlePlayBGMWait(u32) {}
static void fn_800A39E4() {}
static void FlashSystemSetLoopFlag(u32, int) {}
static u32 FlashSystemGetFrameFromLabel(u32, const char *label) {
    if (!std::strcmp(label, "end")) return 3;
    if (!std::strcmp(label, "window")) return 4;
    if (!std::strcmp(label, "menu_play")) return 5;
    if (!std::strcmp(label, "menu_end")) return 7;
    return 0;
}
static void FlashSystemSetPlayFrameLabel(u32 resource, const char *, const char *end) {
    frameEnd = FlashSystemGetFrameFromLabel(resource, end);
}
static void FlashSystemSetNowFrameLabel(u32 resource, const char *label) {
    frame = FlashSystemGetFrameFromLabel(resource, label);
}
static u32 FlashSystemGetNowFrame(u32) { return frame; }
static void GSthreadSwitch() { if (frame < frameEnd) ++frame; }
static f32 timeGetLastFrameSec() { return 0.25f; }
static int windowGetActiveID() { return 0; }
static void menuTitleButton(void *);
static int menuOpenCustom(int id, int, int, int, int, int) {
    assert(id == 0x11 && frameEnd == 3);
    WinWorkLayout window = {0x11, 0, 0};
    for (;;) {
        if (cancelDuringTitle && frame == 1) pending = false;
        if (frame == 3 && !pending) {
            ++userPresses;
            keys.trg = 0x10;
        }
        menuTitleButton(&window);
        keys.trg = 0;
        if (window.pad_a4) return 0;
        assert(frame < frameEnd);
        GSthreadSwitch();
    }
}
static int pokecoloGetRomVersion() { return 0; }
static int memcardTaskCall(int, int, int) {
    assert(frame == 4);
    ++cardReads;
    live[0x140] = 0x36;
    return 3;
}
static void savedataCreate(int, int) { assert(false); }
static int gamedatasaveGetStatus(Gamedata *, u32) { return 0; }
static void menuTopSetInitCursor(int) {}
static void menuTitleCloseSelectAnime() { assert(false); }
static int menuTop() {
    assert(frame == 7 && cardReads == 1);
    if (orre_xd_field_phase(ORRE_FIELD_MENU) == ORRE_FIELD_MENU) {
        assert(orre_xd_field_load(live) == saved.floor);
        assert(live[0x140] == 0x44);
        assert(orre_xd_field_phase(ORRE_FIELD_ENTRY) == ORRE_FIELD_ENTRY);
        orre_xd_field_observe(nullptr, live, saved.floor, saved.seed, saved.party,
                              saved.x, saved.y, saved.z, saved.yaw);
    } else {
        assert(orre_xd_field_load(live) == 0 && live[0x140] == 0x36);
    }
    _menuTitleStatus = 0x3e8;
    return 0;
}

#include "title.inc"

static void run(bool restore, bool cancel, std::initializer_list<unsigned> expected) {
    runtime = {};
    runtime.xd_field_save = &save;
    std::memcpy(live, slot, sizeof live);
    orre_xd_field_observe(live, live, 141, 7, 0x456, 12.25f, 3.0f, -5.5f, 0.5f);
    pending = restore;
    cancelDuringTitle = cancel;
    phases.clear();
    frame = frameEnd = titleEffects = cardReads = userPresses = copies = verifications = 0;
    WinWorkLayout warning = {};
    _warningSeq = 1;
    menuNintendoWarningButton(&warning);
    assert(!warning.done);
    _warningSeq = 2;
    menuNintendoWarningButton(&warning);
    assert(warning.done == restore);
    if (!restore) {
        keys.buttons = 0x10;
        menuNintendoWarningButton(&warning);
        assert(warning.done);
        keys = {};
    }
    menuTitle();
    assert(phases == std::vector<unsigned>(expected));
    const bool restored = restore && !cancel;
    assert(titleEffects == 1 && cardReads == 1 && userPresses == !restored &&
           copies == restored && verifications == restored);
}

int main() {
    slot[0x140] = 0x44;
    slot[0x140 + 0x8e7] = 10;
    run(true, false, {ORRE_FIELD_TITLE, ORRE_FIELD_CARD, ORRE_FIELD_MENU, ORRE_FIELD_HANDOFF, ORRE_FIELD_ENTRY});
    run(true, true, {ORRE_FIELD_TITLE});
    run(false, false, {});
}
