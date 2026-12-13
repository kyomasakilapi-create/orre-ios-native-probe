#ifndef ORRE_XD_CONSOLE_CONTROL_H
#define ORRE_XD_CONSOLE_CONTROL_H
#include "runtime_core.h"

enum { ORRE_RESET_RESTART, ORRE_RESET_HOT, ORRE_RESET_SHUTDOWN };

int orre_console_reset_state(OrreRuntime *runtime, int pressed, uint32_t code);
int orre_console_reset_callbacks(OrreRuntime *runtime, int final);
void OSResetSystem(int32_t mode, uint32_t code, int32_t force_menu);
/* 起動側が呼び、終了準備が済んだ要求を一度だけ受け取る。 */
int orre_console_take_reset(OrreRuntime *runtime, OrreResetRequest *request);
void orre_gc6e01_set_error_handler(uint32_t error, const void *handler);
int orre_console_dispatch_error(OrreRuntime *runtime, uint16_t error, void *context, uint32_t status, uint32_t address);
#endif
