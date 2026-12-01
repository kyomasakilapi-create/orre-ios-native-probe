#include "xd_rel.h"
#include "function_dispatch.h"
#include <stdlib.h>
#include <string.h>

enum { REL_STACKS = 4, REL_STACK_SIZE = 0x10000 };

uint32_t orre_rules_rel_execute(uint32_t entry, uint32_t stack, const uint32_t *arguments);
uint32_t orre_game_call_words(uint32_t entry, const uint32_t *words);
uint32_t orre_rules_read32(uint32_t address);

uint32_t orre_rules_rel_instruction(uint32_t address) {
    if (!orre_rel_has_code(orre_runtime_current(), address)) abort();
    return orre_rules_read32(address);
}

uint32_t orre_rules_rel_branch(uint32_t address, const uint32_t *arguments) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!orre_rel_has_code(runtime, address)) return orre_game_call_words(address, arguments);
    if (runtime->rel_depth == REL_STACKS) abort();
    if (!runtime->rel_stack) {
        runtime->rel_stack = orre_guest_low_alloc(runtime->window, REL_STACKS * REL_STACK_SIZE);
        if (!runtime->rel_stack) abort();
    }
    uint32_t stack = runtime->rel_stack + runtime->rel_depth * REL_STACK_SIZE;
    ++runtime->rel_depth;
    uint32_t result = orre_rules_rel_execute(address, stack, arguments);
    --runtime->rel_depth;
    return result;
}

void orre_rel_call(void *function) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_logical(runtime->window, function, &address) || !address) abort();
    if (!orre_rel_has_code(runtime, address)) {
        const char *signature = orre_dispatch_word_signature(address);
        if (!signature || strcmp(signature, "v")) abort();
    }
    const uint32_t arguments[8] = {0};
    (void)orre_rules_rel_branch(address, arguments);
}
