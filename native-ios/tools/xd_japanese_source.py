"""固定XDのメッセージ検索とフォント検索に端末内の提供元を接続する。"""


def adapt_japanese_lookup(text):
    anchor = 'static inline u8* msgFindNC(u32 key, MsgBank** outBank)'
    original = 'return (u8*)bank + entries[mid].offset;'
    if text.count(anchor) != 1 or text.count(original) != 3:
        raise ValueError('固定XDの3つの文章検索入口が一致しません')
    from xd_field_save_source import insert
    text = insert(text, '    text = msgFind(key, &bank);\n    if (text == 0) {\n        GSlogWrite', '''    orre_xd_japanese_box(key, 1, 0, 0);
    text = msgFind(key, &bank);
    if (text == 0) {
        GSlogWrite''')
    print_rect = 's32 GSmsgPrintRect(s32 layer, s32 x, s32 y, s16 w, s16 h, u32 color, u32 msg)'
    title_rect = 's32 orre_xd_title_label_rect(s32 layer, s32 x, s32 y, s16 w, s16 h, u32 color, u32 msg, s32 top)'
    text = insert(text, print_rect + '\n{', title_rect + ';\n' + print_rect + '''
{
    return orre_xd_title_label_rect(layer, x, y, w, h, color, msg, y);
}
''' + title_rect + '\n{')
    text = insert(text, '    t->y = (f32)y;\n    t->width = w;',
        '    t->y = (f32)(orre_xd_official_pointer(text) ? top : y);\n    t->width = w;')
    text = insert(text, '    t = &Task;\n    text = msgFind(msg, &bank);', '''    t = &Task;
    orre_xd_japanese_box(msg, h > 0 && h <= 32 ? 3 : 2, w > 0 ? w : 0, h > 0 ? h : 0);
    text = msgFind(msg, &bank);''')
    text = insert(text, '    s16 rw = (s16)(GSmsgGetRect(msg) >> 16);', '''    orre_xd_japanese_box(
        msg, h > 0 && h <= 32 ? 3 : 2, w > 0 ? w : 0, h > 0 ? h : 0);
    s16 rw = (s16)(GSmsgGetRect(msg) >> 16);''')
    text = text.replace(anchor, '''extern "C" u8* orre_xd_japanese_message(u32 key, u32 font, u8* original, const void* bank);
extern "C" void orre_xd_japanese_box(u32, u32, u32, u32);
extern "C" void* orre_xd_japanese_glyph(u32 font, u32 code, u32* entryOffset);
extern "C" void* orre_xd_official_glyph(u32 font, u32 code, u32* entryOffset);
extern "C" int orre_xd_official_pointer(const void*);
extern "C" void orre_xd_japanese_drawn(const void*, const void*);
extern "C" void* orre_xd_native_trainer_name(unsigned, unsigned, const void*, const void*);
extern "C" const void* orre_xd_trainer_insert(unsigned, const void*, unsigned, unsigned, int);
extern "C" void orre_xd_trainer_glyph(unsigned, const void*, unsigned);
extern "C" void orre_xd_trainer_buffer(unsigned, unsigned, const void*, const void*, const void*);
extern "C" u64 orre_xd_official_label(const void*, unsigned);
extern "C" void orre_xd_japanese_label_report(u32, u32, s32, s32, s32, s32);
extern "C" unsigned orre_xd_official_spacing(const void*);
extern "C" void orre_xd_japanese_origin(const void*, unsigned, const char*, unsigned);

'''+anchor)
    text = text.replace(anchor + '\n{', anchor[:-1] + ', bool translate = true)\n{', 1)
    text = text.replace(original,
        'return translate ? orre_xd_japanese_message(key, bank->font, (u8*)bank + entries[mid].offset, bank) : ' + original[7:], 1)
    text = text.replace(original, 'return orre_xd_japanese_message(key, bank->font, (u8*)bank + entries[mid].offset, bank);')
    text = insert(text, 'u16* GSmsgGetGSchar(u32 key)', '''
u16* orre_xd_native_trainer_text(u32 row, u32 key) {
    if (!key) return 0;
    MsgBank* bank = 0;
    u8* original = msgFindNC(key, &bank, false);
    void* translated = orre_xd_native_trainer_name(row, key, bank, original);
    orre_xd_trainer_buffer(row, key, 0, translated, original);
    return (u16*)(translated ? translated : msgFindNC(key, &bank));
}

extern "C" u16* orre_xd_native_trainer_override(u32 row, u32 key) {
    MsgBank* bank = 0;
    if (!key) return 0;
    const void* original = msgFindNC(key, &bank, false);
    return (u16*)orre_xd_native_trainer_name(row, key, bank, original);
}

u16* GSmsgGetGSchar(u32 key)'''.lstrip('\n'))
    text = insert(text, '            case 1:\n                next = (u8*)result;\n                break;\n            case 2:\n                next = msgFindB(result);',
        '''            case 1:
                next = (u8*)orre_xd_trainer_insert(code, (const void*)result, 0, t->key, t->mode == 1);
                break;
            case 2:
                next = (u8*)orre_xd_trainer_insert(code, 0, result, t->key, t->mode == 1);
                if (!next) next = msgFindB(result);''')
    text = insert(text, 's32 GSmsgClose(MsgBank* bank)\n{',
                  's32 GSmsgClose(MsgBank* bank)\n{\n    orre_xd_japanese_origin(bank, 0, 0, 0);')
    lookup = 'static FontEntry* _msgGetCodeInfo(MSG_TASK_WORK* t, u16 code, tagFONT_INFO** out)'
    begin = text.index(lookup + '\n{')
    end = text.index('static inline void msgShadowQuad', begin)
    search = text[begin:end].replace(lookup, lookup[:-1].replace('_msgGetCodeInfo', 'findGlyphWithOrigin') +
                                     ', u32* origin, bool official)', 1)
    body = search.index('\n{') + 2
    search = search[:body] + '''
    if (official) {
        u32 offset = 0;
        tagFONT_INFO* bank = (tagFONT_INFO*)orre_xd_official_glyph(t->font, code, &offset);
        if (bank) {
            if (out) *out = bank;
            if (origin) *origin = 4;
            return (FontEntry*)((u8*)bank + offset);
        }
    }
''' + search[body:]
    search = insert(search, '                return e;', '                if (origin) *origin = 1;\n                return e;')
    tail = '    return 0;\n}'
    if search.count(tail) != 1:
        raise ValueError('固定XDの字形検索の末尾が一致しません')
    search = search.replace(tail, '''    u32 entryOffset = 0;
    tagFONT_INFO* supplementalBank = (tagFONT_INFO*)orre_xd_japanese_glyph(t->font, code, &entryOffset);
    u32 source = 2;
    if (!supplementalBank && !official) {
        source = 4;
        supplementalBank = (tagFONT_INFO*)orre_xd_official_glyph(t->font, code, &entryOffset);
    }
    if (!supplementalBank) return 0;
    if (out) *out = supplementalBank;
    if (origin) *origin = source;
    return (FontEntry*)((u8*)supplementalBank + entryOffset);
}

static FontEntry* _msgGetCodeInfo(MSG_TASK_WORK* t, u16 code, tagFONT_INFO** out)
{
    return findGlyphWithOrigin(t, code, out, 0,
        orre_xd_official_pointer(t->base) || orre_xd_official_pointer(t->ip));
}

extern "C" u32 orre_xd_native_text_lines(u32 font, u32 height)
{
    if (!_pMw || font > 1 || !height) return 0;
    for (s32 i = 0; i < _pMw->fontCount; ++i) {
        FontSlot* slot = &_pMw->fonts[i];
        if (slot->id == font && slot->info) {
            const u32 spacing = font ? 6 : pokecoloGetLanguage() == 1 ? 15 : 11;
            return (height + spacing) / (slot->height + spacing);
        }
    }
    return 0;
}

// Return both values in a register. Guest stack stores are big-endian.
static u32 nativeGlyphMetric(u32 font, u32 code, bool official)
{
    if (!_pMw || font > 255 || code > 0xFFFF) return 0;
    for (s32 i = 0; i < _pMw->fontCount; ++i) {
        FontSlot* slot = &_pMw->fonts[i];
        if (slot->id != font || !slot->info) continue;
        if (code == 0x20 || code == 0x3000) {
            const u32 width = code == 0x20 ? slot->width / 2 : slot->width;
            return (3u << 16) | width;
        }
        MSG_TASK_WORK task = {};
        task.font = font;
        u32 origin = 0;
        FontEntry* entry = findGlyphWithOrigin(&task, (u16)code, 0, &origin, official);
        return entry && entry->width && entry->height ? (origin << 16) | entry->width : 0;
    }
    return 0;
}

extern "C" u32 orre_xd_native_glyph_metric(u32 font, u32 code)
{
    return nativeGlyphMetric(font, code, false);
}

extern "C" int orre_xd_native_official_glyph_width(u32 font, u32 code)
{
    const u32 width = nativeGlyphMetric(font, code, true) & 0xffff;
    return width ? (int)width : -1;
}

extern "C" int orre_xd_native_glyph_width(u32 font, u32 code)
{
    const u32 width = orre_xd_native_glyph_metric(font, code) & 0xffff;
    return width ? (int)width : -1;
}

extern "C" GCuptr msgctrlEvStrBuf0();
extern "C" int orre_xd_native_move_type_ready() {
    return msgctrlEvStrBuf0() != 0;
}
extern "C" u16* msgctrlMenuDigit();

// PC box labels use control 0x34 and the original decimal formatter.
extern "C" u32 orre_xd_native_box_digit_metric(u32 font)
{
    const u16* digits = msgctrlMenuDigit();
    u32 width = 0, count = 0;
    while (count < 16 && digits[count]) {
        const int pixels = orre_xd_native_glyph_width(font, digits[count++]);
        if (pixels <= 0) return 0;
        width += (u32)pixels;
    }
    return count < 16 ? (count << 16) | width : 0;
}''')
    text = text[:begin] + search + text[end:]
    text = insert(text, '    if (h != coloH) {', '    if (h != coloH || h > t->fontH) {')
    glyph = '        _msgMakeTexture(t, (u8*)info + info->dataOff + (e->bits & 0xFFFFFF), (u8)w, e->height, (s8)(e->bits >> 24));'
    text = insert(text, glyph, glyph + '\n        orre_xd_japanese_drawn(t->base, t->ip);'
                  '\n        if (t->depth) orre_xd_trainer_glyph(t->key, t->ip, code);')
    text = insert(text, 'if (code == 0x20) {\n        t->charW = (f32)(t->fontW / 2) * t->scaleX;',
        'if (code == 0x20 || code == 0x3000) {\n        t->charW = (f32)(code == 0x20 ? t->fontW / 2 : t->fontW) * t->scaleX;')
    text = insert(text, 'if (code == 0x20) {\n                t->charW = (f32)(t->fontW / 2) * t->scaleX;',
        'if (code == 0x20 || code == 0x3000) {\n                t->charW = (f32)(code == 0x20 ? t->fontW / 2 : t->fontW) * t->scaleX;')
    anchor = '    t->mode = 1;\n    t->curX = t->x;\n    t->curY = t->y;'
    text = insert(text, anchor, '''    const unsigned spacing = orre_xd_official_spacing(t->base);
    u64 labelRows = t->layer == 3 && t->width > 0 && t->height > 0 && t->height <= 80
        ? orre_xd_official_label(t->base, t->font) : 0;
    t->mode = 1;
    t->curX = t->x;
    t->curY = t->y;
    f32 labelY = t->y;
    f32 labelStep = 0.0f;
    f32 labelScale = t->scaleY;
    const unsigned rows = labelRows >> 48 ? 4 : labelRows >> 32 ? 3 : labelRows >> 16 ? 2 : 1;
    const bool titleButton = t->key == 0x4449 || t->key == 0x444A;
    const u32 vertical = labelRows && (rows > 1 || titleButton)
        ? orre_xd_label_vertical(t->height, t->fontH, t->lineSpace > 0 ? t->lineSpace : 0, rows) : 0;
    if (vertical) {
        const f32 lineHeight = (f32)(vertical >> 16) / rows;
        labelScale = lineHeight / t->fontH;
        labelStep = (f32)(u16)vertical / rows;
        const f32 textHeight = lineHeight + (rows - 1) * labelStep;
        labelY += (t->height - textHeight) * 0.5f;
        t->curY = labelY;
        t->yAdjust = 0;
        t->scaleY = labelScale;
        t->curX += (t->width - (s32)(u16)labelRows) / 2;
        orre_xd_japanese_label_report(t->key, rows, t->height, (s32)(t->fontH * labelScale),
            (s32)labelY, (s32)labelStep);
    } else {
        labelRows = 0;
    }''')
    text = insert(text, '            _msgCallCtrlFunc(t, ctl);\n            if (quote != 0', '''            _msgCallCtrlFunc(t, ctl);
            if (labelRows) {
                if (ctl == 0 || ctl == 1) {
                    labelRows >>= 16;
                    labelY += labelStep;
                }
                if (labelRows && (ctl == 0 || ctl == 1 || ctl == 0x53))
                    t->curX = t->x + (t->width - (s32)(u16)labelRows) / 2;
                t->curY = labelY;
                t->yAdjust = 0;
                t->scaleY = labelScale;
            }
            if (quote != 0''')
    return '#include "xd_label_layout.h"\n' + insert(text, '            _msgSetChar(t, code);\n            t->curX += t->charW;', '''            _msgSetChar(t, code);
            t->curX += t->charW > spacing ? t->charW - spacing : t->charW;''')


def adapt_japanese_dialogue(text):
    from xd_field_save_source import insert
    text = insert(text, 'struct tagWINDOW_WORK {', 'struct tagSPRITE_WORK;\n\nstruct tagWINDOW_WORK {')
    text = insert(text, '    void* slot24;', '    tagSPRITE_WORK* itemSprites;')
    text = insert(text, 'struct tagSPRITE_WORK {\n    void* slot0;', 'struct tagSPRITE_WORK {\n    tagSPRITE_WORK* next;')
    text = insert(text, 'extern "C" {\n\ns32 winMsgDraw', '''extern "C" void orre_xd_japanese_box(u32, u32, u32, u32);

extern "C" {

s32 winMsgDraw''')
    return insert(text, '            GSmsgExec(fw->msg, layer, fw->b5);', '''            if (w->menuID != 0x53) {
                for (tagSPRITE_WORK* item = w->itemSprites; item; item = item->next) {
                    if (item->slot48 == (void*)winMsgDraw && item->w > 0 && item->h > 0) {
                        orre_xd_japanese_box(GC_ADDR32((void*)fw->msg), 1, item->w, item->h);
                        break;
                    }
                }
            }
            GSmsgExec(fw->msg, layer, fw->b5);''')



def adapt_japanese_menu(text):
    from xd_field_save_source import insert
    text = 'extern "C" void orre_xd_japanese_box(unsigned, unsigned, unsigned, unsigned);\n' + text
    return insert(text, '            rect = GSmsgGetRect(item->msg);', '''            if (item->w > 0 && item->h > 0)
                orre_xd_japanese_box(GC_ADDR32(item->msg), item->h <= 32 ? 3 : 2, item->w, item->h);
            rect = GSmsgGetRect(item->msg);''')


def adapt_official_boot_banks(text):
    from xd_field_save_source import insert
    for name in ('common_tbl', 'system_error_tbl', 'debug_menu_tbl'):
        anchor = f'    GSmsgOpen({name});'
        text = insert(text, anchor, f'    orre_xd_japanese_origin({name}, 1, 0, 0);\n' + anchor)
    anchor = '    GSmsgOpen((s32*)tableResBiosGetResPtr(1));'
    text = insert(text, anchor, '    void* sharedText = tableResBiosGetResPtr(1);\n'
                  '    orre_xd_japanese_origin(sharedText, 2, 0, 0);\n    GSmsgOpen(sharedText);')
    return 'extern "C" void orre_xd_japanese_origin(const void*, unsigned, const char*, unsigned);\n' + text


def adapt_official_floor_banks(text):
    from xd_field_save_source import insert
    text = insert(text, '        GSmsgOpen(res);',
                  '        orre_xd_native_fsys_text_origin(group, id, res);\n        GSmsgOpen(res);')
    text = insert(text, 'void* floorReadGSWPostFunc(u32 group, u32 id) {',
                  'void* floorReadGSWPostFunc(u32 group, u32 id, u32 size) {')
    text = insert(text, '    FlashSystemInit(id, res);', '''    if (id == 0x1FE03000)
        orre_xd_native_title_images(group, id, res, size);
    FlashSystemInit(id, res);''')
    return ('extern "C" void orre_xd_native_fsys_text_origin(unsigned, unsigned, const void*);\n'
            'extern "C" void orre_xd_native_title_images(unsigned, unsigned, void*, unsigned);\n' + text)


def adapt_official_archive_origin(text):
    from xd_field_save_source import insert
    anchor = 'static void _fsysDelBGWork(FsysBG* bg) {'
    return ('extern "C" void orre_xd_japanese_origin(const void*, unsigned, const char*, unsigned);\n'
            'extern "C" void orre_xd_japanese_title_images(const char*, unsigned, void*, unsigned);\n' +
            insert(text, anchor, '''void orre_xd_native_fsys_text_origin(u32 group, u32 resource, const void* bank) {
    FsysGroup* archive = _fsysGetGROUP(group);
    if (archive) orre_xd_japanese_origin(bank, 3, (const char*)archive->name, resource);
}

void orre_xd_native_title_images(u32 group, u32 resource, void* data, u32 size) {
    FsysGroup* archive = _fsysGetGROUP(group);
    if (archive) orre_xd_japanese_title_images((const char*)archive->name, resource, data, size);
}

''' + anchor))

def adapt_official_deck(text):
    from xd_field_save_source import insert
    text = insert(text, '        _deckTrainer = (DeckTrainer*)(sub + 0x10);',
        '        _deckTrainer = (DeckTrainer*)(sub + 0x10);\n'
        '        orre_xd_native_fsys_text_origin(kind, id, _deckTrainer);')
    text = insert(text, '        _deckTrainerSize = 0;\n        _deckTrainer = 0;',
        '        orre_xd_japanese_origin(_deckTrainer, 0, 0, 0);\n'
        '        _deckTrainerSize = 0;\n        _deckTrainer = 0;')
    return ('''extern "C" void orre_xd_native_fsys_text_origin(unsigned, unsigned, const void*);
extern "C" void orre_xd_japanese_origin(const void*, unsigned, const char*, unsigned);
extern "C" void* orre_xd_official_trainer_name(const void*, unsigned, unsigned, const void*, const void*);
''' + text + '''
extern "C" void* orre_xd_native_trainer_name(unsigned row, unsigned originalKey, const void* bank, const void* original) {
    return row < _deckTrainerSize ? orre_xd_official_trainer_name(_deckTrainer, row, originalKey, bank, original) : 0;
}
''')

def adapt_official_trainer(text):
    from xd_field_save_source import insert
    text = insert(text, '    heroCreate(hero, GSmsgGetGSchar(fightTrainerDB_GetName(id)), sex);',
                  '    heroCreate(hero, (u16*)orre_xd_native_trainer_text(id, fightTrainerDB_GetName(id)), sex);')
    anchor = '    return heroGetStatus(hero, 1, 0);\n}'
    text = insert(text, anchor, '''    const u16 row = fightTrainer_GetFightTrainerDataId(trainer);
    const u16 key = _fightTrainerGetHeroKind(row) ? fightTrainerDB_GetName(row) : 0;
    const u32 original = heroGetStatus(hero, 1, 0);
    if (!key) return original;
    const void* name = orre_xd_native_trainer_override(row, key);
    orre_xd_trainer_buffer(row, key, (const void*)original, name, 0);
    return original;
}''')
    text = insert(text, '    id = fightTrainerDB_GetName(id);\n    index = charNameBiosSearchIndex(id);',
        '''    const u16 row = id;
    id = fightTrainerDB_GetName(id);
    if (id && _fightTrainerGetHeroKind(row))
        orre_xd_trainer_buffer(row, id, 0, orre_xd_native_trainer_override(row, id), 0);
    index = charNameBiosSearchIndex(id);''')
    return ('extern "C" void* orre_xd_native_trainer_text(unsigned, unsigned);\n'
            'extern "C" void* orre_xd_native_trainer_override(unsigned, unsigned);\n'
            'extern "C" void orre_xd_trainer_buffer(unsigned, unsigned, const void*, const void*, const void*);\n' + text)

def adapt_trainer_battle(text):
    from xd_field_save_source import insert
    return ('extern "C" void orre_xd_trainer_battle(unsigned);\n' +
        insert(text, '    fightSetFightFlag(1);\n    fightReadDeck(fightGetFightEncountDataId());',
            '    fightSetFightFlag(1);\n    orre_xd_trainer_battle(fightGetFightEncountDataId());\n'
            '    fightReadDeck(fightGetFightEncountDataId());'))


def adapt_title_sprite_trace(text):
    from xd_field_save_source import insert
    anchor = '        GSmsgPrintRect(layer, sp->x, sp->y, sp->w, sp->h, color, sp->msg);'
    return ('extern "C" int orre_xd_title_label_rect(int, int, int, short, short, unsigned, unsigned, int);\n'
        'extern "C" void orre_xd_title_sprite_report(unsigned, unsigned, int, int, int, int, int, int);\n' +
        insert(text, anchor, '''        s32 labelTop = sp->y;
        if (w->menuID == 0x116) {
            const u32 key = (u32)sp->msg;
            if (key == 0x4449 || key == 0x444A) {
                // The BIOS stores separate text rectangles. Share the current first button's row.
                for (tagSPRITE_WORK* row = w->itemSprites; row; row = row->next) {
                    if ((u32)row->msg != 0x4449 || row->h != sp->h) continue;
                    labelTop = row->y;
                    break;
                }
            }
            MENU_ITEM* item = menuItemBiosGetPtr(w->menuID, sp->id);
            orre_xd_title_sprite_report(key, sp->id, sp->x, sp->y, sp->w, sp->h,
                item ? item->y : sp->y, labelTop);
        }
        orre_xd_title_label_rect(layer, sp->x, sp->y, sp->w, sp->h, color, (u32)sp->msg, labelTop);'''))
