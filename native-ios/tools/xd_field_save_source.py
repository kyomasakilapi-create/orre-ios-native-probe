"""固定版のフィールド再入場と、アプリ専用の保存枠を接続する。"""


def insert(source, anchor, replacement):
    if source.count(anchor) != 1:
        raise ValueError('固定版のフィールド保存接続が一致しません: ' + anchor.splitlines()[0])
    return source.replace(anchor, replacement)


def adapt_field_manager(source):
    before = 'u32 FloorModuleList::getPushStateSize() const {'
    source = insert(source, before, '''extern "C" {
u32 orre_xd_field_ready();
void orre_xd_field_captured(const void*, u32, u32);
u32 orre_xd_field_load(void*);
u32 orre_xd_field_seed();
void orre_xd_field_status(u32);
void gamedatasaveSetStatus(void*, u32, u32);
u32 floorGetPrevFloorID();
void floorClearReturnPoint();
void floorReturnSavePoint();
void heroMoveSyncWithHero();
void pokecoloStartCountPlayTime(u8);
extern u32* __hsd_rand_seed_hold;

enum { ORRE_FIELD_INVALID = 2, ORRE_FIELD_RESTORED = 3 };

void orre_xd_field_player_boundary() {
    if (_floorManager->getFloorState() != FLOOR_STATE_5 || _floorManager->m_changing ||
        _floorManager->isFloorPushed() || floorIsContinueMode() ||
        _floorManager->m_stacks->getBottomOfStack()->getScriptModule() == 0) {
        return;
    }
    const u32 floor = _floorManager->getCurrentFloorID();
    auto* desc = (GSfloor_dd_*)floorDataBiosGetPtr(floor);
    if (!desc || floorDataBiosGetFloorKind(desc) != 1 || !orre_xd_field_ready()) return;

    const u32 saveSize = 0x27fd0;
    u8* live = (u8*)savedataGetStatus(0, 0);
    u8* hero = (u8*)savedataGetStatus(0, 2);
    u8* snapshot = (u8*)GSmemAllocClr(saveSize);
    u8* floorData = 0;
    u32 floorSize = 0;
    bool saved = false;
    if (snapshot && live && hero) {
        // The original floor serializer calls the hero module to update its restart position.
        const u32 heroSize = 0x978;
        u8 heroBefore[heroSize];
        memcpy(heroBefore, hero, heroSize);
        const u32 seed = *__hsd_rand_seed_hold;
        memcpy(snapshot, live, saveSize);
        const u8 result = _floorManager->makeSaveData(&floorData, &floorSize);
        if (result && floorData && floorSize >= 0x20 && floorSize <= 0xc800) {
            memcpy(snapshot + 0x10e80, floorData, floorSize);
            gamedatasaveSetStatus(snapshot + 0xa0, 5, floor);
            gamedatasaveSetStatus(snapshot + 0xa0, 7, floorGetPrevFloorID());
            memcpy(snapshot + 0x140, hero, heroSize);
            orre_xd_field_captured(snapshot, floor, seed);
            saved = true;
        }
        // Preserve the live hero's original restart position.
        memcpy(hero, heroBefore, heroSize);
        *__hsd_rand_seed_hold = seed;
    }
    if (floorData) GSmemFree(floorData);
    if (snapshot) GSmemFree(snapshot);
    if (!saved) orre_xd_field_captured(0, 0, 0);
}

u32 orre_xd_field_try_resume() {
    const u32 target = orre_xd_field_load(0);
    if (!target) return 0;
    auto* desc = (GSfloor_dd_*)floorDataBiosGetPtr(target);
    void* live = savedataGetStatus(0, 0);
    if (!desc || floorDataBiosGetFloorKind(desc) != 1 || !live || !orre_xd_field_load(live)) {
        orre_xd_field_status(ORRE_FIELD_INVALID);
        return 0;
    }
    heroMoveSyncWithHero();
    floorSetContinueMode(1);
    floorClearReturnPoint();
    floorReturnSavePoint();
    pokecoloStartCountPlayTime(1);
    return 1;
}
}

''' + before)
    anchor = '    floorExecFadeIn();\n}\n\nvoid FloorManager::execPostFunction'
    return insert(source, anchor, '''    floorExecFadeIn();
    if (mode == FLOOR_ENTER_MODE_3 && orre_xd_field_load(0) == stack->getFloorID()) {
        if (restored) *__hsd_rand_seed_hold = orre_xd_field_seed();
        orre_xd_field_status(restored ? ORRE_FIELD_RESTORED : ORRE_FIELD_INVALID);
    }
}

void FloorManager::execPostFunction''')


def adapt_field_player(source):
    anchor = '    f32 moved = moveLeader(heroMoveGetLeader());'
    return '''extern "C" void orre_xd_field_player_boundary();
extern "C" int winMsgCheck();
extern "C" signed char fadeCheck(bool);
''' + insert(source, anchor, '''    if (handled == 0 && !peopleCheckFlag(group, id, 0x80000000) &&
        !gimmickBoxIsGimmickMoving() && winMsgCheck() < 0 && !fadeCheck(false)) {
        orre_xd_field_player_boundary();
    }
''' + anchor)


def adapt_field_title(source):
    anchor = '    _menuTopWork.battleMode = 0;\n    do {\n        switch (state) {'
    return 'extern "C" unsigned orre_xd_field_try_resume();\n' + insert(source, anchor, '''    _menuTopWork.battleMode = 0;
    if (orre_xd_field_try_resume()) {
        cursorBiosInit();
        menuTitleBattleSelectFree();
        _menuTopWork.select = 1;
        state = 100;
    }
    do {
        switch (state) {''')


FIELD_SAVE_ADAPTERS = {
    'game_pxdvs_app_floor_floorManager': adapt_field_manager,
    'game_pxdvs_app_hero_heroMove': adapt_field_player,
    'game_menuTop': adapt_field_title,
}
