"""固定版のREL命令処理を、ゲストメモリーと型付きの関数表へつなぐ。"""


def interpreter_provider(source, output):
    text = source.read_text(encoding='utf-8')
    prefix, marker, _ = text.partition('\nu32 colo_interp_entry(')
    if not marker:
        raise ValueError('固定版のRELインタープリターの入口が一致しません')
    promote = 'f(c.r[3], c.r[4], c.r[5], c.r[6], c.r[7], c.r[8], c.r[9], c.r[10])'
    changes = {
        'static __thread gptr target;\nvoid colo_interp_set_target(gptr a) { target = a; }': '',
        'static u32 run(gptr pc, u32* args)': 'static u32 run(gptr pc, const u32* args, gptr stack)',
        '    static __thread gptr stack;   /* guest memory: below 4 GiB */\n'
        '    if (!stack) stack = colo_low_alloc(0x10000);\n': '',
        'u32 in = rd32(pc), op = in >> 26;': 'u32 in = orre_rules_rel_instruction(pc), op = in >> 26;',
        'colo_fn8 f = (colo_fn8)colo_fn_host(t);\n                       c.r[3] = ' + promote:
            'c.r[3] = orre_rules_rel_branch(t, c.r + 3)',
        'colo_fn8 f = (colo_fn8)colo_fn_host(c.ctr); c.r[3] = ' + promote:
            'c.r[3] = orre_rules_rel_branch(c.ctr, c.r + 3)',
        'c.r[rA] = __builtin_clz(c.r[rD] | 0) ; if (!c.r[rD]) c.r[rA] = 32;':
            'c.r[rA] = c.r[rD] ? (u32)__builtin_clz(c.r[rD]) : 32;',
    }
    for original, updated in changes.items():
        if prefix.count(original) != 1:
            raise ValueError('固定版のRELインタープリターの接続点が一致しません')
        prefix = prefix.replace(original, updated, 1)
    output.write_text(prefix + '''
u32 orre_rules_rel_execute(gptr entry, gptr stack, const u32* arguments) {
    return run(entry, arguments, stack);
}
''', encoding='utf-8')
    return output
