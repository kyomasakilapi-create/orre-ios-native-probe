"""GC6E01の原作GX呼び出しを、照合済みの描画アーカイブの入口に限定する。"""
import hashlib
import json
import re
import subprocess

from adapt_metal_renderer import GC6E01_CLOCK_METRIC_SOURCE
from colosseum_gx_state import BYTE, VOID, WORD, STATE_TYPES, archive_symbol
from colosseum_gx_textures import (GS_TEXTURE_PROVIDER_ABI, GS_TEXTURE_TARGETS, NATIVE_TEXTURE_ABI, TEXTURE_CALL_ABI, TEXTURE_UNITS,
                                   THP_TEXTURE_ABI, gs_texture_width_adapters, texture_family_calls)
from colosseum_renderer_ir import compile_abi_sources
from function_providers import NAME
from symbol_bindings import Scalar, Signature, binding_ir, parse_signature


HALF = Scalar('i16', 'zeroext')
FLOAT = Scalar('float')
COPY_STATE = {
    'GXSetDispCopySrc': Signature(VOID, (HALF,) * 4),
    'GXSetDispCopyDst': Signature(VOID, (HALF,) * 2),
    'GXSetDispCopyYScale': Signature(WORD, (FLOAT,)),
    'GXSetCopyClamp': Signature(VOID, (WORD,)),
}
COPY_BRIDGE = {
    'GXCopyDisp': Signature(VOID, (Scalar('ptr'), BYTE)),
    'GXCopyTex': Signature(VOID, (Scalar('ptr'), BYTE)),
    'GXSetCopyClear': Signature(VOID, (WORD, WORD)),
    'GXSetCopyFilter': Signature(VOID, (BYTE, Scalar('ptr'), BYTE, Scalar('ptr'))),
}
COPY_TARGETS = {**{name: 'orre_sms_' + name for name in COPY_STATE},
                **{name: 'orre_gc6e01_' + name for name in COPY_BRIDGE}}
COPY_BRIDGE_ABI = {COPY_TARGETS[name]: signature for name, signature in COPY_BRIDGE.items()}
COPY_NATIVE_ABI = {
    'orre_sms_GXCopyDisp': COPY_BRIDGE['GXCopyDisp'],
    'GXCopyTex': COPY_BRIDGE['GXCopyTex'],
    'orre_sms_GXSetCopyClear': Signature(VOID, (Scalar('i64'), WORD)),
    'orre_sms_GXSetCopyFilter': COPY_BRIDGE['GXSetCopyFilter'],
}
DEPTH_UNIT = 'hsd_displayfunc'
DEPTH_IMAGE = 'HSD_EraseRect.depth_image'
DEPTH_ADDRESS = 0x10004CA8
DEPTH_SIZE = 128
DEPTH_MAP = 'orre_sms_GXMapDepthTextureGC6E01'
DEPTH_NATIVE_ABI = {
    'GXInitTexObj': Signature(VOID, (Scalar('ptr'), Scalar('ptr'), HALF, HALF, WORD, WORD, WORD, BYTE)),
    'GXLoadTexObj': Signature(VOID, (Scalar('ptr'), WORD)),
}
DEPTH_TARGETS = {'GXInitTexObj': 'orre_gc6e01_GXInitDepthTexture', 'GXLoadTexObj': 'orre_gc6e01_GXLoadDepthTexture'}
DEPTH_BRIDGE_ABI = {DEPTH_TARGETS[name]: signature for name, signature in DEPTH_NATIVE_ABI.items()}
VERTEX_ABI = {
    'GXBegin': Signature(VOID, (WORD, WORD, HALF)),
    'GXCallDisplayList': Signature(VOID, (Scalar('ptr'), WORD)),
    'GXClearVtxDesc': Signature(VOID, ()),
    'GXFlush': Signature(VOID, ()),
    'GXSetArray': Signature(VOID, (WORD, Scalar('ptr'), BYTE)),
    'GXSetVtxAttrFmt': Signature(VOID, (WORD, WORD, WORD, WORD, BYTE)),
    'GXSetVtxDesc': Signature(VOID, (WORD, WORD)),
}
VERTEX_TARGETS = {name: 'orre_sms_' + name for name in VERTEX_ABI}
ARRAY_POINTER_UNITS = frozenset(('game_gs_gfx_layer_exact_800D76A8', 'game_gs_gfx_layer_exact_800D7A70'))
ARRAY_LEGACY_DECLARATION = re.compile(r'^(declare (?:dso_local )?void @GXSetArray\(i32 noundef, )i32 noundef'
                                      r'(?=, i8 noundef zeroext\) #\d+$)', re.M)
THP_BEGIN_UNIT = 'dolphin_thp_THPDraw'
THP_BEGIN_TARGET = 'orre_gc6e01_GXBeginTHP'
THP_BEGIN_ABI = Signature(VOID, (BYTE, BYTE, HALF))
INDIRECT_CALLS = {
    'fn_800BBC7C': ('GXSetTevIndWarp', (WORD, BYTE, BYTE, BYTE, BYTE), (WORD, WORD, BYTE, BYTE, WORD)),
    'fn_800BBCE0': ('GXSetTevIndTile', (WORD, BYTE) + (HALF,) * 4 + (BYTE,) * 4,
                    (WORD, WORD) + (HALF,) * 4 + (WORD,) * 4),
    'fn_800BBE8C': ('GXSetTevIndBumpST', (WORD, BYTE, BYTE), (WORD,) * 3),
    'fn_800BBF98': ('GXSetTevIndBumpXYZ', (WORD, BYTE, BYTE), (WORD,) * 3),
    'fn_800BBFDC': ('GXSetTevIndRepeat', (WORD,), (WORD,)),
}
INDIRECT_TARGETS = {name: 'orre_gc6e01_' + group[0] for name, group in INDIRECT_CALLS.items()}
INDIRECT_ABI = {INDIRECT_TARGETS[name]: Signature(VOID, group[1]) for name, group in INDIRECT_CALLS.items()}
INDIRECT_NATIVE_ABI = {target: Signature(VOID, args) for target, _, args in INDIRECT_CALLS.values()}
EXACT = {
    'GXEnableTexOffsets': Signature(VOID, (WORD, BYTE, BYTE)),
    'GXSetClipMode': Signature(VOID, (WORD,)),
    'GXClearGPMetric': Signature(VOID, ()),
    'GXReadGP0Metric': Signature(WORD, ()),
    'GXInvalidateTexAll': Signature(VOID, ()),
    'GXInvalidateVtxCache': Signature(VOID, ()),
    'GXSetAlphaCompare': Signature(VOID, (WORD, BYTE, WORD, WORD, BYTE)),
    'GXSetBlendMode': Signature(VOID, (WORD,) * 4),
    'GXSetCullMode': Signature(VOID, (WORD,)),
    'GXSetCurrentMtx': Signature(VOID, (WORD,)),
    'GXSetDstAlpha': Signature(VOID, (BYTE, BYTE)),
    'GXSetFieldMode': Signature(VOID, (BYTE, BYTE)),
    'GXSetNumChans': Signature(VOID, (BYTE,)),
    'GXSetNumTevStages': Signature(VOID, (BYTE,)),
    'GXSetNumTexGens': Signature(VOID, (BYTE,)),
    'GXSetPixelFmt': Signature(VOID, (WORD, WORD)),
    'GXSetScissor': Signature(VOID, (WORD,) * 4),
    'GXSetTevDirect': Signature(VOID, (WORD,)),
    'GXSetTevKAlphaSel': Signature(VOID, (WORD, WORD)),
    'GXSetTevKColorSel': Signature(VOID, (WORD, WORD)),
    'GXSetTevOp': Signature(VOID, (WORD, WORD)),
    'GXSetTevSwapMode': Signature(VOID, (WORD,) * 3),
    'GXSetTevSwapModeTable': Signature(VOID, (WORD,) * 5),
    'GXSetTexCopyDst': Signature(VOID, (HALF, HALF, WORD, BYTE)),
    'GXSetTexCopySrc': Signature(VOID, (HALF,) * 4),
    'GXSetViewport': Signature(VOID, (FLOAT,) * 6),
    'GXSetViewportJitter': Signature(VOID, (FLOAT,) * 6 + (WORD,)),
    'GXGetYScaleFactor': Signature(FLOAT, (HALF, HALF)),
    'GXGetTexBufferSize': Signature(WORD, (HALF, HALF, WORD, BYTE, BYTE)),
    'GXSetZTexture': Signature(VOID, (WORD,) * 3),
    **{COPY_TARGETS[name]: signature for name, signature in COPY_STATE.items()},
    **{VERTEX_TARGETS[name]: signature for name, signature in VERTEX_ABI.items()},
}
# 既存の幅変換を経た呼び出しも、原作IRから実関数までの型をもう一度照合する。
ALLOWED = {**EXACT, **{archive_symbol(name): Signature(VOID, native)
                      for name, (native, _) in STATE_TYPES.items()}}
GUEST_RENDER_ABI = {
    **dict.fromkeys(('GXSetTevKColor', 'GXSetChanAmbColor', 'GXSetChanMatColor', 'GXSetTevColor'),
                    Signature(VOID, (WORD, WORD))),
    'GXSetTevColorS10': Signature(VOID, (WORD, Scalar('i64'))),
    'GXSetFog': Signature(VOID, (WORD,) + (FLOAT,) * 4 + (WORD,)),
    'GXInitTexObjCI': Signature(VOID, (Scalar('ptr'), Scalar('ptr'), HALF, HALF, WORD, WORD, WORD, BYTE, WORD)),
}
COLOR_TARGETS = {name: 'orre_xd_' + name for name in GUEST_RENDER_ABI}
COLOR_ABI = {COLOR_TARGETS[name]: signature for name, signature in GUEST_RENDER_ABI.items()}
FOG_NATIVE_ABI = {
    'GXInitFogAdjTable': Signature(VOID, (Scalar('ptr'), HALF, Scalar('ptr'))),
    'GXSetFogRangeAdj': Signature(VOID, (BYTE, HALF, Scalar('ptr'))),
}
FOG_TARGETS = {name: 'orre_gc6e01_' + name for name in FOG_NATIVE_ABI}
FOG_BRIDGE_ABI = {FOG_TARGETS[name]: signature for name, signature in FOG_NATIVE_ABI.items()}
METRIC_TARGETS = {'fn_800BE30C': 'GXClearGPMetric', 'fn_800BE31C': 'GXReadGP0Metric'}
METRIC_UNITS = {'fn_800BE30C': 'game_gapp_exact_80101B90', 'fn_800BE31C': 'game_gapp_exact_80101B34'}
ARCHIVE_ABI = {**ALLOWED, **COPY_NATIVE_ABI, **DEPTH_NATIVE_ABI, **GS_TEXTURE_PROVIDER_ABI,
               **COLOR_ABI, **INDIRECT_NATIVE_ABI, **FOG_NATIVE_ABI, **NATIVE_TEXTURE_ABI}
GAME_CALLS = {**ALLOWED, **COPY_BRIDGE_ABI, THP_BEGIN_TARGET: THP_BEGIN_ABI}
PIXEL_SYNC = 'GXPixModeSync'
PIXEL_SYNC_TARGET = 'orre_sms_GXPixModeSyncGC6E01'
PIXEL_SYNC_ABI = Signature(VOID, ())
GP_METRIC = 'fn_800BD91C'
GP_METRIC_UNIT = 'game_gapp_exact_80101FB8'
GP_METRIC_OWNER = 'fn_80101FB8'
GP_METRIC_TARGET = 'orre_sms_GXSetClockMetricGC6E01'
GP_METRIC_ABI = Signature(VOID, (WORD, WORD))
DRAW_CALLBACK = 'GXSetDrawDoneCallback'
DRAW_UNIT = 'hsd_video'
SYNC_CALLBACK = 'GXSetDrawSyncCallback'
SYNC_SET = 'GXSetDrawSync'
DRAW_FIXED_UNITS = {DRAW_CALLBACK: DRAW_UNIT, SYNC_CALLBACK: 'game_gapp_exact_80101FB8',
                    SYNC_SET: 'game_gapp_exact_80101B90'}
DRAW_ABI = {
    DRAW_CALLBACK: Signature(VOID, (Scalar('ptr'),)),
    SYNC_CALLBACK: Signature(Scalar('ptr'), (Scalar('ptr'),)),
    SYNC_SET: Signature(VOID, (WORD,)),
    **dict.fromkeys(('GXSetDrawDone', 'GXWaitDrawDone', 'GXDrawDone'), Signature(VOID, ())),
}
DRAW_TARGETS = {name: 'orre_gc6e01_' + name for name in DRAW_ABI}
DRAW_BRIDGE_ABI = {DRAW_TARGETS[name]: signature for name, signature in DRAW_ABI.items()}
DRAW_RENDERER_ABI = {
    'orre_sms_GXObserveDrawDoneGC6E01': Signature(VOID, (Scalar('ptr'),)),
    'orre_sms_GXIssueDrawDoneGC6E01': Signature(VOID, ()),
    'orre_sms_GXObserveDrawSyncGC6E01': Signature(VOID, (Scalar('ptr'),)),
    'orre_sms_GXIssueDrawSyncGC6E01': Signature(VOID, (HALF,)),
    'orre_sms_GXCreateDrawFenceGC6E01': Signature(Scalar('ptr'), ()),
    'orre_sms_GXPollDrawFenceGC6E01': Signature(WORD, (Scalar('ptr'),)),
    'orre_sms_GXDestroyDrawFenceGC6E01': Signature(VOID, (Scalar('ptr'),)),
}
DRAW_REQUIRED_EXPORTS = DRAW_RENDERER_ABI.keys() | {'orre_sms_GXFlush'}
GX = (r'(?:(?:orre_sms_|orre_xd_|orre_gc6e01_)?GX(?!PC_)[A-Za-z]\w*|__GXinBegin|' +
      GP_METRIC + '|' + '|'.join((*INDIRECT_CALLS, *METRIC_TARGETS)) + ')')
REFERENCE = re.compile(r'@(?:"(' + GX + r')"|(' + GX + r')(?![-\w.$]))')
LINK_SYMBOL = re.compile(r'_' + GX)
LOCAL = re.compile(r'\b(?:internal|private)\b')
UNSAFE_LINKAGE = re.compile(r'\b(?:weak|linkonce|available_externally|hidden|protected)\w*\b')
UNBOUND = 'orre_gc6e01_unbound_'


def referenced_symbol(match):
    return match[1] or match[2]


def archive_digest(archive):
    with archive.open('rb') as handle:
        return hashlib.file_digest(handle, 'sha256').hexdigest()


def gx_symbols(paths, flags):
    command = ['xcrun', '--sdk', 'iphoneos', 'nm', '-arch', 'arm64', flags]
    symbols = set()
    # 全原作単位を一度に引数へ渡すと、ホストの引数長を超えることがある。
    for start in range(0, len(paths), 64):
        output = subprocess.check_output([*command, *paths[start:start + 64]], text=True)
        symbols.update(line[1:] for raw in output.splitlines() if LINK_SYMBOL.fullmatch(line := raw.strip()))
    return symbols


def check_provider_signatures(text, expected=ARCHIVE_ABI):
    verified = set()
    for line in text.splitlines():
        if not line.startswith('define ') or not (match := NAME.search(line)):
            continue
        name = match[1].strip('"')
        if name not in expected:
            continue
        prefix = line[:match.start()]
        if (name in verified or LOCAL.search(prefix) or UNSAFE_LINKAGE.search(prefix) or
                parse_signature(line) != (name, expected[name])):
            raise ValueError('固定GX描画提供元のABIが一致しません: ' + name)
        verified.add(name)
    if verified != expected.keys():
        raise ValueError('固定GX描画提供元が不足しています: ' + ', '.join(sorted(expected.keys() - verified)))


def check_copy_bridge(text, depth=False):
    expected = {**COPY_BRIDGE_ABI, **DEPTH_BRIDGE_ABI} if depth else COPY_BRIDGE_ABI
    native_abi = {**COPY_NATIVE_ABI, **DEPTH_NATIVE_ABI,
                  DEPTH_MAP: Signature(VOID, (Scalar('ptr'),))} if depth else COPY_NATIVE_ABI
    bridge = {**{name: COPY_TARGETS[name.removeprefix('orre_sms_')] for name in COPY_NATIVE_ABI},
              **DEPTH_TARGETS, DEPTH_MAP: DEPTH_TARGETS['GXInitTexObj']}
    check_provider_signatures(text, expected)
    targets = []
    owner = None
    for line in text.splitlines():
        if not (match := NAME.search(line)):
            continue
        if line.startswith('define '):
            owner = match[1].strip('"')
        if match[1] not in native_abi:
            continue
        name, signature = parse_signature(line)
        if signature != native_abi[name]:
            raise ValueError('表示コピーの橋渡しが描画ABIと一致しません: ' + name)
        if not line.startswith('declare '):
            if owner != bridge[name] or not re.search(r'\bcall\b', line[:match.start()]):
                raise ValueError('表示コピーの橋渡し先が一致しません: ' + name)
            targets.append(name)
    if sorted(targets) != sorted(native_abi):
        raise ValueError('表示コピーの橋渡し先が一致しません')


def check_depth_texture_calls(text):
    owner, calls = None, []
    for line in text.splitlines():
        definition = NAME.search(line) if line.startswith('define ') else None
        if definition:
            owner = definition[1].strip('"')
        for match in REFERENCE.finditer(line):
            name = referenced_symbol(match)
            if name not in DEPTH_TARGETS or line.startswith('declare '):
                continue
            if owner != 'HSD_EraseRect' or not re.match(r'\(ptr noundef %texobj, ', line[match.end():]):
                raise ValueError('固定版HSD深度テクスチャーの呼出位置が一致しません')
            calls.append(name)
    if calls != list(DEPTH_TARGETS):
        raise ValueError('固定版HSD深度テクスチャーの初期化と読み込みの順序が一致しません')


def gate_unit(unit, text, exports):
    references, local = [], set()
    pixel_sync = PIXEL_SYNC_TARGET in exports
    targets = {**COPY_TARGETS, **VERTEX_TARGETS}
    if pixel_sync:
        targets[PIXEL_SYNC] = PIXEL_SYNC_TARGET
    if unit == THP_BEGIN_UNIT:
        targets['GXBegin'] = THP_BEGIN_TARGET
    if unit in ARRAY_POINTER_UNITS and VERTEX_TARGETS['GXSetArray'] in exports:
        # Guest pointer rewriting fixed both call operands. Match their declarations to the calls.
        text, declarations = ARRAY_LEGACY_DECLARATION.subn(r'\g<1>ptr', text)
        if declarations != 1:
            raise ValueError(f'{unit}: 固定版の頂点配列の宣言が一致しません')
    allowed_calls = {**GAME_CALLS, PIXEL_SYNC_TARGET: PIXEL_SYNC_ABI} if pixel_sync else GAME_CALLS
    gp_metric = GP_METRIC_TARGET in exports
    if gp_metric:
        targets = {**targets, GP_METRIC: GP_METRIC_TARGET}
        allowed_calls = {**allowed_calls, GP_METRIC_TARGET: GP_METRIC_ABI}
    targets.update({name: target for name, target in COLOR_TARGETS.items() if target in exports})
    targets.update({name: target for name, target in METRIC_TARGETS.items() if target in exports})
    if FOG_NATIVE_ABI.keys() <= exports:
        targets.update(FOG_TARGETS)
    allowed_calls = {**allowed_calls, **COLOR_ABI, **FOG_BRIDGE_ABI}
    if INDIRECT_TARGETS.keys() & set(referenced_symbol(match) for match in REFERENCE.finditer(text)):
        if unit != 'game_gs_gfx_layer_candidate_800D923C':
            raise ValueError(f'{unit}: 間接テクスチャの固定版描画入口の参照元が一致しません')
        targets.update(INDIRECT_TARGETS)
        allowed_calls.update(INDIRECT_ABI)
    if DRAW_REQUIRED_EXPORTS <= exports:
        targets = {**targets, **DRAW_TARGETS}
        allowed_calls = {**allowed_calls, **DRAW_BRIDGE_ABI}
    if unit == DEPTH_UNIT and DEPTH_MAP in exports:
        check_depth_texture_calls(text)
        targets = {**targets, **DEPTH_TARGETS}
        allowed_calls = {**allowed_calls, **DEPTH_BRIDGE_ABI}
    if unit in TEXTURE_UNITS and GS_TEXTURE_PROVIDER_ABI.keys() <= exports:
        texture_targets = texture_family_calls(unit, text)
        targets = {**targets, **texture_targets}
        selected = {**GS_TEXTURE_PROVIDER_ABI, **TEXTURE_CALL_ABI, **NATIVE_TEXTURE_ABI}
        allowed_calls.update({name: selected[name] for name in texture_targets.values()})
    relevant = exports | targets.keys()
    owner, metric_calls = None, 0
    for line in text.splitlines():
        definition = NAME.search(line) if line.startswith('define ') else None
        if definition:
            owner = definition[1].strip('"')
        for match in REFERENCE.finditer(line):
            name = referenced_symbol(match)
            if name not in relevant:
                continue
            prefix = line[:match.start()]
            if gp_metric and name in (GP_METRIC, GP_METRIC_TARGET):
                if name != GP_METRIC or unit != GP_METRIC_UNIT:
                    raise ValueError(f'{unit}: 固定版のGP計測設定の参照元が一致しません')
                if not line.startswith('declare '):
                    if (owner != GP_METRIC_OWNER or not re.search(r'\bcall\s+void\s*$', prefix) or
                            not re.match(r'\(i32(?: noundef)? 34, i32(?: noundef)? 22\)', line[match.end():])):
                        raise ValueError(f'{unit}: 固定版のGP計測設定の呼出位置または選択値が一致しません')
                    metric_calls += 1
            if definition and definition.start() == match.start():
                if LOCAL.search(prefix):
                    local.add(name)
                else:
                    raise ValueError(f'{unit}: 原作と描画アーカイブの定義が重複しています: {name}')
            elif not prefix.strip() and line[match.end():].startswith(' = '):
                declaration = line[match.end() + 3:]
                if LOCAL.match(declaration):
                    local.add(name)
                elif not declaration.startswith('external '):
                    raise ValueError(f'{unit}: 原作と描画アーカイブの定義が重複しています: {name}')
            references.append((name, line, match))

    if gp_metric and unit == GP_METRIC_UNIT and metric_calls != 1:
        raise ValueError(f'{unit}: 固定版のGP計測設定の呼出件数が一致しません')
    checked, blocked, renamed = set(), set(), {}
    for name, line, match in references:
        if name in local:
            continue
        target = targets.get(name, name)
        if target not in allowed_calls:
            blocked.add(name)
            renamed[name] = UNBOUND + name
            continue
        if name in METRIC_UNITS and unit != METRIC_UNITS[name]:
            raise ValueError(f'{unit}: 固定版のGP計測呼出位置が一致しません')
        if name in DRAW_FIXED_UNITS and unit != DRAW_FIXED_UNITS[name]:
            raise ValueError(f'{unit}: 固定版の描画完了コールバック登録位置が一致しません')
        if (not line[match.end():].startswith('(') or
                not (line.startswith('declare ') or re.search(r'\bcall\b', line[:match.start()])) or
                parse_signature(line) != (name, allowed_calls[target])):
            raise ValueError(f'{unit}: 原作GX呼び出しのABIが一致しません: {name}')
        checked.add(target)
        if target != name:
            renamed[name] = target

    if renamed:
        def rename(match):
            name = referenced_symbol(match)
            return '@' + renamed[name] if name in renamed else match[0]
        text = REFERENCE.sub(rename, text)
    return text, checked, blocked


def build_gx_archive_providers(units, native, port, output, clang, headers, cxx_headers, archive):
    """型の違う原作参照を隔離し、書き換えた単位だけを返す。"""
    work = output / 'gx-archive-gate'
    work.mkdir(exist_ok=True)
    digest = archive_digest(archive)
    exports = gx_symbols([archive], '-gUj')
    gp_metric = GP_METRIC_TARGET in exports
    source = port / 'ext/sms_gx/src/gx_api.cpp'
    check_source = work / 'gx_api_with_guest_texture.cpp'
    source_check = f'#include "{source}"\n#include "xd_texture_objects.inc"\n#include "xd_color_abi.inc"\n'
    if gp_metric:
        source_check += GC6E01_CLOCK_METRIC_SOURCE
    check_source.write_text(source_check, encoding='utf-8')
    bridge = native / 'renderer-check/colosseum_gx_copy.cpp'
    (_, ir), (_, bridge_ir) = compile_abi_sources(native, port, work, clang, headers, cxx_headers, (check_source, bridge))
    expected_renderer = {**ARCHIVE_ABI, GP_METRIC_TARGET: GP_METRIC_ABI} if gp_metric else ARCHIVE_ABI
    check_provider_signatures(ir.read_text(encoding='utf-8'), expected_renderer)
    bridge_text = bridge_ir.read_text(encoding='utf-8')
    check_copy_bridge(bridge_text, depth=True)
    check_provider_signatures(bridge_text, {**THP_TEXTURE_ABI, **FOG_BRIDGE_ABI})
    begin_target = VERTEX_TARGETS['GXBegin']
    begin_provider = VERTEX_ABI['GXBegin']
    # THP's movie quad passes two unsigned bytes where the renderer expects SDK enums.
    begin_bridge = binding_ir(THP_BEGIN_TARGET, THP_BEGIN_ABI, begin_target, begin_provider,
                              integer_adaptation=True)
    indirect_bridges = []
    for name, (target, source_arguments, target_arguments) in INDIRECT_CALLS.items():
        incoming, provider = Signature(VOID, source_arguments), Signature(VOID, target_arguments)
        indirect_bridges.extend((provider.declaration(target),
                                 binding_ir(INDIRECT_TARGETS[name], incoming, target, provider,
                                            integer_adaptation=True)))
    bridge_ir.write_text(bridge_text + '\n' + gs_texture_width_adapters(bridge_text) + '\n' +
                         begin_provider.declaration(begin_target) + '\n' + begin_bridge + '\n' +
                         '\n'.join(indirect_bridges), encoding='utf-8')
    if (expected_renderer.keys() | {DEPTH_MAP}) - exports:
        raise ValueError('描画アーカイブの照合済みGX関数が不足しています')
    if DRAW_RENDERER_ABI.keys() & exports and DRAW_REQUIRED_EXPORTS - exports:
        raise ValueError('描画アーカイブの完了フェンス提供元が不足しています')
    draw_enabled = DRAW_REQUIRED_EXPORTS <= exports
    extra = json.loads((output.parent / 'native-ios-colosseum-extra/plan.json').read_bytes())
    if (extra['modules'][DEPTH_UNIT]['data'].get(DEPTH_IMAGE) != DEPTH_ADDRESS or
            DEPTH_ADDRESS + DEPTH_SIZE > extra['base'] + extra['size']):
        raise ValueError('固定版HSD深度テクスチャーの追加データ配置が一致しません')

    command = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
               '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c']
    replacements, checked, blocked = {}, set(), set()
    for unit, (path, expected) in units.items():
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f'{unit}: GXアーカイブ接続前のIRのハッシュが一致しません')
        original = data.decode('utf-8')
        updated, direct, pending = gate_unit(unit, original, exports)
        checked.update(direct)
        blocked.update(pending)
        if updated != original:
            ir, obj = work / (unit + '.ll'), work / (unit + '.o')
            ir.write_text(updated, encoding='utf-8')
            subprocess.run([*command, ir, '-o', obj], check=True)
            replacements[unit] = obj
    expected = EXACT.keys() | COPY_BRIDGE_ABI.keys() | DEPTH_BRIDGE_ABI.keys() | TEXTURE_CALL_ABI.keys() | {THP_BEGIN_TARGET}
    if PIXEL_SYNC_TARGET in exports:
        expected.add(PIXEL_SYNC_TARGET)
    if gp_metric:
        expected.add(GP_METRIC_TARGET)
    expected.update(COLOR_ABI.keys() & exports)
    expected.update(INDIRECT_ABI)
    expected.update(FOG_BRIDGE_ABI)
    expected.update(NATIVE_TEXTURE_ABI)
    bridges = [bridge_ir.with_suffix('.o')]
    if draw_enabled:
        expected.update(DRAW_BRIDGE_ABI)
        draw = native / 'renderer-check/colosseum_draw_done.cpp'
        (_, draw_ir), = compile_abi_sources(native, port, work, clang, headers, cxx_headers, (draw,))
        draw_text = draw_ir.read_text(encoding='utf-8')
        check_provider_signatures(draw_text, DRAW_BRIDGE_ABI)
        declarations = {name: signature for line in draw_text.splitlines() if line.startswith('declare ') and
                        (match := NAME.search(line)) and match[1] in DRAW_RENDERER_ABI
                        for name, signature in (parse_signature(line),)}
        if declarations != DRAW_RENDERER_ABI:
            raise ValueError('描画完了フェンスの呼出先のABIが一致しません')
        draw_object = draw_ir.with_suffix('.o')
        subprocess.run([*command, draw_ir, '-o', draw_object], check=True)
        bridges.append(draw_object)
    if missing := expected - checked:
        raise ValueError('固定版GC6E01の照合対象GX呼び出しが不足しています: ' + ', '.join(sorted(missing)))
    subprocess.run([*command, bridge_ir, '-o', bridges[0]], check=True)
    return replacements, bridges, {'archive_sha256': digest, 'checked_gx_imports': sorted(checked),
                                  'quarantined_gx_imports': sorted(blocked), 'rewritten_units': sorted(replacements)}


def verify_archive_imports(objects, archive, report):
    """原作由来オブジェクトのGX参照を最終リンクの直前に照合する。"""
    if archive_digest(archive) != report['archive_sha256']:
        raise ValueError('GX呼び出しの照合後に描画アーカイブが変更されました')
    exports = gx_symbols([archive], '-gUj')
    incoming = gx_symbols(list(objects), '-uj')
    targets = COPY_TARGETS.keys() | GS_TEXTURE_TARGETS.keys() | VERTEX_TARGETS.keys() | {THP_BEGIN_TARGET}
    checked = set(report.get('checked_gx_imports', ()))
    allowed = ALLOWED.keys() | ((GS_TEXTURE_PROVIDER_ABI.keys() | NATIVE_TEXTURE_ABI.keys()) & checked)
    targets.update(COLOR_TARGETS)
    targets.update(METRIC_TARGETS)
    targets.update(FOG_BRIDGE_ABI)
    targets.update(INDIRECT_TARGETS)
    targets.update(INDIRECT_ABI)
    targets.update(INDIRECT_NATIVE_ABI)
    allowed.update((COLOR_ABI.keys() | INDIRECT_ABI.keys() | FOG_BRIDGE_ABI.keys()) & checked)
    if THP_BEGIN_TARGET in report.get('checked_gx_imports', ()):
        allowed.add(THP_BEGIN_TARGET)
    if PIXEL_SYNC_TARGET in exports:
        targets.add(PIXEL_SYNC)
        if PIXEL_SYNC_TARGET in report['checked_gx_imports']:
            allowed.add(PIXEL_SYNC_TARGET)
    if GP_METRIC_TARGET in exports:
        targets.add(GP_METRIC)
        if GP_METRIC_TARGET in report['checked_gx_imports']:
            allowed.add(GP_METRIC_TARGET)
    targets.update(DRAW_BRIDGE_ABI)
    if DRAW_REQUIRED_EXPORTS <= exports:
        targets.update(DRAW_TARGETS)
        allowed.update(DRAW_BRIDGE_ABI.keys() & set(report['checked_gx_imports']))
    bypasses = (incoming & (exports | targets)) - allowed
    if bypasses:
        raise ValueError('照合を経ない原作GX参照があります: ' + ', '.join(sorted(bypasses)))
