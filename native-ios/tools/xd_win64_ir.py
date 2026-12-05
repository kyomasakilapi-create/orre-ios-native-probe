"""Adapt the pinned frontend to the Probe's wide-pointer Win64 calling convention."""
import re

WIN64_TARGET = 'x86_64-w64-windows-gnu'
WIN64_LAYOUT = 'e-m:w-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128'


def prepare_wide_converter(source):
    """Reuse upstream pointer widening, and apply only the Win64 ABI rules it still needs."""
    start = source.index('def win64(text):')
    end = source.index('\n# The decomp often declares a function', start)
    windows = source[start:end]
    edits = (
        ('def win64(text):', 'def orre_wide_win64(text):'),
        (r'''if not name.startswith('llvm.') and re.sub(r'__c\d+$', '', name) not in variadic and name not in byval and re.sub(r'__c\d+$', '', name) not in SYSV_FNS and not _w_sysv_sig(pre, _w_params(rest)[0]):
                l = '%s%s win64cc %s@%s(%s' % (kind, link, pre, name, rest)''',
         r'''if not name.startswith('llvm.') and (name in byval or re.sub(r'__c\d+$', '', name) in SYSV_FNS or _w_sysv_sig(pre, _w_params(rest)[0])):
                l = '%s%s x86_64_sysvcc %s@%s(%s' % (kind, link, pre, name, rest)'''),
        ('''sysv = ((base in variadic or base in SYSV_FNS) if name else vararg) or _w_sysv_sig(pre, args)''',
         '''sysv = (base in SYSV_FNS or name in byval) or _w_sysv_sig(pre, args)'''),
        ('''if not sysv and name:''', '''if not sysv and name and not vararg and base not in variadic:'''),
        ("cc = '' if sysv else 'win64cc '\n        out.append(f'{head}{cc}{pre} ({\", \".join(types)}) {callee}({\", \".join(alist)}){tail}')",
         "cc = 'x86_64_sysvcc ' if sysv else ''\n        signature = f' ({\", \".join(types)})' if vararg else ''\n        out.append(f'{head}{cc}{pre}{signature} {callee}({\", \".join(alist)}){tail}')"),
    )
    for old, new in edits:
        old, new = old.rstrip(), new.rstrip()
        if windows.count(old) != 1:
            raise ValueError('固定版のWin64呼出規約変換と一致しません')
        windows = windows.replace(old, new)
    # The x32 compiler moves pointers through 32-bit registers. A widened call already has
    # full native pointers, and its LLVM call signature must keep them as pointers.
    prelude = '        if not sysv and not (name and name in defined):\n'
    after = '        types = [type_str(parse_type(a)[0])'
    windows = windows[:windows.index(prelude)] + windows[windows.index(after):]
    # An imported function with an exact i8/i16 declaration (such as GX FIFO writers) uses that
    # prototype. Only the known local definition can justify adjusting an argument's class or width.
    fallback = windows.index('            if params is None:\n')
    confirmed = windows.index('            if params is not None:\n', fallback)
    windows = windows[:fallback] + windows[confirmed:]
    anchor = 'if args.arm64:\n    text = arm64(text)\n'
    if source.count(anchor) != 1:
        raise ValueError('固定版のゲストポインター拡張の入口が一致しません')
    # A native Win64 va_list, like the Apple ARM64 one, is a pointer to linear slots.
    # The target's llvm.va_start supplies its own register homing and shadow space.
    return source.replace(anchor, windows + '\n' + anchor + '    text = orre_wide_win64(text)\n')


def add_stop_check(text):
    declaration = 'declare i32 @orre_xd_should_stop()'
    main = re.compile(r'^define [^\n]*\bvoid @pokecoloMain\([^\n]*\{\n.*?^}', re.M | re.S)
    match = main.search(text)
    if not match or '@orre_xd_should_stop' in text:
        raise ValueError('固定版のWindows終了判定の入口が一致しません')
    call = re.compile(r'^  call void (?:\(\) )?@GSgappUpdate\(\)[^\n]*$', re.M)
    body = match[0]
    update = list(call.finditer(body))
    if len(update) != 1 or not re.search(r'^while\.body:[^\n]*\n\Z', body[:update[0].start()], re.M):
        raise ValueError('固定版のフレーム更新の位置が一致しません')
    check = ('  %orre.stop = call i32 @orre_xd_should_stop()\n'
             '  %orre.stopping = icmp ne i32 %orre.stop, 0\n'
             '  br i1 %orre.stopping, label %orre.stop.return, label %orre.stop.continue\n\n'
             'orre.stop.return:\n'
             '  ret void\n\n'
             'orre.stop.continue:\n')
    return text[:match.start()] + body[:update[0].start()] + check + body[update[0].start():] + text[match.end():] + '\n' + declaration + '\n'
