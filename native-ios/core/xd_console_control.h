#ifndef ORRE_XD_CONSOLE_CONTROL_H
#define ORRE_XD_CONSOLE_CONTROL_H
#include "runtime_core.h"

int orre_console_reset_state(OrreRuntime *runtime, int pressed, uint32_t code);
int orre_console_reset_callbacks(OrreRuntime *runtime, int final);
int orre_console_dispatch_error(OrreRuntime *runtime, uint16_t error, void *context, uint32_t status, uint32_t address);
#endif
