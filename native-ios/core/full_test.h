#ifndef ORRE_FULL_TEST_H
#define ORRE_FULL_TEST_H
#include <stddef.h>
/* アプリとMacの同じ入口。ROMを含まない合成ISOで全項目を2回実行する。 */
int orre_probe_run_all(const char *fixture,char *message,size_t capacity);
#endif
