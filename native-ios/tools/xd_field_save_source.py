"""固定版のフィールド再入場と、アプリ専用の保存枠を接続する。"""


def insert(source, anchor, replacement):
    if source.count(anchor) != 1:
        raise ValueError('固定版のフィールド保存接続が一致しません: ' + anchor.splitlines()[0])
    return source.replace(anchor, replacement)


def adapt_field_manager(source):
    before = 'u32 FloorModuleList::getPushStateSize() const {'
    source = insert(source, before, '''extern "C" {
u32 orre_xd_field_ready();
void orre_xd_field_observe(const void*, const void*, u32, u32, u32, f32, f32, f32, f32);
void orre_xd_field_sample(const void*, const void*, u32, u32);
u32 orre_xd_field_phase(u32);
void orre_xd_field_entry_pose(u32, u32);
u32 orre_xd_field_load(void*);
void orre_xd_field_status(u32);
void gamedatasaveSetStatus(void*, u32, u32);
u32 floorGetPrevFloorID();
void heroMoveSyncWithHero();
void pokecoloStartCountPlayTime(u8);
extern u32* __hsd_rand_seed_hold;

enum { ORRE_FIELD_INVALID = 2, ORRE_FIELD_HANDOFF = 4, ORRE_FIELD_ENTRY = 5 };

void orre_xd_field_player_boundary() {
    if (_floorManager->getFloorState() != FLOOR_STATE_5 || _floorManager->m_changing ||
        _floorManager->isFloorPushed() || floorIsContinueMode() ||
        _floorManager->m_stacks->getBottomOfStack()->getScriptModule() == 0) {
        return;
    }
    const u32 floor = _floorManager->getCurrentFloorID();
    auto* desc = (GSfloor_dd_*)floorDataBiosGetPtr(floor);
    if (!desc || floorDataBiosGetFloorKind(desc) != 1) return;
    if (orre_xd_field_phase(0) == ORRE_FIELD_ENTRY) {
        orre_xd_field_sample(0, savedataGetStatus(0, 0), floor, *__hsd_rand_seed_hold);
        return;
    }
    if (!orre_xd_field_ready()) return;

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
            orre_xd_field_sample(snapshot, live, floor, seed);
            saved = true;
        }
        // Preserve the live hero's original restart position.
        memcpy(hero, heroBefore, heroSize);
        *__hsd_rand_seed_hold = seed;
    }
    if (floorData) GSmemFree(floorData);
    if (snapshot) GSmemFree(snapshot);
    if (!saved) orre_xd_field_observe(0, 0, 0, 0, 0, 0, 0, 0, 0);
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
    orre_xd_field_entry_pose(target, gamedatasaveGetStatus(0, 7));
    if (!floorChange(target)) {
        floorSetContinueMode(0);
        orre_xd_field_status(ORRE_FIELD_INVALID);
        return 0;
    }
    pokecoloStartCountPlayTime(1);
    return 1;
}
}

''' + before)
    anchor = '    floorExecFadeIn();\n}\n\nvoid FloorManager::execPostFunction'
    return insert(source, anchor, '''    floorExecFadeIn();
    if (orre_xd_field_phase(0) == ORRE_FIELD_HANDOFF) {
        if (mode == FLOOR_ENTER_MODE_3 && restored && orre_xd_field_load(0) == stack->getFloorID())
            orre_xd_field_phase(ORRE_FIELD_ENTRY);
        else
            orre_xd_field_status(ORRE_FIELD_INVALID);
    }
}

void FloorManager::execPostFunction''')


def adapt_field_player(source):
    anchor = '    f32 moved = moveLeader(heroMoveGetLeader());'
    source = insert(source, 'static void updateAnimation(f32 rate, HEROMOVE_MEMBER member) {', '''extern "C" {
void orre_xd_field_observe(const void*, const void*, u32, u32, u32, f32, f32, f32, f32);
u32 orre_xd_field_load(void*);
u32 orre_xd_field_seed();
f32 orre_xd_field_pose(u32);
Pokemon* heroBiosGetPokemonPtr(Hero*, u16);
extern u32* __hsd_rand_seed_hold;

void orre_xd_field_sample(const void* snapshot, const void* live, u32 floor, u32 seed) {
    const auto leader = heroMoveGetLeader();
    if (!live || !getModel(leader)) {
        if (snapshot) orre_xd_field_observe(0, 0, 0, 0, 0, 0, 0, 0, 0);
        return;
    }
    GSvec pos, rot;
    if (!snapshot && floor == orre_xd_field_load(0)) {
        pos.x = orre_xd_field_pose(0);
        pos.y = orre_xd_field_pose(1);
        pos.z = orre_xd_field_pose(2);
        rot.x = 0;
        rot.y = orre_xd_field_pose(3);
        rot.z = 0;
        setPos(leader, &pos);
        setRot(leader, &rot);
        initLeaderLog();
        seed = orre_xd_field_seed();
        *__hsd_rand_seed_hold = seed;
    }
    getPos(&pos, leader);
    getRot(&rot, leader);
    u32 party = 2166136261u;
    Hero* hero = (Hero*)((u8*)live + 0x140);
    for (u16 i = 0; i < 6; ++i) {
        Pokemon* pokemon = heroBiosGetPokemonPtr(hero, i);
        const bool valid = pokemonCheckValid(pokemon);
        const u32 species = valid ? pokemonGetStatus(pokemon, 0, 0x6e, 0) : 0;
        const u32 hp = valid ? pokemonGetStatus(pokemon, 0, 0x83, 0) : 0;
        party = (party ^ species) * 16777619u;
        party = (party ^ hp) * 16777619u;
    }
    orre_xd_field_observe(snapshot, live, floor, seed, party, pos.x, pos.y, pos.z, rot.y);
}
}

static void updateAnimation(f32 rate, HEROMOVE_MEMBER member) {''')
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
    return 'extern "C" unsigned orre_xd_field_try_resume();\nextern "C" unsigned orre_xd_field_phase(unsigned);\n' + insert(source, anchor, '''    _menuTopWork.battleMode = 0;
    orre_xd_field_phase(3);
    if (orre_xd_field_try_resume()) {
        cursorBiosInit();
        menuTitleBattleSelectFree();
        _menuTopWork.select = 1;
        state = 100;
    }
    do {
        switch (state) {''')


def adapt_field_card(source):
    prefix = ('extern "C" unsigned orre_xd_field_phase(unsigned);\n'
              'extern "C" unsigned orre_xd_field_skip_intro();\n')
    anchor = '            if (var_r3 == -1) {'
    source = insert(source, anchor, '            if (var_r3 != -1) orre_xd_field_phase(2);\n' + anchor)
    source = insert(source, '    fn_800A39E4();\n    do {', '''    fn_800A39E4();
    if (orre_xd_field_skip_intro()) _menuTitleStatus = 0x20;
    do {''')
    source = insert(source, '    menuTitlePlayBGM();\n    menuTitlePlayBGMWait(1U);',
                    '    menuTitlePlayBGM();\n    if (!orre_xd_field_skip_intro()) menuTitlePlayBGMWait(1U);')
    source = insert(source, '            while (_menuTitleTimer < 1.0f) {',
                    '            while (!orre_xd_field_skip_intro() && _menuTitleTimer < 1.0f) {')
    return prefix + insert(source, '    } while (temp_r31 < temp_r29);',
                    '    } while (!orre_xd_field_skip_intro() && temp_r31 < temp_r29);')


def adapt_field_logo(source):
    at = 'static void _NormalModeSeq(void)\n{\n    GSthreadSwitch();\n    fadeCheck(1);\n    _menuWait(2.0f);'
    source = insert(source, at, at.replace('_menuWait', 'if (!orre_xd_field_skip_intro()) _menuWait'))
    source = insert(source, '    fadeSet(2, 0.5f);\n    fn_8005C8CC();',
                    '    fadeSet(2, orre_xd_field_skip_intro() ? 0.0f : 0.5f);\n    fn_8005C8CC();')
    source = insert(source, '    fadeSet(3, 0.5f);\n    fadeCheck(1);',
                    '    fadeSet(3, orre_xd_field_skip_intro() ? 0.0f : 0.5f);\n    fadeCheck(1);')
    source = insert(source, '    if (_warningSeq == 2) {\n#ifdef COLO_XD',
                    '    if (_warningSeq == 2) {\n'
                    '        if (orre_xd_field_skip_intro()) { w->done = 1; return; }\n#ifdef COLO_XD')
    source = insert(source, '            if (_warningSeqTimer >= 1.5f) {',
                    '            if (orre_xd_field_skip_intro() || _warningSeqTimer >= 1.5f) {')
    return 'extern "C" unsigned orre_xd_field_skip_intro();\n' + source


def adapt_field_entry(source):
    anchor = 'void floorLink(u32 floorID, u32 posIndex) {'
    return insert(source, anchor, '''extern "C" f32 orre_xd_field_pose(u32);
extern "C" void orre_xd_field_entry_pose(u32 floorID, u32 previous) {
    _floorChangeInfo.prevFloorID = previous;
    _floorChangeInfo.nextFloorID = floorID;
    _floorChangeInfo.retValid = 0;
    _floorChangeInfo.usePos = 0;
    _floorChangeInfo.pos.set(orre_xd_field_pose(0), orre_xd_field_pose(1), orre_xd_field_pose(2));
    _floorChangeInfo.rot.set(0.0f, orre_xd_field_pose(3), 0.0f);
}

''' + anchor)


FIELD_SAVE_ADAPTERS = {
    'game_pxdvs_app_floor_floorManager': adapt_field_manager,
    'game_pxdvs_app_hero_heroMove': adapt_field_player,
    'game_menuTop': adapt_field_title,
    'game_menuTitle': adapt_field_card,
    'game_menuLogoDemo': adapt_field_logo,
    'game_pxdvs_app_floor_floor': adapt_field_entry,
}
