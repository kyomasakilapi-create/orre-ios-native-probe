"""固定版のデッキ登録、展開領域、拡張難易度を原作のデッキ処理へつなぐ。"""

DECK_FUNCTIONS = frozenset(('colo_deck_pokemon_rows',))
DECK_ADAPTERS = {
    name: 'orre_rules_' + name for name in (
        '_ZN11DarkPokemon12setDarkPointEf', '_ZN11DarkPokemon12setPokemonIDEt',
        '_ZN11DarkPokemon16setDarkPokemonIDEt', '_ZN11DarkPokemon4initEv',
        '_ZNK11DarkPokemon12getPokemonIDEv', '_ZNK11DarkPokemon9getStatusEv',
        '_ZNK15DeckDarkPokemon16getInitDarkPointEv', 'GSresGetResource', 'heroBiosGetPokemonPtr',
        'darkPokemonGetDarkPokemon', 'pokemonBiosGetLevel', 'pokemonBiosGetPokemonDataId',
        'pokemonBiosGetTamagoFlag', 'pokemonDB_GetGrowDataId', 'pokemonGrowDataBiosGetPtr',
        'pokemonGrowDataBiosGetExp',
    )
}
DECK_EXPORTS = {'orre_rules_deck_rows', 'orre_rules_deck_registered', 'orre_rules_deck_unregistering',
                'colo_randomizer_makes_starters'}
DECK_IMPORTS = set(DECK_ADAPTERS.values()) | set('''
    colo_log colo_pokemon_packs_generation_species colo_pokemon_packs_species fputc
    fclose fopen fprintf free getenv malloc sscanf __memcpy_chk __memset_chk
    orre_rules_deck_alloc orre_rules_deck_generation orre_rules_read16 orre_rules_write16
    orre_rules_write32 orre_rules_write8
'''.split())


def deck_provider(source, output):
    text = source.read_text(encoding='utf-8')
    for original, replacement in (
        ('    static u32 room;\n    if (!rows_copy',
         '    extern u64 orre_rules_deck_generation(void);\n'
         '    static u64 owner;\n    static u32 room;\n'
         '    u64 current = orre_rules_deck_generation();\n'
         '    if (owner != current) { rows_copy = rows_copy_disc = room = 0; owner = current; }\n'
         '    if (!rows_copy'),
        ('        rows_copy = colo_low_alloc(room * DECK_ROW);',
         '        extern gptr orre_rules_deck_alloc(u32 size);\n'
         '        rows_copy = orre_rules_deck_alloc(room * DECK_ROW);'),
        ('extern void __real_deckRegister(u32 group, u32 id);\nvoid __wrap_deckRegister(u32 group, u32 id)',
         'void orre_rules_deck_registered(u32 group, u32 id)'),
        ('    __real_deckRegister(group, id);\n', ''),
        ('extern void __real_deckUnRegister(u32 group, u32 id);\nvoid __wrap_deckUnRegister(u32 group, u32 id)',
         'void orre_rules_deck_unregistering(u32 group, u32 id)'),
        ('    __real_deckUnRegister(group, id);\n', '    (void)group;\n'),
    ):
        if text.count(original) != 1:
            raise ValueError('固定版のデッキ登録フックの構成が一致しません')
        text = text.replace(original, replacement)
    output.write_text(text, encoding='utf-8')
    return output
