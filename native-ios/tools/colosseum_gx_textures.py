"""GC6E01の固定単位からゲスト形式のGX記述子を接続する。"""
import re

from function_providers import NAME
from symbol_bindings import Scalar, Signature, binding_ir, parse_signature


PTR = Scalar('ptr')
VOID = Scalar('void')
BYTE = Scalar('i8', 'zeroext')
HALF = Scalar('i16', 'zeroext')
WORD = Scalar('i32')
FLOAT = Scalar('float')
GS_TEXTURE_TYPES = {
    'GXInitTexObj': Signature(VOID, (PTR, PTR, HALF, HALF, WORD, WORD, WORD, BYTE)),
    'GXInitTlutObj': Signature(VOID, (PTR, PTR, WORD, HALF)),
    'GXInitTexObjWrapMode': Signature(VOID, (PTR, WORD, WORD)),
    'GXInitTexObjLOD': Signature(VOID, (PTR, WORD, WORD, FLOAT, FLOAT, FLOAT, BYTE, BYTE, WORD)),
    'GXLoadTlut': Signature(VOID, (PTR, WORD)),
    'GXLoadTexObj': Signature(VOID, (PTR, WORD)),
}
GUEST_TARGETS = {name: 'orre_xd_' + name for name in GS_TEXTURE_TYPES}
GS_TEXTURE_PROVIDER_ABI = {GUEST_TARGETS[name]: signature for name, signature in GS_TEXTURE_TYPES.items()}
WIDE_NAMES = ('GXInitTexObj', 'GXInitTlutObj')
GS_TEXTURE_TARGETS = {**GUEST_TARGETS, **{name: 'orre_gc6e01_' + name + 'Word' for name in WIDE_NAMES}}
GS_TEXTURE_CALL_ABI = {
    GS_TEXTURE_TARGETS[name]: Signature(VOID, signature.arguments[:-1] + (WORD,))
    if name in WIDE_NAMES else signature
    for name, signature in GS_TEXTURE_TYPES.items()
}

# 読み書きが分かれた原作用の固定単位をひと組として接続する。
INIT_CALLS = (
    ('GXInitTlutObj', '%arraydecay', r'getelementptr inbounds \[12 x i8\], ptr %gxTlutObj, i32 0, i32 0'),
    ('GXInitTexObj', '%arraydecay9', r'getelementptr inbounds \[32 x i8\], ptr %gxTexObj, i32 0, i32 0'),
)
LOAD_CALLS = (
    ('GXInitTexObjWrapMode', '%add.ptr', r'getelementptr i8, ptr %\d+, i32 84'),
    ('GXInitTexObjLOD', '%add.ptr35', r'getelementptr i8, ptr %\d+, i32 84'),
    ('GXLoadTlut', '%add.ptr51', r'getelementptr i8, ptr %\d+, i32 116'),
    ('GXLoadTexObj', '%add.ptr54', r'getelementptr i8, ptr %\d+, i32 84'),
)
GS_TEXTURE_UNITS = {
    'game_gs_texture_candidate_800EF5FC': ('textureInitGXObjects', INIT_CALLS),
    'game_gs_texture_exact_800EFD14': ('textureInitGXObjects', INIT_CALLS),
    'game_gs_gfx_layer_candidate_800D85D4': ('gfxLoadTexture', LOAD_CALLS),
}
THP_TEXTURE_UNIT = 'dolphin_thp_THPDraw'
THP_INIT = 'orre_gc6e01_GXInitThpTexture'
THP_TEXTURE_TARGETS = {**GUEST_TARGETS, 'GXInitTexObj': THP_INIT}
THP_TEXTURE_ABI = {THP_INIT: GS_TEXTURE_TYPES['GXInitTexObj']}
TEXTURE_CALL_ABI = {**GS_TEXTURE_CALL_ABI, **THP_TEXTURE_ABI}
THP_CALLS = tuple(
    (name, f'%tobj{plane}', r'alloca %struct.GXTexObj, align 4')
    for plane in range(3) for name in ('GXInitTexObj', 'GXInitTexObjLOD', 'GXLoadTexObj')
)
PARTICLE_UNIT = 'game_psdisp'
PARTICLE_TEXTURE = ('%texobj', r'alloca %struct\.GXTexObj, align 4')
PARTICLE_TLUT = ('%gx_tlut_obj', r'alloca %struct\.GXTlutObj, align 4')
PARTICLE_CALLS = tuple((name, *PARTICLE_TLUT) for name in ('GXInitTlutObj', 'GXLoadTlut')) + tuple(
    (name, *PARTICLE_TEXTURE) for name in
    ('GXInitTexObj', 'GXInitTexObjLOD', 'GXLoadTexObj', 'GXInitTexObjLOD', 'GXLoadTexObj')
)
NATIVE_UNIT = 'port_pbrfx'
NATIVE_CALLS = tuple((name, '%obj', r'alloca %struct\.TexObj, align 4')
                     for name in ('GXInitTexObj', 'GXInitTexObjLOD', 'GXLoadTexObj'))
NATIVE_TEXTURE_ABI = {name: GS_TEXTURE_TYPES[name] for name, _, _ in NATIVE_CALLS}
TEXTURE_UNITS = {**GS_TEXTURE_UNITS, THP_TEXTURE_UNIT: ('THPGXYuv2RgbDraw', THP_CALLS),
                 PARTICLE_UNIT: ('psDispMain', PARTICLE_CALLS), NATIVE_UNIT: ('set_state', NATIVE_CALLS)}
REFERENCE = re.compile(r'@(?:"(' + '|'.join(GS_TEXTURE_TYPES) + r')"|(' +
                       '|'.join(GS_TEXTURE_TYPES) + r')(?![-\w.$]))')


def texture_family_calls(unit, text):
    expected_owner, expected_calls = TEXTURE_UNITS[unit]
    expected = tuple((name, pointer) for name, pointer, _ in expected_calls)
    fields = {pointer: offset for _, pointer, offset in expected_calls}
    found_fields, found = set(), []
    owner = None
    for line in text.splitlines():
        definition = NAME.search(line) if line.startswith('define ') else None
        if definition:
            owner = definition[1].strip('"')
        if owner == expected_owner:
            for pointer, offset in fields.items():
                if re.fullmatch(r'  ' + re.escape(pointer) + ' = ' + offset, line):
                    found_fields.add(pointer)
        if line.startswith('declare '):
            continue
        for match in REFERENCE.finditer(line):
            argument = re.match(r'\(ptr noundef (%[-\w.$]+), ', line[match.end():])
            if owner != expected_owner or not argument:
                raise ValueError(f'{unit}: テクスチャー記述子の呼出位置が一致しません')
            found.append((match[1] or match[2], argument[1]))
    if tuple(found) != expected or found_fields != fields.keys():
        raise ValueError(f'{unit}: テクスチャー記述子のフィールドまたは呼出順が一致しません')
    if unit == NATIVE_UNIT:
        return {name: name for name, _ in expected}
    if unit == PARTICLE_UNIT:
        return {name: GUEST_TARGETS[name] for name, _ in expected}
    targets = THP_TEXTURE_TARGETS if unit == THP_TEXTURE_UNIT else GS_TEXTURE_TARGETS
    return {name: targets[name] for name, _ in expected}


def gs_texture_width_adapters(bridge_text=''):
    # 固定版のmipmapとパレット項目数は、SDK本来の幅に戻してから渡す。
    declarations, wrappers = [], []
    for name in WIDE_NAMES:
        target = GUEST_TARGETS[name]
        destination = GS_TEXTURE_TYPES[name]
        wide = GS_TEXTURE_TARGETS[name]
        existing = re.search(r'^declare .* @' + target + r'\([^\n]*$', bridge_text, re.M)
        if existing:
            if parse_signature(existing[0]) != (target, destination):
                raise ValueError('テクスチャーの型変換先が描画ABIと一致しません: ' + target)
        else:
            declarations.append(destination.declaration(target))
        wrappers.append(binding_ir(wide, GS_TEXTURE_CALL_ABI[wide], target, destination, integer_adaptation=True))
    return '\n'.join(declarations) + '\n\n' + '\n'.join(wrappers)
