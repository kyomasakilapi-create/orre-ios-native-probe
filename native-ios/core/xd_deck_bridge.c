#include "runtime_core.h"
#include <stdlib.h>

uint32_t orre_rules_deck_rows(uint32_t id, uint32_t rows, uint32_t count);
void *orre_rules_online_memory(uint32_t address);

void *heroBiosGetPokemonPtr(const void *hero, uint16_t slot);
uint8_t pokemonBiosGetLevel(const void *pokemon);
uint16_t pokemonBiosGetPokemonDataId(const void *pokemon);
uint8_t pokemonBiosGetTamagoFlag(const void *pokemon);
void _ZN11DarkPokemon12setDarkPointEf(void *record, float points);
void _ZN11DarkPokemon12setPokemonIDEt(void *record, uint16_t pokemon);
void _ZN11DarkPokemon16setDarkPokemonIDEt(void *record, uint16_t id);
void _ZN11DarkPokemon4initEv(void *record);
uint16_t _ZNK11DarkPokemon12getPokemonIDEv(const void *record);
int32_t _ZNK11DarkPokemon9getStatusEv(const void *record);
uint16_t _ZNK15DeckDarkPokemon16getInitDarkPointEv(const void *record);

uint64_t orre_rules_deck_generation(void) { return orre_runtime_current()->generation; }

uint32_t orre_rules_deck_alloc(uint32_t size) {
    return orre_guest_low_alloc(orre_runtime_current()->window, size);
}

void *colo_deck_pokemon_rows(uint32_t id, void *rows, void *count) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t count_address, rows_address;
    if (!runtime || !rows || !count) return rows;
    const unsigned char *count_bytes = orre_guest_checked(runtime->window, count, 4, &count_address);
    if (!count_bytes) return rows;
    uint32_t length = orre_read_be32(count_bytes);
    if (!length || length > ORRE_MAIN_SIZE / 32 ||
        !orre_guest_checked(runtime->window, rows, (size_t)length * 32, &rows_address)) return rows;
    return orre_rules_online_memory(orre_rules_deck_rows(id, rows_address, count_address));
}

uint32_t orre_rules_heroBiosGetPokemonPtr(uint32_t hero, uint16_t slot) {
    void *result = heroBiosGetPokemonPtr(orre_rules_online_memory(hero), slot);
    uint32_t address;
    if (!result) return 0;
    if (!orre_guest_checked(orre_runtime_current()->window, result, 1, &address)) abort();
    return address;
}

uint8_t orre_rules_pokemonBiosGetLevel(uint32_t pokemon) {
    return pokemonBiosGetLevel(orre_rules_online_memory(pokemon));
}
uint16_t orre_rules_pokemonBiosGetPokemonDataId(uint32_t pokemon) {
    return pokemonBiosGetPokemonDataId(orre_rules_online_memory(pokemon));
}
uint8_t orre_rules_pokemonBiosGetTamagoFlag(uint32_t pokemon) {
    return pokemonBiosGetTamagoFlag(orre_rules_online_memory(pokemon));
}
void orre_rules__ZN11DarkPokemon12setDarkPointEf(uint32_t record, float points) {
    _ZN11DarkPokemon12setDarkPointEf(orre_rules_online_memory(record), points);
}
void orre_rules__ZN11DarkPokemon12setPokemonIDEt(uint32_t record, uint16_t pokemon) {
    _ZN11DarkPokemon12setPokemonIDEt(orre_rules_online_memory(record), pokemon);
}
void orre_rules__ZN11DarkPokemon16setDarkPokemonIDEt(uint32_t record, uint16_t id) {
    _ZN11DarkPokemon16setDarkPokemonIDEt(orre_rules_online_memory(record), id);
}
void orre_rules__ZN11DarkPokemon4initEv(uint32_t record) {
    _ZN11DarkPokemon4initEv(orre_rules_online_memory(record));
}
uint16_t orre_rules__ZNK11DarkPokemon12getPokemonIDEv(uint32_t record) {
    return _ZNK11DarkPokemon12getPokemonIDEv(orre_rules_online_memory(record));
}
int32_t orre_rules__ZNK11DarkPokemon9getStatusEv(uint32_t record) {
    return _ZNK11DarkPokemon9getStatusEv(orre_rules_online_memory(record));
}
float orre_rules__ZNK15DeckDarkPokemon16getInitDarkPointEv(uint32_t record) {
    return _ZNK15DeckDarkPokemon16getInitDarkPointEv(orre_rules_online_memory(record));
}
