#ifndef ORRE_RUNTIME_TEST_H
#define ORRE_RUNTIME_TEST_H
#include <stddef.h>
/* 原作データを含まない合成ISOで実行。呼出しは直列化する。 */
int orre_runtime_services_self_test(const char *path,char *message,size_t capacity);
#endif
