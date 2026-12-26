"""固定版GC6E01の投影行列を共有のビッグエンディアン橋渡しへ接続する。"""
import hashlib
import re

from extra_data import replace_symbols
from symbol_bindings import Scalar, Signature, parse_signature


PROJECTIONS = {'C_MTXFrustum': 6, 'C_MTXOrtho': 6, 'C_MTXPerspective': 4}
LEGACY_PROJECTIONS = ('C_MTXOrtho', 'C_MTXPerspective')
LEGACY_UNIT = 'game_gs_math_mtx44'
MATRIX_SOURCE_SHA256 = '068cc2e0d5f61e6d46cd03cc3b896fe78842cd5809dcdfbd55c395fb464c1c8a'


def projection_signature(argument, floats):
    return Signature(Scalar('void'), (Scalar(argument), *(Scalar('float'),) * floats))


def normalize_projection_abi(unit, text):
    if unit != LEGACY_UNIT:
        return text
    for name in LEGACY_PROJECTIONS:
        signature = projection_signature('ptr', PROJECTIONS[name])
        calls = [line for line in text.splitlines() if re.search(r'\bcall void @' + name + r'\(', line)]
        if len(calls) != 1 or parse_signature(calls[0]) != (name, signature):
            raise ValueError('GC6E01の投影行列の呼び出しABIが一致しません: ' + name)
        pattern = r'^(declare dso_local void @' + name + r')\(\)( #\d+)$'
        arguments = ', '.join(arg.kind for arg in signature.arguments)
        text, count = re.subn(pattern, lambda match: f'{match[1]}({arguments}){match[2]}', text, flags=re.M)
        if count != 1:
            raise ValueError('GC6E01の投影行列の旧宣言を確認できません: ' + name)
    return text


G1_MATRICES = frozenset("""
C_MTXLightFrustum C_MTXLightOrtho C_MTXLightPerspective C_MTXLookAt C_QUATRotAxisRad
PSMTXIdentity PSMTXInverse PSMTXScaleApply PSMTXTranspose PSMTXTrans PSMTXTransApply PSQUATMultiply PSVECSquareDistance
PSMTXConcat PSMTXCopy PSMTXMultVec PSMTXMultVecSR PSMTXQuat PSMTXRotAxisRad PSMTXRotRad PSMTXScale
PSVECAdd PSVECCrossProduct PSVECDistance PSVECDotProduct PSVECMag PSVECNormalize PSVECScale PSVECSquareMag PSVECSubtract
""".split())

VEC_COLLISION_UNIT = 'game_GScolsys2Util'
VEC_COLLISION_ALIASES = {
    'PSVECSubtract__c1': 'PSVECSubtract',
    'PSVECScale__c134': 'PSVECScale',
    'PSVECScale__c325': 'PSVECScale',
    'PSVECAdd__c236': 'PSVECAdd',
    'PSVECAdd__c410': 'PSVECAdd',
}


def normalize_collision_vectors(text):
    duplicates = set()
    lines = text.splitlines(keepends=True)
    for alias, target in VEC_COLLISION_ALIASES.items():
        tail = Scalar('float' if target == 'PSVECScale' else 'ptr')
        signature = Signature(Scalar('void'), (Scalar('ptr'), Scalar('ptr'), tail))
        references = [line for line in lines if f'@{alias}(' in line]
        declarations = [line for line in references if line.startswith('declare ')]
        if (len(references) != 2 or len(declarations) != 1 or
                any(parse_signature(line) != (alias, signature) for line in references) or
                lines.count(declarations[0].replace(f'@{alias}(', f'@{target}(')) != 1):
            raise ValueError('GC6E01の衝突判定のベクトルABIが一致しません: ' + alias)
        duplicates.add(declarations[0])
    return replace_symbols(''.join(line for line in lines if line not in duplicates), VEC_COLLISION_ALIASES)


def normalize_vector_declarations(unit, text):
    if unit != 'game_gs_math_vec':
        return text
    for name, count in (('PSVECDistance', 2), ('PSVECDotProduct', 2), ('PSVECMag', 1), ('PSVECSquareDistance', 2)):
        signature = Signature(Scalar('float'), (Scalar('ptr'),) * count)
        reference = f'@{name}('
        calls = [line for line in text.splitlines() if reference in line and 'call float ' in line]
        if len(calls) != 1 or parse_signature(calls[0]) != (name, signature):
            raise ValueError('GC6E01のベクトル関数の呼び出しABIが一致しません: ' + name)
        text, changed = re.subn(r'^declare dso_local void @' + name + r'\(\)( #\d+)$',
                                lambda m: signature.declaration(name) + m[1], text, flags=re.M)
        if changed != 1:
            raise ValueError('GC6E01のベクトル関数の旧宣言が一致しません: ' + name)
    return text


INVERSE_VOID_UNITS = frozenset(('game_gs_math_mtx', 'game_gs_model_parse', 'game_psdisp'))


def normalize_inverse_calls(unit, text):
    target = 'PSMTXInverse'
    signature = Signature(Scalar('void'), (Scalar('ptr'),) * 2)
    references = [line for line in text.splitlines() if '@' + target + '(' in line]
    if not references or sum(line.startswith('declare ') for line in references) != 1 or any(
            parse_signature(line) != (target, signature) or
            not (line.startswith('declare ') or line.lstrip().startswith('call void '))
            for line in references):
        raise ValueError(f'{unit}: 戻り値を使わないPSMTXInverseの呼び出しが一致しません')
    return text.replace('@PSMTXInverse(', '@orre_gc6e01_PSMTXInverse_void(')


def projection_provider(source, output, *, g1=False):
    data = source.read_bytes()
    if hashlib.sha256(data).hexdigest() != MATRIX_SOURCE_SHA256:
        raise ValueError('固定版の行列ソースのSHA256が一致しません')
    text = data.decode('utf-8')
    _, projection = text.split('static void st44(')
    projection, _ = projection.split('void C_MTXLightFrustum(')
    names = set(re.findall(r'^void (C_MTX\w+)\(', projection, re.M))
    if names != PROJECTIONS.keys():
        raise ValueError('固定版の投影行列の提供元が一致しません')
    body = '#include <math.h>\ntypedef f32 M44[4][4];\nstatic void st44(' + projection
    if g1:
        body = text.split('/* C_ names the game may call:', 1)[0]
        names = set(re.findall(r'^(?:void|u32|f32) ((?:PS|C_)\w+)\(', body, re.M))
        if not G1_MATRICES <= names:
            raise ValueError('固定版のG1行列・ベクトルの提供元が一致しません')
    # XD固有の画角変更は固定版の条件分岐で無効化し、起動時の表示に不要なログも外す。
    body, count = re.subn(r'^    static int dbg;[^\n]*\bcolo_log\([^\n]*\);\n', '', body, flags=re.M)
    if count != 1 or 'colo_log' in body:
        raise ValueError('固定版の投影行列のログを一意に確認できません')
    renames = ''.join(f'#define {name} orre_mtx_{name}\n' for name in sorted(names))
    output.write_text(renames + body, encoding='utf-8')
    return output


def check_projection_provider(bridge, provider):
    for name, floats in PROJECTIONS.items():
        target = 'orre_mtx_' + name
        signature = projection_signature('i32', floats)
        for text, kind in ((bridge, 'declare'), (provider, 'define')):
            entries = [line for line in text.splitlines() if line.startswith(kind + ' ') and f'@{target}(' in line]
            if len(entries) != 1 or parse_signature(entries[0]) != (target, signature):
                raise ValueError('投影行列の橋渡しと固定版の提供ABIが一致しません: ' + name)


def check_g1_matrix_provider(bridge, provider):
    declarations = dict(parse_signature(line) for line in bridge.splitlines()
                        if line.startswith('declare ') and '@orre_mtx_' in line)
    definitions = dict(parse_signature(line) for line in provider.splitlines()
                       if line.startswith('define ') and '@orre_mtx_' in line)
    if declarations.keys() != {'orre_mtx_' + name for name in G1_MATRICES | PROJECTIONS.keys()}:
        raise ValueError('G1の行列・ベクトルの橋渡し関数が一致しません')
    for name, signature in declarations.items():
        if definitions.get(name) != signature:
            raise ValueError('G1の行列・ベクトルの橋渡しABIが一致しません: ' + name)
