"""初期ポケモンの選択・表示・保存を、既存の主人公選択と同じ画面へ接続する。"""

STARTERS_FUNCTIONS = frozenset(('colo_starters_species',))
STARTERS_EXPORTS = STARTERS_FUNCTIONS | {'colo_starters_ask', 'colo_starters_done', 'orre_rules_starters_draw'}
STARTERS_ADAPTERS = {
    **{name: 'orre_rules_' + name for name in (
        'GSgfxSelectTexture', 'GSgfxSetupRenderAndSelect', 'GSgfxVFBuildTemp',
        'GSmemAllocAlign', 'GSmemFree', 'GSmsgGetGSchar', 'GSmsgOpen', 'GSresGetResourceAllGroup',
        'GStextureGetXsize', 'GStextureGetYsize', 'GStextureLoad', 'menuDataBiosGetPtr',
        'menuFaceLoadFromID', 'menuSeBiosGetPtr', 'menuSeBiosGetSndId', 'menuSubDrawTile',
        'menuSubOpenYesNo', 'pokemonGetStatus', 'winMsgClose', 'windowDrawSprite', 'windowGetKeyInfo',
        'zokuseiBiosGetSpriteID',
    )},
    'GSsndPlayNow': 'orre_rules_player_GSsndPlayNow',
    'winMsgOpen': 'orre_rules_player_winMsgOpen',
}
STARTERS_DIRECT = set('''
    GSgfxBeginSurface GSgfxColor4u8 GSgfxEndSurface GSgfxSetPrimitiveType GSgfxSetTUnitUserAlphaArg
    GSgfxSetTUnitUserAlphaOp GSgfxSetTUnitUserColorArg GSgfxSetTUnitUserColorOp GSgfxTexCoord2f GSgfxVertex2f
    GSmemGetLargestFree GSmsgGetRect GSmsgPrint2 GSprimSetBlendMode GSthreadSwitch menuFaceCheckLoading
    menuFaceGetTexID menuFaceSearchEnable spriteClearEnv spriteClearScissor spriteSetEnv spriteSetOffset
'''.split())
STARTERS_CALLBACKS = STARTERS_DIRECT | STARTERS_ADAPTERS.keys()
STARTERS_IMPORTS = STARTERS_DIRECT | set(STARTERS_ADAPTERS.values()) | set('''
    colo_randomizer_makes_starters colo_vi_frame_share colo_vi_whole_frame colo_xd_player_draw
    memcpy memcmp bcmp memset __memcpy_chk __memset_chk snprintf strtoul strcmp
    orre_rules_low_alloc orre_rules_online_memory orre_rules_read8 orre_rules_read16 orre_rules_read32
    orre_rules_write8 orre_rules_write16 orre_rules_write32
'''.split())


def starters_provider(source, output):
    text = source.read_text(encoding='utf-8')
    original = ('extern void __real_menuOffScreenDraw(void);\n'
                'void __wrap_menuOffScreenDraw(void)\n{\n    __real_menuOffScreenDraw();')
    if text.count(original) != 1:
        raise ValueError('固定版の初期ポケモン描画フックが一致しません')
    text = text.replace(original, 'void orre_rules_starters_draw(void)\n{')
    output.write_text(text, encoding='utf-8')
    return output
