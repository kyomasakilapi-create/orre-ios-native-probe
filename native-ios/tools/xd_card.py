"""固定版のカード読出しと、同じファイル形式へのネイティブ書込みを選ぶ。"""

CARD_MUTATIONS = frozenset('''
    CARDCancel CARDCreateAsync CARDDeleteAsync CARDFormatAsync CARDSetAttributesAsync CARDSetStatusAsync CARDWriteAsync
'''.split())
CARD_FUNCTIONS = CARD_MUTATIONS | frozenset('''
    CARDInit CARDProbeEx CARDMountAsync CARDUnmount CARDCheckAsync CARDFreeBlocks
    CARDFastOpen CARDClose CARDReadAsync CARDGetStatus CARDGetResultCode CARDGetSerialNo
    CARDGetAttributes
'''.split())

CARD_RENAMES = {name: 'orre_rules_' + name for name in CARD_FUNCTIONS - CARD_MUTATIONS - {'CARDGetAttributes', 'CARDInit'}}
CARD_RENAMES['colo_gx_invalidate'] = 'orre_rules_card_invalidate'
CARD_EXPORTS = {CARD_RENAMES.get(name, name) for name in CARD_FUNCTIONS - CARD_MUTATIONS - {'CARDGetAttributes'}}
CARD_EXPORTS |= {'orre_rules_' + name for name in CARD_MUTATIONS | {'CARDGetAttributes'}}
CARD_IMPORTS = frozenset('''
    __error __memcpy_chk __memset_chk __snprintf_chk bcmp calloc close closedir colo_log colo_netcoop_guest
    fclose fgetc fflush fileno fopen fread free fseek fsync fwrite localtime malloc memchr memcmp memcpy memset mkdir
    open opendir orre_rules_card_call orre_rules_card_defer orre_rules_card_getenv orre_rules_card_invalidate
    orre_rules_online_memory orre_rules_read32 orre_rules_write8 orre_rules_write16 orre_rules_write32
    readdir remove rename snprintf stat strcasecmp strchr strcmp strerror strftime strlen strncmp time
'''.split())
