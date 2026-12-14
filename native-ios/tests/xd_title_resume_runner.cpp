extern "C" {
#include "runtime_core.h"
}
#include <cassert>
#include <cstring>
#include <initializer_list>
#include <vector>

using s32 = int32_t;
using u32 = uint32_t;
using u16 = uint16_t;
using u8 = uint8_t;
using f32 = float;
struct WinWorkLayout { u32 menuID; u8 pad_a4; u8 done; };
using tagWINDOW_WORK = WinWorkLayout;
struct Gamedata {};
struct KeyInfo { unsigned trg, buttons; };
struct MenuWindow {
    int id, close, back;
    struct { struct { int base, offset; } p; } cursor;
};
enum class Run { automatic, drop, lateData, manualData, manualAnimation, manualCard, ordinary };

static OrreRuntime runtime;
static OrreXdResumeAuto automatic;
static uint8_t live[ORRE_XD_FIELD_SAVE_BYTES], slot[ORRE_XD_FIELD_SAVE_BYTES];
static OrreXdFieldState saved;
static Run mode;
static bool pending;
static uint64_t now;
static constexpr uint64_t ms = UINT64_C(1000000);
static std::vector<unsigned> phases, stages, presses, accepts;
static unsigned frame, frameEnd, titleEffects, cardReads, userPresses, copies, verifications, cardReturns, timeouts;
static s32 _menuTitleStatus, _menuTitleStartStatus, _menuTitleType, _menuTitleSeCount, _menuTitleSkipFlag;
static s32 _warningSeq;
static f32 _menuTitleTimer, _menuTitleSeFrame, _menuTitleAutoDemoCount;
static KeyInfo keys;

extern "C" int orre_xd_resume_fast_active() { return mode == Run::automatic && pending && !automatic.manual; }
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
static void status(void *, uint32_t value) {
    assert(value == ORRE_FIELD_NEW_GAME && pending);
    pending = false;
}
static void progress(void *, uint32_t value) { phases.push_back(value); }
static uint32_t schedule(void *, uint32_t event, uint32_t stage) {
    if (!pending) return 0;
    const auto result = orre_xd_resume_auto_event(&automatic, event, stage, now);
    if (result && event == ORRE_RESUME_PROGRESS) stages.push_back(stage);
    if (result && event == ORRE_RESUME_PRESS_A) {
        presses.push_back(stage);
        // Simulate losing the first A edge before the title menu consumes it.
        if (mode == Run::drop && stage == ORRE_RESUME_MENU && result == 1) return 0;
    }
    if (result && event == ORRE_RESUME_ACCEPT_A) accepts.push_back(stage);
    return result;
}
static const OrreXdFieldSave save = {nullptr, nullptr, observeCapture, load, nullptr, status, verify, progress, schedule};

static void tick(uint64_t delta = 250 * ms) {
    now += delta;
    if (pending && orre_xd_resume_auto_expire(&automatic, now)) {
        assert(now - automatic.advanced_ns == 15000 * ms);
        assert(pending && !copies);
        ++timeouts;
    }
}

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
static void GSthreadSwitch() {
    tick();
    if (mode == Run::manualAnimation && frame == 5 && frameEnd == 7) return;
    if (frame < frameEnd) ++frame;
}
static f32 timeGetLastFrameSec() { return 0.25f; }
static int windowGetActiveID() { return 0; }
static void menuTitleButton(void *);
static int menuOpenCustom(int id, int, int, int, int, int) {
    assert(id == 0x11 && frameEnd == 3);
    WinWorkLayout window = {0x11, 0, 0};
    for (;;) {
        if (frame == 1) keys.trg = 0x10;
        if (frame == 3 && !pending) {
            ++userPresses;
            keys.trg = 0x10;
        }
        menuTitleButton(&window);
        keys.trg = 0;
        if (window.pad_a4) {
            assert(frame == 3);
            return 0;
        }
        assert(frame < frameEnd);
        GSthreadSwitch();
    }
}
static int pokecoloGetRomVersion() { return 0; }
struct MSG_TASK_WORK { int active, csrA, csrB, layer; const uint8_t *ip; };
static MSG_TASK_WORK message;
static void *_TargetLayer;
static int pauseIsPause() { return 0; }
static void *GSgfxLayerFindByID(int) { return &message; }
static MSG_TASK_WORK *msgFindTask(int) { return &message; }
static int _msgMainSub(MSG_TASK_WORK *t, int, unsigned key, bool) {
    if (key & 0x10) {
        assert(t->csrA || t->csrB || (t->ip && t->ip[2] == 2));
        t->active = 2;
    }
    return 0;
}
static int GSmsgMain(int layer, int key, unsigned a, bool b);
static int memcardTaskCall(int, int, int) {
    assert(frame == 4);
    if (pending) assert(automatic.stage == ORRE_RESUME_CARD);
    ++cardReads;
    live[0x140] = 0x36;
    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_CARD_ACK);
    if (mode == Run::manualCard) automatic.manual = 1;
    message = {1, 0, 0, 0, nullptr};
    const auto before = presses.size();
    GSmsgMain(0, 0x81, 0, false);
    assert(presses.size() == before && message.active == 1);
    message.csrA = 1;
    GSmsgMain(0, 0x82, 0, false);
    GSmsgMain(0, 0x81, 0, true);
    assert(presses.size() == before && message.active == 1);
    const uint8_t endWait[] = {0xff, 0xff, 2, 0, 0};
    message.csrA = 0;
    message.ip = endWait;
    const bool human = !pending || automatic.manual;
    GSmsgMain(0, 0x81, human ? 0x10 : 0, false);
    assert(message.active == 2 && pending == (mode != Run::ordinary));
    orre_xd_field_resume_auto(ORRE_RESUME_ACCEPT_A, ORRE_RESUME_CARD_ACK);
    tick();
    return 3;
}
static void savedataCreate(int, int) { assert(false); }
static int gamedatasaveGetStatus(Gamedata *, u32) {
    if (pending && !automatic.manual) assert(automatic.stage == ORRE_RESUME_CARD_RETURN);
    ++cardReturns;
    return 0;
}
static void menuTopSetInitCursor(int) {}
static void menuTitleCloseSelectAnime() { assert(false); }
static short menuTitleGetSelect(int cursor) { return cursor; }
static void menuButtonNormal(MenuWindow *);
static int _menuTopLoadCheck();

static void select(MenuWindow &window) {
    const uint64_t begin = now;
    do {
        if (!pending || automatic.manual) {
            ++userPresses;
            keys.trg = 0x10;
        }
        menuButtonNormal(&window);
        keys.trg = 0;
        if (window.close) return;
        assert(now - begin < 16000 * ms);
        tick();
    } while (true);
}
static int menuTop() {
    assert(frame == 7 && cardReads == 1 && cardReturns == 1 && copies == 0);
    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_MENU);
    MenuWindow top = {0x116, 0, 0, {{0, 0}}};
    const auto priorCount = presses.size();
    menuButtonNormal(&top); // The cursor is on New Game, so it must not receive A.
    assert(!top.close && presses.size() == priorCount);
    top.cursor.p.offset = 1;
    const auto menuStart = now;
    select(top);
    if (mode == Run::drop) assert(now - menuStart == 750 * ms);
    orre_xd_field_phase(ORRE_FIELD_MENU);
    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_DATA_PREPARE);
    tick();
    assert(_menuTopLoadCheck() == 100);
    if (pending) {
        assert(live[0x140] == 0x44 && copies == 1);
        assert(orre_xd_field_phase(ORRE_FIELD_ENTRY) == ORRE_FIELD_ENTRY);
        orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_MOVEMENT);
        orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_VERIFY);
        orre_xd_field_observe(nullptr, live, saved.floor, saved.seed, saved.party,
                              saved.x, saved.y, saved.z, saved.yaw);
    } else {
        assert(orre_xd_field_load(live) == 0 && live[0x140] == 0x36);
    }
    _menuTitleStatus = 0x3e8;
    return 0;
}
static int pokecoloGetPlayTimeValue() { return 0; }
static int darkPokemonGetReliveNum() { return 0; }
static int darkPokemonGetSnatchSuccessNum() { return 0; }
static void msgctrlSetValue(int, int) {}
static void menuOpen(int, int) {}
static void winMsgOpen(int, int, int, int) {}
static void winMsgClose(int) {}
static void _menuTopExitPokemon() {}
static void _menuTopClose(int) {}
static void fn_800A3A1C() {}
static void heroMoveSyncWithHero() { assert(!pending); }
static void floorSetContinueMode(int) { assert(!pending); }
static void floorClearReturnPoint() { assert(!pending); }
static void floorReturnSavePoint() { assert(!pending); }
static void pokecoloStartCountPlayTime(int) {}
static unsigned orre_xd_field_try_resume() { return orre_xd_field_load(live) != 0; }
static int menuSubOpenYesNo(int, int, int, int initial) {
    assert(initial == (pending && !automatic.manual ? 0 : 1));
    if (mode == Run::lateData || mode == Run::manualData) {
        const size_t priorCount = presses.size();
        const unsigned frames = mode == Run::manualData ? 60 : 48;
        for (unsigned i = 0; i < frames; ++i) tick();
        assert(presses.size() == priorCount);
        assert(automatic.manual == (mode == Run::manualData));
    }
    MenuWindow confirm = {0x35, 0, 0, {{0, 1}}};
    menuButtonNormal(&confirm); // A would confirm No while the cursor is here.
    assert(!confirm.close && !copies);
    confirm.cursor.p.offset = 0;
    select(confirm);
    return 0;
}

#include "title.inc"

static void run(Run runMode, std::initializer_list<unsigned> expectedPhases,
                std::initializer_list<unsigned> expectedPresses,
                std::initializer_list<unsigned> expectedAccepts) {
    mode = runMode;
    runtime = {};
    runtime.xd_field_save = &save;
    automatic = {};
    now = 0;
    std::memcpy(live, slot, sizeof live);
    orre_xd_field_observe(live, live, 141, 7, 0x456, 12.25f, 3.0f, -5.5f, 0.5f);
    pending = mode != Run::ordinary;
    phases.clear();
    stages.clear();
    presses.clear();
    accepts.clear();
    frame = frameEnd = titleEffects = cardReads = cardReturns = userPresses = copies = verifications = timeouts = 0;
    WinWorkLayout warning = {};
    _warningSeq = 1;
    menuNintendoWarningButton(&warning);
    assert(!warning.done && presses.empty());
    _warningSeq = 2;
    menuNintendoWarningButton(&warning);
    assert(warning.done == pending);
    if (!pending) {
        keys.buttons = 0x10;
        menuNintendoWarningButton(&warning);
        assert(warning.done);
        keys = {};
    }
    menuTitle();
    assert(phases == std::vector<unsigned>(expectedPhases));
    assert(presses == std::vector<unsigned>(expectedPresses));
    assert(accepts == std::vector<unsigned>(expectedAccepts));
    const bool restored = mode != Run::ordinary;
    const bool fallback = mode == Run::manualData || mode == Run::manualAnimation;
    assert(titleEffects == 1 && cardReads == 1 && copies == restored && verifications == restored);
    assert(timeouts == fallback && (userPresses > 0) == (fallback || !restored || mode == Run::manualCard));
    if (fallback) assert(automatic.stage == (mode == Run::manualData ? ORRE_RESUME_DATA : ORRE_RESUME_MENU_ANIMATION));
}

int main() {
    slot[0x140] = 0x44;
    slot[0x140 + 0x8e7] = 10;
    const std::initializer_list<unsigned> phases = {ORRE_FIELD_TITLE, ORRE_FIELD_CARD, ORRE_FIELD_MENU,
        ORRE_FIELD_HANDOFF, ORRE_FIELD_ENTRY};
    const std::initializer_list<unsigned> inputs = {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE,
        ORRE_RESUME_CARD_ACK, ORRE_RESUME_MENU, ORRE_RESUME_DATA};
    run(Run::automatic, phases, inputs, inputs);
    run(Run::drop, phases, {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE, ORRE_RESUME_CARD_ACK, ORRE_RESUME_MENU, ORRE_RESUME_MENU, ORRE_RESUME_DATA}, inputs);
    run(Run::lateData, phases, inputs, inputs);
    run(Run::manualData, phases, {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE, ORRE_RESUME_CARD_ACK, ORRE_RESUME_MENU},
                                {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE, ORRE_RESUME_CARD_ACK, ORRE_RESUME_MENU});
    run(Run::manualAnimation, phases, {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE, ORRE_RESUME_CARD_ACK},
        {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE, ORRE_RESUME_CARD_ACK});
    run(Run::manualCard, phases, {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE}, {ORRE_RESUME_WARNING, ORRE_RESUME_TITLE});
    run(Run::ordinary, {}, {}, {});
    pending = true;
    runtime.xd_field_phase = ORRE_FIELD_MENU;
    orre_xd_field_new_game();
    assert(!pending && !runtime.xd_field_phase);
    orre_xd_field_new_game();

    OrreXdResumeAuto retry{};
    assert(orre_xd_resume_auto_event(&retry, ORRE_RESUME_PROGRESS, ORRE_RESUME_MENU, 0));
    for (unsigned i = 0; i < 4; ++i)
        assert(orre_xd_resume_auto_event(&retry, ORRE_RESUME_PRESS_A, ORRE_RESUME_MENU, i * 750 * ms) == i + 1);
    assert(!orre_xd_resume_auto_event(&retry, ORRE_RESUME_PRESS_A, ORRE_RESUME_MENU, 3000 * ms));
    assert(!orre_xd_resume_auto_expire(&retry, 14999 * ms));
    assert(orre_xd_resume_auto_expire(&retry, 15000 * ms));
    assert(!orre_xd_resume_auto_event(&retry, ORRE_RESUME_PRESS_A, ORRE_RESUME_MENU, 15000 * ms));
}
