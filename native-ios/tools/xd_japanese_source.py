"""固定XDのメッセージ検索とフォント検索に端末内の提供元を接続する。"""


def adapt_japanese_lookup(text):
    anchor = 'static inline u8* msgFindNC(u32 key, MsgBank** outBank)'
    original = 'return (u8*)bank + entries[mid].offset;'
    if text.count(anchor) != 1 or text.count(original) != 3:
        raise ValueError('固定XDの3つの文章検索入口が一致しません')
    text = text.replace(anchor, '''extern "C" u8* orre_xd_japanese_message(u32 key, u32 font, u8* original);
extern "C" void* orre_xd_japanese_glyph(u32 font, u32 code, u32* entryOffset);

'''+anchor)
    text = text.replace(original, 'return orre_xd_japanese_message(key, bank->font, (u8*)bank + entries[mid].offset);')
    begin = text.index('static FontEntry* _msgGetCodeInfo(MSG_TASK_WORK* t, u16 code, tagFONT_INFO** out)\n{')
    end = text.index('static inline void msgShadowQuad', begin)
    search = text[begin:end]
    tail = '    return 0;\n}'
    if search.count(tail) != 1:
        raise ValueError('固定XDの字形検索の末尾が一致しません')
    search = search.replace(tail, '''    u32 entryOffset = 0;
    tagFONT_INFO* supplementalBank = (tagFONT_INFO*)orre_xd_japanese_glyph(t->font, code, &entryOffset);
    if (!supplementalBank) return 0;
    if (out) *out = supplementalBank;
    return (FontEntry*)((u8*)supplementalBank + entryOffset);
}

extern "C" int orre_xd_native_glyph_width(u32 font, u32 code)
{
    if (!_pMw || font > 1 || code > 0xFFFF) return -1;
    for (s32 i = 0; i < _pMw->fontCount; ++i) {
        FontSlot* slot = &_pMw->fonts[i];
        if (slot->id != font || !slot->info) continue;
        if (code == 0x20) return slot->width / 2;
        MSG_TASK_WORK task = {};
        task.font = font;
        FontEntry* entry = _msgGetCodeInfo(&task, (u16)code, 0);
        return entry ? entry->width : -1;
    }
    return -1;
}''')
    return text[:begin] + search + text[end:]
