"""Fixed GC6E01 video callbacks installed during startup."""
from symbol_bindings import word_signature


# HSD_VIInit installs the VI pair and GX draw completion. The game's
# GSgfx setup installs the HSD user callback used by the post-retrace handler.
BOOT_VIDEO_CALLBACKS = {
    0x801BFF18: ('HSD_VIPreRetraceCB', 'vi'),
    0x801BFD10: ('HSD_VIPostRetraceCB', 'vi'),
    0x801BFCB0: ('HSD_VIGXDrawDoneCB', 'v'),
    0x800D3F5C: ('fn_800D3F5C', 'v'),
}
BOOT_VIDEO_ROOTS = tuple(name for name, _ in BOOT_VIDEO_CALLBACKS.values())


def check_boot_video_callbacks(entries):
    for address, (name, abi) in BOOT_VIDEO_CALLBACKS.items():
        actual_name, signature = entries.get(address, (None, None))
        if actual_name != name or word_signature(signature) != abi:
            raise ValueError(f'GC6E01の起動用映像コールバックが未登録または型不一致です: {address:08x} {name} {abi}')
