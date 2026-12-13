"""GC6E01のメッセージキュー初期化を、固定版のゲストレイアウトに接続する。"""
import hashlib
import re

from symbol_bindings import Scalar, Signature, parse_signature


OS_SOURCE_SHA256 = 'd958fe731b6c1001cc6f3c329a8b44973496d573281e515804e081838e2a5780'
QUEUE_INIT = 'OSInitMessageQueue'
QUEUE_INIT_ABI = Signature(Scalar('void'), (Scalar('ptr'), Scalar('ptr'), Scalar('i32')))
QUEUE_CALLS = {
    'game_menu_menu_exact_8007B350': (1,),
    'dolphin_thp_THPPlayer': (3, 2),
    'dolphin_thp_THPRead': (10, 10, 10),
    'dolphin_thp_THPAudioDecode': (3, 3),
    'dolphin_thp_THPVideoDecode': (3, 3),
}
REFERENCE = re.compile(r'@"?' + QUEUE_INIT + r'"?(?![-\w.$])')


def message_queue_impl(source, output):
    data = source.read_bytes()
    if hashlib.sha256(data).hexdigest() != OS_SOURCE_SHA256:
        raise ValueError('固定版のメッセージキューソースのSHA256が一致しません')
    text = data.decode('utf-8')
    thread = re.findall(r'^void OSInitThreadQueue\(gptr q\) \{[^\n]+\}$', text, re.M)
    queue = re.findall(r'^void OSInitMessageQueue\(gptr mq, gptr msgArray, s32 count\)\n\{\n.*?^\}', text, re.M | re.S)
    if len(thread) != 1 or len(queue) != 1:
        raise ValueError('固定版のメッセージキュー初期化関数を一意に確認できません')
    output.write_text('typedef uint32_t gptr;\ntypedef uint32_t u32;\ntypedef int32_t s32;\n'
                      'static ' + thread[0].replace('OSInitThreadQueue', 'orre_init_thread_queue') + '\n'
                      'static ' + queue[0].replace('OSInitThreadQueue', 'orre_init_thread_queue')
                      .replace(QUEUE_INIT, 'orre_init_message_queue') + '\n', encoding='utf-8')
    return output


def verify_queue_calls(unit, text):
    expected = QUEUE_CALLS.get(unit, ())
    calls, declared = [], 0
    for line in text.splitlines():
        refs = list(REFERENCE.finditer(line))
        if not refs:
            continue
        if len(refs) != 1 or not expected:
            raise ValueError(f'{unit}: 未確認のメッセージキュー初期化参照があります')
        ref, = refs
        declaration = line.startswith('declare ')
        if not (declaration or line[:ref.start()].strip() == 'call void') or parse_signature(line) != (QUEUE_INIT, QUEUE_INIT_ABI):
            raise ValueError(f'{unit}: メッセージキュー初期化の呼出ABIが一致しません')
        if declaration:
            declared += 1
        else:
            size = re.search(r', i32 noundef (\d+)\)(?: #\d+)?$', line)
            if not size:
                raise ValueError(f'{unit}: メッセージキューの固定容量を確認できません')
            calls.append(int(size[1]))
    if tuple(calls) != expected or declared != bool(expected):
        raise ValueError(f'{unit}: メッセージキュー初期化の呼出し数または容量が一致しません')
