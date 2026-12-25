"""Verify GC6E01 boot registrations that a native linker cannot see."""
import re

from extra_data import split_top
from symbol_bindings import word_signature


BOOT_CALLBACKS = {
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
SITE_UNITS = {site[0] for site in SITES} | {DSP_UNIT, GS_EXIT_UNIT}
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
