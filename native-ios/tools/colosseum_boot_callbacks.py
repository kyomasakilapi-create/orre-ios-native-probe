"""Verify GC6E01 boot registrations that a native linker cannot see."""
import json
import re

from extra_data import split_top
from symbol_bindings import word_signature


# Labels in the fixed decompilation's symbolic initializer. The reader still
# takes the mask and callback words from the player's disc at runtime.
HSD_STATE_UNIT = 'hsd_state'
HSD_STATE_ADDRESS = 0x8036CFA8
HSD_STATE_CALLBACKS = {
    0x801B2718: '_HSD_StateInvalidatePrimitive',
    0x801B26F8: '_HSD_StateInvalidateVtxAttr',
    0x801B31F4: '_HSD_StateInvalidateColorChannel',
    0x801B31A4: '_HSD_StateInvalidateTevStage',
    0x801B3174: '_HSD_StateInvalidateTevRegister',
    0x801B3168: '_HSD_StateInvalidateTexCoordGen',
    0x801B2654: '_HSD_StateInvalidateRenderMode',
}

HSD_CLASS_INITIALIZERS = {
    'hsd_class': (0x801938FC, 'fn_801938FC', 0x8036C638),
    'hsd_hsd_obj_info_exact_801AA568': (0x801AA568, 'ObjInfoInit_801AA568', 0x8036CC00),
    'hsd_cobj': (0x80193C24, 'colo.hsd_cobj.CObjInfoInit', 0x8036C678),
    'hsd_lobj': (0x801A4000, 'colo.hsd_lobj.LObjInfoInit', 0x8036CA20),
    'hsd_hsd_wobj': (0x801914F4, 'WObjInfoInit', 0x8036C5F0),
}
# Slot in the original guest class record, then guest method and its native ABI.
HSD_CLASS_METHODS = {
    'hsd_class': {
        ('_HSD_ClassInfo', 1): (0x80193A94, '_hsdClassAlloc', 'pp'),
        ('_HSD_ClassInfo', 2): (0x80193A8C, '_hsdClassInit', 'ip'),
        ('_HSD_ClassInfo', 3): (0x80193A88, '_hsdClassRelease', 'vp'),
        ('_HSD_ClassInfo', 4): (0x80193A58, '_hsdClassDestroy', 'vp'),
        ('_HSD_ClassInfo', 5): (0x80193A1C, '_hsdClassAmnesia', 'vp'),
    },
    'hsd_cobj': {
        ('_HSD_ClassInfo', 2): (0x80193EC8, 'colo.hsd_cobj.CObjInit', 'ip'),
        ('_HSD_ClassInfo', 3): (0x80193D30, 'CObjRelease', 'vp'),
        ('_HSD_ClassInfo', 5): (0x80193CD0, 'colo.hsd_cobj.CObjAmnesia', 'vp'),
        ('HSD_CObjInfo', 1): (0x80194010, 'colo.hsd_cobj.CObjLoad', 'ipp'),
        ('HSD_CObjInfo', 2): (0x8019674C, 'colo.hsd_cobj.CObjUpdateFunc', 'vpip'),
    },
    'hsd_lobj': {
        ('_HSD_ClassInfo', 3): (0x801A40F8, 'colo.hsd_lobj.LObjRelease', 'vp'),
        ('_HSD_ClassInfo', 5): (0x801A4098, 'colo.hsd_lobj.LObjAmnesia', 'vp'),
        ('HSD_LObjInfo', 1): (0x801A4440, 'colo.hsd_lobj.LObjLoad', 'ipp'),
        ('HSD_LObjInfo', 2): (0x801A6494, 'LObjUpdateFunc', 'vpip'),
    },
    'hsd_hsd_wobj': {
        ('_HSD_ClassInfo', 3): (0x801915D4, 'WObjRelease', 'vp'),
        ('_HSD_ClassInfo', 5): (0x8019158C, 'WObjAmnesia', 'vp'),
        ('HSD_WObjInfo', 1): (0x8019194C, 'WObjLoad', 'ipp'),
        ('HSD_WObjInfo', 2): (0x80191A34, 'WObjUpdateFunc', 'vpip'),
    },
}

BOOT_CALLBACKS = {
    **{address: (name, 'v') for address, name in HSD_STATE_CALLBACKS.items()},
    **{address: (name, 'v') for address, name, _ in HSD_CLASS_INITIALIZERS.values()},
    **{address: (name, abi) for methods in HSD_CLASS_METHODS.values()
       for address, name, abi in methods.values()},
    # Video: HSD callbacks and the game's clients.
    0x801BFF18: ('HSD_VIPreRetraceCB', 'vi'),
    0x801BFD10: ('HSD_VIPostRetraceCB', 'vi'),
    0x801BFCB0: ('HSD_VIGXDrawDoneCB', 'v'),
    0x800D3F5C: ('fn_800D3F5C', 'v'),
    0x800D3F50: ('fn_800D3F50', 'v'),
    0x80101B34: ('fn_80101B34', 'vi'),
    # Input, sound and file I/O.
    0x800F8268: ('inputPadCallback', 'v'),
    0x80163EE0: ('salCallback', 'v'),
    0x80163F88: ('dspInitCallback', 'v'),
    0x80163F98: ('dspResumeCallback', 'v'),
    0x801680C0: ('_AsyncCallback', 'vip'),
    # Game scheduler, startup resources and title.
    0x80005AAC: ('mainGameThread', 'v'),
    0x800F0F4C: ('fn_800F0F4C', 'vi'),
    0x800FEA74: ('gappBackgroundCallback', 'v'),
    0x800FEBA0: ('gappVSyncCallback', 'v'),
    0x80005D80: ('mainRetraceDraw', 'v'),
    0x8000604C: ('fn_8000604C', 'v'),
    0x80005FFC: ('fn_80005FFC', 'v'),
    0x80005FA8: ('mainLogicTask', 'vii'),
    0x80005CE4: ('mainClearExceptionVectors', 'v'),
    0x80005E00: ('mainRetraceLogic', 'v'),
    0x80005C3C: ('mainCheckResetButton', 'v'),
    0x800FF970: ('_floorManagerThread', 'v'),
    0x801E1368: ('_vtrTexDispFunc__Fv', 'v'),
    0x801ED780: ('flareDraw', 'v'),
    0x80130F04: ('_GSeffectDrawAll', 'v'),
    0x80130F68: ('_GSeffectUpdateAll', 'v'),
    0x80167BE8: ('_gsdvdErrorTask', 'v'),
    0x80168284: ('fn_80168284', 'v'),
    0x8017AAA4: ('fsysUpdateTask', 'v'),
    0x80181224: ('fn_80181224', 'v'),
    0x8018114C: ('fn_8018114C', 'v'),
    0x80181094: ('fn_80181094', 'v'),
    0x8002058C: ('fn_8002058C', 'v'),
    0x80021624: ('fn_80021624', 'i'),
    # The launch logo opens THP with a disc or a memory-backed stream.
    0x8003708C: ('fn_8003708C', 'pp'),
    0x800370E0: ('_menuSoundReadWaveThread__FPv', 'pp'),
    0x801E1924: ('fn_801E1924', 'pp'),
    0x801E3A50: ('colo.dolphin_thp_THPPlayer.PlayControl', 'vi'),
    0x801E1C1C: ('colo.dolphin_thp_THPRead.Reader', 'pp'),
    0x801E4B38: ('colo.dolphin_thp_THPAudioDecode.AudioDecoderForOnMemory', 'pp'),
    0x801E4C80: ('colo.dolphin_thp_THPAudioDecode.AudioDecoder', 'pp'),
    0x801E4F64: ('colo.dolphin_thp_THPVideoDecode.VideoDecoderForOnMemory', 'pp'),
    0x801E5154: ('colo.dolphin_thp_THPVideoDecode.VideoDecoder', 'pp'),
}
BOOT_ROOTS = tuple(name for name, _ in BOOT_CALLBACKS.values())

# Unit, owner, registration API, callback argument index and ordered guest addresses.
SITES = (
    ('hsd_video', 'HSD_VIInit', 'VISetPreRetraceCallback', 0, (0x801BFF18,)),
    ('hsd_video', 'HSD_VIInit', 'VISetPostRetraceCallback', 0, (0x801BFD10,)),
    ('hsd_video', 'HSD_VIInit', 'GXSetDrawDoneCallback', 0, (0x801BFCB0,)),
    ('game_gs_gfx_candidate_800D37D4', 'GSgfxInit__FP15_GSgfxInitParms',
     'HSD_VISetUserPostRetraceCallback', 0, (0x800D3F5C,)),
    ('game_gs_gfx_candidate_800D37D4', 'GSgfxInit__FP15_GSgfxInitParms',
     'HSD_VISetUserGXDrawDoneCallback', 0, (0x800D3F50,)),
    ('game_gapp_exact_80101FB8', 'fn_80101FB8', 'GXSetDrawSyncCallback', 0, (0x80101B34,)),
    ('game_input_input', 'GSinputInit', 'PADSetSamplingCallback', 0, (0x800F8268,)),
    ('musyx_runtime_hw_dolphin', 'salInitAi', 'AIRegisterDMACallback', 0, (0x80163EE0,)),
    ('game_gs_dvd_candidate_80167E64', 'GSdvdReadAsync', 'DVDReadAsync', 4, (0x801680C0,)),
    ('game_gs_gapp', 'GSgappInit', 'OSSetIdleFunction', 0, (0x800FEA74,)),
    ('game_gs_gapp', 'GSgappInit', 'fn_800D30A0', 0, (0x800FEBA0,)),
    ('game_main', 'fn_800057B0', 'GSthreadCreate', 5, (0x80005AAC,)),
    ('game_main', 'fn_800057B0', 'GSgappCreate', 3,
     (0x80005D80, 0x8000604C, 0x80005FFC, 0x80005FA8, 0x80005CE4, 0x80005E00, 0x80005C3C)),
    ('game_gs_floor', 'fn_800FF828', 'GSthreadCreate', 5, (0x800FF970,)),
    ('game_gs_candidate_801E1300', 'vtrInit', 'GSgappCreate', 3, (0x801E1368,)),
    ('game_battle_battle_range_exact_801ED640', 'flareCreateTask', 'GSgappCreate', 3, (0x801ED780,)),
    ('game_effect_gs_effect', 'GSeffectInit', 'GSgappCreate', 3, (0x80130F68, 0x80130F04)),
    ('game_gs_dvd_r47_prefix', 'GSdvdInit', 'GSgappCreate', 3, (0x80167BE8,)),
    ('game_gs_dvd_r47_80168638_o4s', 'fn_80168638', 'GSgappCreate', 3, (0x80168284,)),
    ('game_movie', 'fn_8003708C', 'GSgappCreate', 3, (0x8017AAA4,)),
    ('game_gs_range_8017FA5C_residual_8018094C', 'jobStartLoad', 'GSgappCreate', 3, (0x80181224,)),
    ('game_gs_range_8017FA5C_residual_8018094C', 'fn_8018094C', 'GSgappCreate', 3, (0x8018114C,)),
    ('game_gs_range_8017FA5C_exact_80180C78', 'jobStartDecode', 'GSgappCreate', 3, (0x8018114C,)),
    ('game_gs_range_8017FA5C_exact_80180C78', 'jobStartGroup', 'GSgappCreate', 3, (0x80181094,)),
    ('game_gs_title_8001EF78', 'fn_8002049C', 'GSthreadCreate', 5, (0x8002058C,)),
    ('game_movie', 'fn_800366A8', 'OSCreateThread', 1, (0x8003708C, 0x800370E0)),
    ('game_movie', 'bootWaitLogo', 'OSCreateThread', 1, (0x800370E0,)),
    ('game_gs_movie_801E189C', 'GSmovieOpen', 'OSCreateThread', 1, (0x801E1924,)),
    ('dolphin_thp_THPPlayer', 'THPPlayerPrepare', 'VISetPostRetraceCallback', 0, (0x801E3A50,)),
    ('dolphin_thp_THPRead', 'CreateReadThread', 'OSCreateThread', 1, (0x801E1C1C,)),
    ('dolphin_thp_THPAudioDecode', 'CreateAudioDecodeThread', 'OSCreateThread', 1, (0x801E4B38, 0x801E4C80)),
    ('dolphin_thp_THPVideoDecode', 'CreateVideoDecodeThread', 'OSCreateThread', 1, (0x801E4F64, 0x801E5154)),
)
DSP_UNIT = 'musyx_runtime_hw_dolphin'
DSP_TASK = 0x804504A0
DSP_CALLBACKS = {11: 0x80163F88, 12: 0x80163F98}
GS_EXIT_UNIT = 'game_gs_thread_exact_800F0424'
GS_EXIT_ADDRESS = 0x800F0F4C
SITE_UNITS = ({site[0] for site in SITES} | {DSP_UNIT, GS_EXIT_UNIT, HSD_STATE_UNIT}
              | HSD_CLASS_METHODS.keys())
VARIABLE = r'%[-.\w]+'
BASE_LOAD = re.compile(rf'^\s*({VARIABLE}) = load i64, ptr @orre_guest_base, align 8$', re.M)
ADDRESS_ADD = re.compile(rf'^\s*({VARIABLE}) = add i64 ({VARIABLE}), (\d+)$', re.M)
ADDRESS_CAST = re.compile(rf'^\s*({VARIABLE}) = inttoptr i64 ({VARIABLE}) to ptr$', re.M)
CONST_POINTER = re.compile(r'inttoptr \(i32 (-?\d+) to ptr\)$')


def function_body(ir, name):
    bodies = re.findall(rf'^define [^\n]*@{re.escape(name)}\([^\n]*\n(.*?)^\}}', ir, flags=re.M | re.S)
    if len(bodies) != 1:
        raise ValueError(f'GC6E01の起動関数を一意に確認できません: {name}')
    return bodies[0]


def logical_pointers(body):
    bases = set(BASE_LOAD.findall(body))
    offsets = {result: int(address) for result, base, address in ADDRESS_ADD.findall(body) if base in bases}
    return {result: offsets[operand] for result, operand in ADDRESS_CAST.findall(body) if operand in offsets}


def check_state_table_source(source, symbols):
    """Compare symbolic references, without reading or generating disc data."""
    label = f'lbl_{HSD_STATE_ADDRESS:08X}'
    table = re.findall(rf'^void\* {label}\[(\d+)\] = \{{\n(.*?)^\}};', source, re.M | re.S)
    if len(table) != 1 or symbols['data'].get(label) != HSD_STATE_ADDRESS:
        raise ValueError('GC6E01 HSDの状態無効化テーブルの配置が一致しません')
    size, body = table[0]
    rows = body.splitlines()
    targets, masks = [], set()
    if (int(size) != len(rows) or len(rows) != 2 * (len(HSD_STATE_CALLBACKS) + 1) or
            any(not re.fullmatch(r'\s*\(void\*\)0x0+,', row) for row in rows[-2:])):
        raise ValueError('GC6E01 HSDの状態無効化テーブルの行数または終端が一致しません')
    for line, callback in zip(rows[:-2:2], rows[1:-2:2], strict=True):
        match = re.fullmatch(r'\s*\(void\*\)(0x[0-9A-Fa-f]+),', line)
        mask = int(match[1], 16) if match else -1
        if mask <= 0 or mask & (mask - 1) or mask in masks:
            raise ValueError('GC6E01 HSDの状態無効化テーブルのマスクが一致しません')
        name = re.fullmatch(r'\s*\(void\*\)\(\(u8\*\)(\w+)\),', callback)
        if not name:
            raise ValueError('GC6E01 HSDの状態無効化テーブルの参照形式が一致しません')
        masks.add(mask)
        targets.append((symbols['funcs'].get(name[1]), name[1]))
    if targets != list(HSD_STATE_CALLBACKS.items()):
        raise ValueError('GC6E01 HSDの状態無効化テーブルの参照先が一致しません')


def check_boot_data_tables(build_dir):
    source = build_dir / 'mirror/src/game/data/data_8036CFA8.c'
    symbols = json.loads((build_dir / 'syms_main.json').read_text(encoding='utf-8'))
    check_state_table_source(source.read_text(encoding='utf-8'), symbols)


def check_hsd_state_dispatch(body):
    pointers = logical_pointers(body)
    entries = {entry for entry, base in re.findall(
        rf'^ +({VARIABLE}) = getelementptr \[0 x %struct\.HSD_StateInvalidateEntry\], '
        rf'ptr ({VARIABLE}), i32 0, i32 {VARIABLE}$', body, re.M) if pointers.get(base) == HSD_STATE_ADDRESS}
    fields = {field for field, entry in re.findall(
        rf'^ +({VARIABLE}) = getelementptr inbounds %struct\.HSD_StateInvalidateEntry, '
        rf'ptr ({VARIABLE}), i32 0, i32 1$', body, re.M) if entry in entries}
    # Validate the data path from the callback field through the guest word and
    # the checked resolver to the original void(void) call.
    dispatch = re.compile(
        rf'^ +(?P<word>{VARIABLE}) = load i32, ptr (?P<field>{VARIABLE}), align 4\n'
        rf' +(?P<swapped>{VARIABLE}) = call i32 @llvm\.bswap\.i32\(i32 (?P=word)\)\n'
        rf' +(?P<wide>{VARIABLE}) = zext i32 (?P=swapped) to i64\n'
        rf' +(?P<addr>{VARIABLE}) = add i64 (?P=wide), (?P<base>{VARIABLE})\n'
        rf' +(?P<zero>{VARIABLE}) = icmp eq i32 (?P=swapped), 0\n'
        rf' +(?P<selected>{VARIABLE}) = select i1 (?P=zero), i64 0, i64 (?P=addr)\n'
        rf' +(?P<arg>{VARIABLE}) = inttoptr i64 (?P=selected) to ptr\n'
        rf' +(?P<fn>{VARIABLE}) = call ptr @colo_fn\(ptr (?P=arg)\)\n'
        r' +call void (?P=fn)\(\)(?: #\d+)?$', re.M)
    matches = list(dispatch.finditer(body))
    if (len(matches) != 1 or body.count('@colo_fn(') != 1 or matches[0]['field'] not in fields or
            matches[0]['base'] not in BASE_LOAD.findall(body)):
        raise ValueError('GC6E01 HSDの状態無効化テーブルの読込・呼出しABIが一致しません')


def check_hsd_class_slots(body, record_address, methods):
    pointers = logical_pointers(body)
    slots = {field: (record, int(slot)) for field, record, base, slot in re.findall(
        rf'^ +({VARIABLE}) = getelementptr inbounds %struct\.([\w]+), ptr ({VARIABLE}), i32 0, i32 (\d+)$',
        body, re.M) if pointers.get(base) == record_address}
    word_casts = {result: int(word) & 0xFFFFFFFF for result, word in re.findall(
        rf'^ +({VARIABLE}) = ptrtoint ptr inttoptr \(i32 (-?\d+) to ptr\) to i32$', body, re.M)}
    swaps = {result: word_casts.get(source) for result, source in re.findall(
        rf'^ +({VARIABLE}) = call i32 @llvm\.bswap\.i32\(i32 ({VARIABLE})\)$', body, re.M)}
    observed = {}
    for value, destination in re.findall(rf'^ +store i32 ({VARIABLE}|-?\d+), ptr ({VARIABLE}),', body, re.M):
        slot = slots.get(destination)
        if slot not in methods:
            continue
        if slot in observed:
            raise ValueError('GC6E01 HSDクラスの同じ欄に複数の書込があります')
        observed[slot] = (swaps.get(value) if value.startswith('%') else
                          int.from_bytes((int(value) & 0xFFFFFFFF).to_bytes(4, 'little'), 'big'))
    if observed != {slot: address for slot, (address, _, _) in methods.items()}:
        raise ValueError('GC6E01 HSDクラスのコールバック欄が一致しません')


def registration_targets(body, api, index):
    pointers = logical_pointers(body)
    calls = re.findall(rf'^\s*(?:{VARIABLE} = )?call [^\n@]+@{re.escape(api)}\(([^\n]*)\)(?: #\d+)?$',
                       body, re.M)
    addresses = []
    for call in calls:
        args = split_top(call)
        argument = args[index].strip() if index < len(args) else ''
        inline = CONST_POINTER.search(argument)
        addresses.append(int(inline[1]) & 0xFFFFFFFF if inline else pointers.get(argument.split()[-1])
                         if argument else None)
    return tuple(addresses)


def check_boot_registration_sites(unit, ir):
    if unit == HSD_STATE_UNIT:
        check_hsd_state_dispatch(function_body(ir, 'HSD_StateInvalidate'))
    if unit in HSD_CLASS_METHODS:
        _, initializer, record = HSD_CLASS_INITIALIZERS[unit]
        check_hsd_class_slots(function_body(ir, initializer), record, HSD_CLASS_METHODS[unit])
    for source, owner, api, index, expected in SITES:
        if source != unit:
            continue
        if registration_targets(function_body(ir, owner), api, index) != expected:
            raise ValueError(f'GC6E01の起動コールバック登録が一致しません: {unit}/{owner}/{api}')
    if unit == GS_EXIT_UNIT:
        body = function_body(ir, 'GSthreadCreate')
        fields = re.findall(rf'^ +({VARIABLE}) = getelementptr inbounds %struct\.GSThreadCtx, '
                            rf'ptr {VARIABLE}, i32 0, i32 2$', body, re.M)
        if len(fields) != 1:
            raise ValueError('GC6E01のGSスレッド終了欄を一意に確認できません')
        fields_stores = re.findall(rf'^ +store i32 ({VARIABLE}), ptr {re.escape(fields[0])}, align 4$',
                                   body, re.M)
        sources = re.findall(rf'^ +{re.escape(fields_stores[0])} = call i32 @llvm\.bswap\.i32'
                             r'\(i32 (-?\d+)\)$', body, re.M) if len(fields_stores) == 1 else []
        if tuple(int(value) & 0xFFFFFFFF for value in sources) != (GS_EXIT_ADDRESS,):
            raise ValueError('GC6E01のGSスレッド終了コールバックが一致しません')
    if unit == DSP_UNIT:
        body = function_body(ir, 'salInitDsp')
        pointers = logical_pointers(body)
        fields = {field: int(index) for field, task, index in re.findall(
            rf'^\s*({VARIABLE}) = getelementptr inbounds %struct\.DSPTaskInfo, ptr ({VARIABLE}), '
            r'i32 0, i32 (\d+)$', body, re.M) if pointers.get(task) == DSP_TASK}
        registrations = {}
        for raw, field in re.findall(rf'^\s*store i32 (-?\d+), ptr ({VARIABLE}), align 4$', body, re.M):
            index = fields.get(field)
            if index in DSP_CALLBACKS:
                if index in registrations:
                    raise ValueError('GC6E01のDSPコールバック欄へ複数の書込みがあります')
                registrations[index] = int.from_bytes((int(raw) & 0xFFFFFFFF).to_bytes(4, 'little'), 'big')
        if registrations != DSP_CALLBACKS or registration_targets(body, 'DSPAddTask', 0) != (DSP_TASK,):
            raise ValueError('GC6E01のDSPタスクとコールバック欄が一致しません')


def check_boot_callbacks(entries):
    for address, (name, abi) in BOOT_CALLBACKS.items():
        actual_name, signature = entries.get(address, (None, None))
        if actual_name != name or word_signature(signature) != abi:
            raise ValueError(f'GC6E01の起動用コールバックが未登録または型不一致です: {address:08x} {name} {abi}')
