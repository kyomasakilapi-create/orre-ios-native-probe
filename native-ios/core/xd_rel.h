#ifndef ORRE_XD_REL_H
#define ORRE_XD_REL_H
#include "runtime_core.h"

int orre_rel_link(OrreRuntime *runtime, void *module, void *bss);
int orre_rel_unlink(OrreRuntime *runtime, void *module);
int orre_rel_has_code(OrreRuntime *runtime, uint32_t address);
#endif
