"""Add bounded, persistent breadcrumbs to the fixed GC6E01 entry path."""
import re


DIAGNOSTIC = 'orre_gc6e01_boot_trace'
DECLARATION = f'declare void @{DIAGNOSTIC}(ptr)'
CALL = re.compile(r'\bcall\s+[^@\n]*@([-\w.$]+)\(')

MAIN_SITES = {
    'colo_game_main': (
        ('orre_gc6e01_clear_startup_block', 1, '低メモリー初期化'),
        ('fn_80006250', 1, 'メモリー保護・例外登録'),
        ('orre_gc6e01_gsmem_extra', 1, 'ヒープ境界の確認'),
        ('GSmemInit', 1, 'ゲームヒープ初期化'),
        ('OSInitAlloc', 1, 'OSヒープ初期化'),
        ('orre_gc6e01_ARInit', 1, 'ARAM初期化'),
        ('AIInit', 1, '音声インターフェース初期化'),
        ('GSlogInit', 1, 'ログ・スクラッチ初期化'),
        ('fn_80167FA4', 1, 'DVDパラメーター初期化'),
        ('fn_800057B0', 1, 'ゲームシステム初期化'),
    ),
    'fn_800057B0': (
        ('GSthread', 1, 'GSスレッド初期化'),
        ('GSgfxInit__FP15_GSgfxInitParms', 1, 'GX・VIの設定'),
        ('GStextureInit', 1, '描画資源の初期化'),
        ('GSmodelInit', 1, 'モデル・影用オブジェクトの初期化'),
        ('GSinputInit', 1, '入力の初期化'),
        ('GSgappInit', 1, 'GSgappの待機・再走査の登録'),
        ('GSresInit', 1, 'リソース管理の初期化'),
        ('GSmsgInit', 1, 'メッセージと音声資源の初期化'),
        ('GSthreadCreate', 1, 'ゲームタスクの登録'),
    ),
    'mainGameThread': (
        ('fn_800366A8', 1, '起動ロゴと初期リソース'),
        ('fn_800FF81C', 1, 'フロアの起動表'),
        ('fn_801EF5C0', 1, '戦闘システムの初期設定'),
        ('memcardInit', 1, 'カード状態の初期設定'),
    ),
}

EARLY_OS_SITES = {
    'fn_80006250': (
        ('OSProtectRange', 2, 'MI範囲の設定'),
        ('orre_gc6e01_set_error_handler', 13, '例外ハンドラーの登録'),
        ('DBIsDebuggerPresent', 1, '例外登録後のデバッガー状態確認'),
    ),
}


def add_boot_trace(ir, functions):
    """Trace only expected fixed-version call sites, keeping all guest instructions."""
    strings = []

    def trace(name, stage):
        message = f'GC6E01 原作初期化｜{name}｜{stage}'.encode('utf-8') + b'\0'
        global_name = f'@.orre.gc6.boot.trace.{len(strings)}'
        literal = ''.join(f'\\{value:02X}' for value in message)
        strings.append(f'{global_name} = private unnamed_addr constant [{len(message)} x i8] c"{literal}"')
        return f'  call void @{DIAGNOSTIC}(ptr {global_name})\n'

    if '@.orre.gc6.boot.trace.' in ir or f'@{DIAGNOSTIC}(' in ir:
        raise ValueError('GC6E01の起動記録を追加する位置が重複しています')
    for function, sites in functions.items():
        definition = re.compile(rf'(^define [^\n]*@{re.escape(function)}\([^\n]*\nentry:\n)(.*?)(^\}})', re.M | re.S)
        matches = list(definition.finditer(ir))
        if len(matches) != 1:
            raise ValueError(f'GC6E01の起動記録対象を一意に確認できません: {function}')
        match = matches[0]
        body = match[2].splitlines(keepends=True)
        calls = {}
        for index, line in enumerate(body):
            if call := CALL.search(line):
                calls.setdefault(call[1], []).append(index)
        previous = -1
        before, after = {}, {}
        for name, count, label in sites:
            lines = calls.get(name, [])
            if len(lines) != count or lines[0] <= previous:
                raise ValueError(f'GC6E01の起動記録の順序または呼出し数が一致しません: {function}/{name}')
            previous = lines[0]
            before[previous] = trace(name, label + ' 開始')
            if name in ('orre_gc6e01_clear_startup_block', 'fn_80006250', 'GSmemInit', 'GSgfxInit__FP15_GSgfxInitParms',
                        'GSmodelInit', 'fn_800366A8'):
                after[previous] = trace(name, label + ' 完了')
            if name == 'GSthreadCreate':
                # This call is outside the loop. GSgappUpdate runs every iteration.
                after[previous] = trace(name, 'ゲームタスクの登録完了・更新ループに移行')
        entry = trace(function, '到達') if function == 'colo_game_main' else ''
        body = ''.join(before.get(index, '') + line + after.get(index, '') for index, line in enumerate(body))
        ir = ir[:match.start(2)] + entry + body + ir[match.end(2):]
    return ir + '\n' + '\n'.join([DECLARATION, *strings]) + '\n'
