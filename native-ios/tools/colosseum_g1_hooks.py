"""Select the fixed port's stock game when optional mod packages are absent."""
import re

from function_providers import FUNCTION, NAME


GAPP_UNIT = 'game_gs_gapp'
GAPP_LOOPS = ('GSgappUpdate', 'gappBackgroundCallback', 'gappVSyncCallback')
GAPP_DEFINITION = 'declare void @orre_gc6e01_gapp_dispatch(ptr, i32, ptr)'
GAPP_CALL = re.compile(
    r'^  (%[-.\w]+) = call ptr @colo_fn\(ptr (%[-.\w]+)\)\n'
    r'  call void \1\((i32 noundef %[-.\w]+), (ptr noundef %[-.\w]+)\)( #\d+)$', re.M)


def bind_gapp_dispatch(text):
    owners = {NAME.search(match[0])[1]: match[0] for match in FUNCTION.finditer(text)}
    if not set(GAPP_LOOPS) <= owners.keys() or GAPP_DEFINITION in text:
        raise ValueError('GC6E01のGSgapp実行箇所を確認できません')
    for name in GAPP_LOOPS:
        owner = owners[name]
        calls = list(GAPP_CALL.finditer(owner))
        if len(calls) != 1:
            raise ValueError(f'GC6E01の{name}コールバックの旧呼出しと一致しません')
        body = GAPP_CALL.sub(r'  call void @orre_gc6e01_gapp_dispatch(ptr \2, \3, \4)\5', owner)
        if '@colo_fn(' in body or re.search(re.escape(calls[0][1]) + r'(?![-.\w])', body):
            raise ValueError(f'GC6E01の{name}で変換後も旧呼出しの値が使われています')
        text = text.replace(owner, body, 1)
    return text + '\n' + GAPP_DEFINITION + '\n'


def bind_gapp_retrace(text):
    # fn_800D30A0 stores a guest function word in the GSgfx object.
    from colosseum_boot_callbacks import function_body, registration_targets

    before = function_body(text, 'GSgappInit')
    name = 'fn_800D30A0'
    target = 0x800FEBA0
    if registration_targets(before, name, 0) != (target,):
        raise ValueError('GC6E01のGSgapp再走査を登録するゲスト番地が一致しません')
    after, calls = re.subn(r'^( +call void @fn_800D30A0\()ptr noundef %[-.\w]+(\) #\d+)$',
                           lambda match: f'{match[1]}i32 noundef {target}{match[2]}', before, flags=re.M)
    text, declarations = re.subn(r'^(declare dso_local void @fn_800D30A0\()ptr noundef(\) #\d+)$',
                                 r'\1i32 noundef\2', text, flags=re.M)
    if (calls, declarations) != (1, 1):
        raise ValueError('GC6E01のGSgapp再走査の呼出ABIが一致しません')
    return text.replace(before, after, 1)


OPTIONAL_HOOKS = {
    'game_gs_title_80020F54': {'colo_player_choose': 0, 'colo_player_named': 0},
    'musyx_runtime_synth': {'colo_pack_cry_voice': 2},
}


def remove_unavailable_optional_hooks(unit, text):
    for name, argc in OPTIONAL_HOOKS.get(unit, {}).items():
        parameters = r'[^()]*' if argc else ''
        declaration = r'^declare dso_local void @' + name + r'\(' + parameters + r'\)(?: #\d+)?\n'
        call = r'^  call void @' + name + r'\(' + parameters + r'\)(?: #\d+)?\n'
        if argc == 2:
            declaration = declaration.replace(parameters, 'i32(?: noundef)?, i32(?: noundef)?')
            call = call.replace(parameters, r'i32(?: noundef)? [^(),]+, i32(?: noundef)? [^(),]+')
        text, declarations = re.subn(declaration, '', text, flags=re.M)
        text, calls = re.subn(call, '', text, flags=re.M)
        if declarations != 1 or calls != 1 or re.search(r'@' + name + r'\b', text):
            raise ValueError('GC6E01の追加機能の呼び出し箇所が一致しません: ' + name)
    return text


# These hooks are conditional features of the public port. The retail iPhone
# build uses the disc's Generation III rules, original hero and native glyph
# cache, without the port's online or HD-glyph configuration.
STOCK_CALLS = {
    'game_main': {'colo_frame_step_cap': (1, 'void', None)},
    'game_win_sprite': {'colo_prompt_sprite': (2, 'i32 ptr ptr i32', '0')},
    'game_GScolsys2Human_range_8010FAF4': {'colo_partner_pass_pair': (1, 'i32 i32 i32 i32 i32', '0')},
    'game_GSmsg_800F9D04': {'colo_msg_glyph_pad': (1, 'i32 i32 i32 i32', '0'),
                            'colo_msg_glyph': (1, 'void i32 i32 i32 i32 i32', None)},
    'game_pokemon_data': {'colo_gen4_ability_row': (1, 'ptr zeroext-i16', 'null')},
    'game_hero_move': {'colo_player_hero': (2, 'i32 i32', 0)},
    'game_fight_range_80201764': {'colo_online_status_given': (1, 'void ptr ptr', None),
                                'colo_gen4_joutai_written': (3, 'void ptr i32', None)},
    'game_fight_out_pokemon': {'colo_gen4_item_suppressed': (1, 'i32 ptr', '0')},
    'game_fight_out_pokemon_exact_80206A04': {'colo_gen4_type': (3, 'i32 ptr i32', 1),
                                             'colo_gen4_ability': (1, 'i32 ptr i32', 1)},
    'game_fight_range_exact_80222C44': {'colo_gen4_slot_waits': (1, 'i32 i32', '0')},
    'game_fight_range_802230BC': {'colo_gen4_slot_waits': (1, 'i32 i32', '0')},
    'game_fight_range_8022BE2C': {'colo_gen4_pinch': (1, 'i32 i32 i32 i32', 2),
                                 'colo_gen4_berry_hp': (1, 'i32 i32 i32', 1)},
    'game_fight_range_exact_8022DCB8': {'colo_gen4_cherrim_form': (1, 'i32 ptr', '0')},
    'game_fight_range_exact_8022FE20': {'colo_gen4_faint_once': (1, 'i32 ptr', '1')},
}

SCRIPT_UNITS = {
    'game_fight_range_80211A00': ('wsRunScript', 'wsRunScript'),
    'game_fight_range_exact_8022FE20': ('wsRunEndOfTurnScript', 'wsRunEndOfTurnScript2'),
}


def select_retail_calls(unit, text):
    from colosseum_g1_aliases import abi
    from extra_data import split_top
    from symbol_bindings import parse_signature

    for name, (expected, signature, value) in STOCK_CALLS.get(unit, {}).items():
        native = abi(signature)
        declaration = re.compile(r'^declare .*?@' + name + r'\([^\n]+\n', re.M)
        calls = re.compile(r'^( +)(?:(%[-.\w]+) = )?call [^\n]+?@' + name +
                           r'\(([^\n]*)\)(?: #\d+)?$', re.M)

        def substitute(site):
            if parse_signature(site[0]) != (name, native):
                raise ValueError('GC6E01の製品設定の呼出ABIが一致しません: ' + name)
            indent, result, args = site.groups()
            if value is None or result is None:
                return ''
            if value == 'null':
                return f'{indent}{result} = inttoptr i64 0 to ptr'
            operand = split_top(args)[value].split()[-1] if isinstance(value, int) else value
            return f'{indent}{result} = or i32 {operand}, 0'

        declarations = declaration.findall(text)
        if len(declarations) != 1 or parse_signature(declarations[0].strip()) != (name, native):
            raise ValueError('GC6E01の製品設定の宣言ABIが一致しません: ' + name)
        text = declaration.sub('', text)
        text, count = calls.subn(substitute, text)
        if count != expected or re.search(r'@' + name + r'\b', text):
            raise ValueError('GC6E01の製品設定の呼出件数が一致しません: ' + name)
    return text


def restore_retail_script_dispatch(unit, text):
    from function_providers import FUNCTION

    owners = []
    hook = 'colo_ws_extended'
    block = re.compile(
        r'^( +)(%[-.\w]+) = icmp eq i32 %[-.\w]+, 255\n'
        r' +br i1 \2, label %([-.\w]+), label %([-.\w]+)\n\n'
        r'\3: [^\n]*\n'
        r' +(?:(%[-.\w]+) = )?call (void|i32)(?: \(\))? @colo_ws_extended\(\) #\d+\n'
        r' +br label %[-.\w]+\n\n(?=\4:)', re.M)

    def restore(function):
        body = function[0]
        if '@' + hook + '(' not in body:
            return body
        owner = re.search(r'^define .*?@([-.\w]+)\(', body)[1]

        def original_branch(site):
            indent, _, extension, original, result, _ = site.groups()
            if re.search(r'(?m)^.*\bphi\b.*%' + re.escape(extension) + r'\b', body):
                raise ValueError('GC6E01の追加戦闘命令に生存する合流先があります')
            if result and len(re.findall(re.escape(result) + r'(?![-.\w])', body)) != 1:
                raise ValueError('GC6E01の追加戦闘命令が戻り値を使っています')
            owners.append(owner)
            return f'{indent}br label %{original}\n\n'

        return block.sub(original_branch, body)

    text, declarations = re.subn(r'^declare .*?@colo_ws_extended\([^\n]*\n', '', text, flags=re.M)
    text = FUNCTION.sub(restore, text)
    if tuple(owners) != SCRIPT_UNITS[unit] or declarations != 1 or '@' + hook + '(' in text:
        raise ValueError('GC6E01の原作戦闘命令の分岐が一致しません: ' + unit)
    return text
