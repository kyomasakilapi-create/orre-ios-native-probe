"""固定版のフィールド再入場と、アプリ専用の保存枠を接続する。"""


RESUME_HEADER = '#include "xd_resume_stages.h"\n'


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
void orre_xd_startup_checkpoint(u32);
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
    if (_floorManager->getTaskMode() != FLOOR_TASK_2 || !desc || floorDataBiosGetFloorKind(desc) != 1 ||
        !live || !orre_xd_field_load(live)) {
        orre_xd_field_status(ORRE_FIELD_INVALID);
        return 0;
    }
    heroMoveSyncWithHero();
    floorSetContinueMode(1);
    orre_xd_field_entry_pose(target, gamedatasaveGetStatus(0, 7));
    orre_xd_startup_checkpoint(197);
    if (!floorChange(target)) {
        floorSetContinueMode(0);
        orre_xd_field_status(ORRE_FIELD_INVALID);
        return 0;
    }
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
    anchor = '            n = 0;\n            for (j = 0; j < 5; q++, j++) {'
    source = insert(source, anchor, '''            orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_MENU);
            const bool automatic = orre_xd_field_resume_auto(ORRE_RESUME_ENABLED, ORRE_RESUME_MENU) != 0;
            n = 0;
            for (j = 0; j < 5; q++, j++) {''')
    source = insert(source, '                    menuTitleSetSelect(n++, j);',
                    '''                    if (automatic && j == 1) _menuTopWork.select = n;
                    menuTitleSetSelect(n++, j);''')
    source = insert(source, '                case 1:\n                    state = 2;',
                    '''                case 1:
                    orre_xd_field_phase(ORRE_FIELD_MENU);
                    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_DATA_PREPARE);
                    state = 2;''')
    source = insert(source, '''                pokecoloStartCountPlayTime(0);
                if (gamedatasaveGetStatus(0, 4) != 0) {''',
                    '''                pokecoloStartCountPlayTime(0);
                if (gamedatasaveGetStatus(0, 4) != 0 || orre_xd_field_pending()) {''')
    source = insert(source, '''    if (menuSubOpenYesNo(0, 0x1C2, 0xC0, 1) == 0) {
        heroMoveSyncWithHero();
        floorSetContinueMode(1);
        floorClearReturnPoint();
        floorReturnSavePoint();''', '''    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_DATA);
    const bool automatic = orre_xd_field_resume_auto(ORRE_RESUME_ENABLED, ORRE_RESUME_DATA) != 0;
    if (menuSubOpenYesNo(0, 0x1C2, 0xC0, automatic ? 0 : 1) == 0) {
        orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_TRANSITION);
        if (!orre_xd_field_try_resume()) {
            heroMoveSyncWithHero();
            floorSetContinueMode(1);
            floorClearReturnPoint();
            floorReturnSavePoint();
        }''')
    source = insert(source, '            if (yes == 0) {\n                menuTopExit();',
                    '''            if (yes == 0) {
                orre_xd_field_new_game();
                menuTopExit();''')
    return RESUME_HEADER + 'extern "C" unsigned orre_xd_field_try_resume();\n' + source


def adapt_field_card(source):
    anchor = '        if ((s32) (windowGetKeyInfo()->trg & 0x810) != 0) {'
    source = insert(source, anchor, '''        const bool slotAdvance = !((WinWorkLayout*)p0)->pad_a4 &&
            orre_xd_field_resume_auto(ORRE_RESUME_PRESS_A, ORRE_RESUME_TITLE);
        if (slotAdvance || (s32)(windowGetKeyInfo()->trg & 0x810) != 0) {''')
    anchor = '            ((WinWorkLayout*)p0)->pad_a4 = 1U;'
    source = insert(source, anchor, anchor + '''
            if (slotAdvance) orre_xd_field_resume_auto(ORRE_RESUME_ACCEPT_A, ORRE_RESUME_TITLE);''')
    source = insert(source, '    _menuTitleSkipFlag = 0;\n    menuTitlePlayBGM();',
                    '''    _menuTitleSkipFlag = 0;
    orre_xd_field_phase(ORRE_FIELD_TITLE);
    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_TITLE);
    menuTitlePlayBGM();''')
    source = insert(source, '                var_r3 = memcardTaskCall(1, 2, 0);',
                    '                orre_xd_field_card_event(0, 0);\n'
                    '                var_r3 = memcardTaskCall(1, 2, 0);\n'
                    '                orre_xd_field_card_event(1, var_r3);')
    anchor = '            if (var_r3 == -1) {'
    source = insert(source, anchor, '            if (var_r3 != -1) orre_xd_field_phase(ORRE_FIELD_CARD);\n' + anchor)
    source = insert(source, '            while (_menuTitleTimer < 1.0f) {',
        '            while (!orre_xd_resume_fast_active() && _menuTitleTimer < 1.0f) {')
    anchor = '    FlashSystemSetNowFrameLabel(0x1FE03000, "menu_play");\n    temp_r29 ='
    source = insert(source, anchor, '''    FlashSystemSetNowFrameLabel(0x1FE03000, "menu_play");
    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_MENU_ANIMATION);
    temp_r29 =''')
    anchor = '        temp_r31 = FlashSystemGetNowFrame(0x1FE03000);\n        GSthreadSwitch();'
    source = insert(source, anchor, '''        temp_r31 = FlashSystemGetNowFrame(0x1FE03000);
        if (temp_r31 < temp_r29 &&
            (orre_xd_resume_fast_active() ||
             orre_xd_field_resume_auto(ORRE_RESUME_MANUAL_AT_STAGE, ORRE_RESUME_MENU_ANIMATION))) {
            FlashSystemSetNowFrameLabel(0x1FE03000, "menu_end");
            break;
        }
        GSthreadSwitch();''')
    anchor = '        if (FlashSystemGetNowFrame(0x1FE03000) >= temp_r31) {'
    source = insert(source, anchor, '''        if (FlashSystemGetNowFrame(0x1FE03000) < temp_r31 &&
            (orre_xd_resume_fast_active() || orre_xd_field_resume_auto(ORRE_RESUME_MANUAL_AT_STAGE, ORRE_RESUME_TITLE)))
            FlashSystemSetNowFrameLabel(0x1FE03000, "end");
''' + anchor)
    return RESUME_HEADER + source


def adapt_field_logo(source):
    source = insert(source, '    f32 elapsed = 0.0f;\n    while (elapsed < time) {',
        '    if (orre_xd_resume_fast_active()) return;\n    f32 elapsed = 0.0f;\n    while (elapsed < time) {')
    source = insert(source, '            if (_warningSeqTimer >= 1.5f) {',
        '            if (orre_xd_resume_fast_active() || _warningSeqTimer >= 1.5f) {')
    for movie in (0x7d9, 0x7da):
        play = f'    GSmoviePlay(0x{movie:x}, 1, 0, 0);\n    soundOpenPlay(8, 0, 0x7f);'
        source = insert(source, play,
            '    if (!orre_xd_resume_fast_active()) {\n' +
            ''.join('    ' + line + '\n' for line in play.splitlines()) +
            '    } else {\n        orre_xd_startup_diagnostic("その場セーブ早送り｜起動ロゴ動画の再生待ちを省略");\n    }')
        wait = f'        while ((u8)GSmoviePlayCheck(0x{movie:x}) == 1) {{'
        source = insert(source, wait, f'        while (!orre_xd_resume_fast_active() && (u8)GSmoviePlayCheck(0x{movie:x}) == 1) {{')
    anchor = '    if (_warningSeq == 2) {\n#ifdef COLO_XD'
    source = insert(source, anchor, '''    orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_WARNING);
    if (_warningSeq == 2) {
#ifdef COLO_XD''')
    anchor = '        if (windowGetKeyInfo()->buttons & 0xFF0) {\n            w->done = 1;'
    source = insert(source, anchor, '''        const bool slotAdvance = !w->done &&
            orre_xd_field_resume_auto(ORRE_RESUME_PRESS_A, ORRE_RESUME_WARNING);
        if (slotAdvance || (windowGetKeyInfo()->buttons & 0xFF0)) {
            w->done = 1;
            if (slotAdvance) orre_xd_field_resume_auto(ORRE_RESUME_ACCEPT_A, ORRE_RESUME_WARNING);''')
    return RESUME_HEADER + source


def adapt_field_card_prompt(source):
    anchor = '        _memcardStatusPtr->msgType = _memcardMsgOpen((MEMCARD_MSGTYPE)_memcardStatusPtr->msgType);'
    source = insert(source, anchor, '        orre_xd_field_card_prompt(_memcardStatusPtr->msgType);\n' + anchor)
    anchor = '    winMsgOpen((s8)_memcardStatusPtr->f5c, msg, 1, 1);\n    if (ask) {'
    return RESUME_HEADER + insert(source, anchor, '''    // MSG_12 is the read-success notice. It is never a Yes/No question.
    const bool slotAck = type == MSG_12 && _memcardStatusPtr->kind == 1 &&
                         orre_xd_field_phase(0) == ORRE_FIELD_TITLE;
    if (slotAck) orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, ORRE_RESUME_CARD_ACK);
    winMsgOpen((s8)_memcardStatusPtr->f5c, msg, 1, 1);
    if (slotAck) orre_xd_field_resume_auto(ORRE_RESUME_ACCEPT_A, ORRE_RESUME_CARD_ACK);
    if (ask) {''')


def adapt_field_card_ack(source):
    anchor = '    return _msgMainSub(t, t->layer, a, b);'
    return RESUME_HEADER + insert(source, anchor, '''    if (key == 0x81 && t->active == 1 && !b && !(a & 0x30) &&
        orre_xd_field_resume_auto(ORRE_RESUME_ENABLED, ORRE_RESUME_CARD_ACK)) {
        const u8* next = t->ip;
        const bool waitForInput = next && next[0] == 0xFF && next[1] == 0xFF &&
            (next[2] == 2 || next[2] == 3 || next[2] == 0x6D || next[2] == 0x6E);
        if ((t->csrA || t->csrB || waitForInput) &&
            orre_xd_field_resume_auto(ORRE_RESUME_PRESS_A, ORRE_RESUME_CARD_ACK))
            a |= 0x10;
    }
''' + anchor)

def adapt_field_buttons(source):
    # menuDaemon calls the normal handler only for the active window, at phase 2.
    source = insert(source, '        keys = windowGetKeyInfo()->trg;\n        if (keys & 0x10) {',
                    '''        keys = windowGetKeyInfo()->trg;
        const s32 cursor = node->cursor.p.base + node->cursor.p.offset;
        u32 stage = ORRE_RESUME_STAGE_COUNT;
        if (node->id == 0x116 && cursor >= 0 && cursor < 5 && menuTitleGetSelect(cursor) == 1)
            stage = ORRE_RESUME_MENU;
        else if (node->id == 0x35 && cursor == 0)
            stage = ORRE_RESUME_DATA;
        const bool slotAdvance = !(keys & 0x30) && stage != ORRE_RESUME_STAGE_COUNT &&
            orre_xd_field_resume_auto(ORRE_RESUME_PRESS_A, stage);
        if (slotAdvance) keys |= 0x10;
        if (keys & 0x10) {''')
    source = insert(source, '            node->back = 1;\n        }\n    }\n}\n\nstatic inline MenuItem* menuItemNext',
                    '''            node->back = 1;
        }
        if (slotAdvance && node->close && !node->back)
            orre_xd_field_resume_auto(ORRE_RESUME_ACCEPT_A, stage);
    }
}

static inline MenuItem* menuItemNext''')
    return RESUME_HEADER + 'extern "C" short menuTitleGetSelect(int);\n' + source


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
    'game_pxdvs_app_menu_menu': adapt_field_buttons,
    'game_pxdvs_app_memcard_memcard': adapt_field_card_prompt,
    'game_pxdvs_GSAPI_GSmsg_GSmsg': adapt_field_card_ack,
    'game_pxdvs_app_floor_floor': adapt_field_entry,
}
