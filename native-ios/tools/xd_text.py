"""XDのフォント帳と文字テクスチャを固定版の描画処理へ接続する。"""
import re


TEXT_FUNCTIONS = frozenset(('_Z17colo_msg_glyph_atmllllm', '_Z18colo_msg_glyph_padmll'))


def font_provider(source, output):
    text = source.read_text(encoding='utf-8')
    # Interは同じ固定ハッシュのアセンブリー提供元を経験値パネルと共有する。
    text, embedded = re.subn(r'^__asm__\(FONT_SECTION .*?\);\n', '', text, flags=re.M | re.S)
    text, opened = re.subn(
        r'^extern gptr __real_GSmsgFontOpen\(gptr first\);\ngptr __wrap_GSmsgFontOpen\(gptr first\)',
        'void orre_rules_font_opened(gptr first)', text, flags=re.M)
    text, closed = re.subn(
        r'^extern s32 __real_GSmsgFontClose\(gptr first\);\ns32 __wrap_GSmsgFontClose\(gptr first\)',
        'void orre_rules_font_closing(gptr first)', text, flags=re.M)
    for line in ('    gptr r = __real_GSmsgFontOpen(first);\n', '    return r;\n',
                 '    return __real_GSmsgFontClose(first);\n'):
        if text.count(line) != 1:
            raise ValueError('固定版のフォント帳フックが一致しません')
        text = text.replace(line, '')
    if (embedded, opened, closed) != (1, 1, 1):
        raise ValueError('固定版のフォントの提供元が一致しません')
    output.write_text(text, encoding='utf-8')
    return output


FONT_EXPORTS = {'colo_hdfont_glyph', 'colo_hdfont_add_bank', 'orre_rules_font_opened', 'orre_rules_font_closing'}
FONT_IMPORTS = {
    'colo_inter_ttf', 'colo_language_font_open', 'colo_log', 'orre_rules_read8', 'orre_rules_read16',
    'orre_rules_read32', 'orre_rules_online_memory', 'calloc', 'free', 'malloc', 'realloc', 'qsort',
    'memcpy', 'memset', '__memcpy_chk', '__memset_chk', 'sqrtf', 'floorf', 'ceilf', 'fminf', 'fmaxf', 'fabsf', 'hypotf',
    '__assert_rtn',
}
GLYPH_EXPORTS = {'colo_msg_glyph_pad', 'colo_msg_glyph_at'}
GLYPH_IMPORTS = {
    'GXPC_SetTextureLive', 'GXPC_UpdateTextureLive', 'colo_bundle_load', 'colo_hdfont_glyph', 'colo_log',
    'orre_rules_online_memory', 'fclose', 'fopen', 'fread', 'fseek', 'ftell', 'free', 'getenv', 'malloc',
    'memcmp', 'bcmp', 'memset', '__memset_chk', 'strcmp',
}
