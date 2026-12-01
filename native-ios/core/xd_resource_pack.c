#include "runtime_core.h"
#include <stdlib.h>

void *orre_rules_online_memory(uint32_t address);
uint32_t orre_rules_pack_model(uint32_t index, uint32_t variant, uint32_t group, uint32_t resource);
void *GSresGetResource(uint32_t group, uint32_t resource);
void GSmodelEnableColorSwap(void *model, void *channels);
void GSmodelEnableModulation(void *model, void *color);
_Bool esabaGetPokemonIsRare(int32_t place);
_Bool peopleReadObject(uint32_t group, uint32_t object, uint32_t model);
int32_t peopleSetMotion(uint32_t group, uint32_t object, int32_t motion, int32_t frame, _Bool loop);

static uint32_t address_of(const void *pointer, size_t length) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, length, &address)) abort();
    return address;
}

uint32_t colo_pack_model(uint32_t index, uint32_t variant, void *group, void *resource) {
    return orre_rules_pack_model(index, variant, address_of(group, 4), address_of(resource, 4));
}

uint32_t orre_rules_GSresGetResource(uint32_t group, uint32_t resource) {
    return address_of(GSresGetResource(group, resource), 1);
}

void orre_rules_GSmodelEnableColorSwap(uint32_t model, uint32_t channels) {
    GSmodelEnableColorSwap(orre_rules_online_memory(model), channels ? orre_rules_online_memory(channels) : NULL);
}

void orre_rules_GSmodelEnableModulation(uint32_t model, uint32_t color) {
    GSmodelEnableModulation(orre_rules_online_memory(model), color ? orre_rules_online_memory(color) : NULL);
}

uint8_t orre_rules_esabaGetPokemonIsRare(int32_t place) { return esabaGetPokemonIsRare(place); }

uint8_t orre_rules_peopleReadObject(uint32_t group, uint32_t object, uint32_t model) {
    return peopleReadObject(group, object, model);
}

int32_t orre_rules_peopleSetMotion(uint32_t group, uint32_t object, int32_t motion, int32_t frame, uint8_t loop) {
    return peopleSetMotion(group, object, motion, frame, (_Bool)loop);
}
