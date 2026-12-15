"""Select the fixed port's stock game when optional mod packages are absent."""
import re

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
