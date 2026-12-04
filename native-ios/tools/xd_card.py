"""固定版と同じファイル形式を使うカード接続を選ぶ。"""

CARD_REPLACEMENTS = frozenset('''
    CARDCancel CARDCreateAsync CARDDeleteAsync CARDFormatAsync CARDGetAttributes CARDReadAsync
    CARDSetAttributesAsync CARDSetStatusAsync CARDWriteAsync
'''.split())
CARD_FUNCTIONS = CARD_REPLACEMENTS | frozenset('''
    CARDInit CARDProbeEx CARDMountAsync CARDUnmount CARDCheckAsync CARDFreeBlocks
    CARDFastOpen CARDClose CARDGetStatus CARDGetResultCode CARDGetSerialNo
'''.split())

CARD_RENAMES = {name: 'orre_rules_' + name for name in CARD_FUNCTIONS - CARD_REPLACEMENTS - {'CARDInit'}}
CARD_RENAMES['colo_gx_invalidate'] = 'orre_rules_card_invalidate'
CARD_EXPORTS = {CARD_RENAMES.get(name, name) for name in CARD_FUNCTIONS - CARD_REPLACEMENTS}
CARD_EXPORTS |= {'orre_rules_' + name for name in CARD_REPLACEMENTS}
CARD_EXPORTS.add('orre_rules_card_reset')
CARD_IMPORTS = frozenset('''
    __error __memcpy_chk __memset_chk __snprintf_chk bcmp calloc close closedir colo_log colo_netcoop_guest
    fclose ferror fgetc fflush fileno fopen fread free fseek fsync fwrite localtime malloc memchr memcmp memcpy memset mkdir
    open opendir orre_rules_card_call orre_rules_card_defer orre_rules_card_getenv orre_rules_card_invalidate
    orre_rules_card_observe_read orre_rules_card_observe_write
    orre_rules_online_memory orre_rules_read32 orre_rules_write8 orre_rules_write16 orre_rules_write32
    readdir remove rename snprintf stat strcasecmp strchr strcmp strerror strftime strlen strncmp time
'''.split())
