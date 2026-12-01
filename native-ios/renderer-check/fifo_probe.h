#ifndef ORRE_FIFO_DEVICE_PROBE_H
#define ORRE_FIFO_DEVICE_PROBE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
int orre_fifo_device_test(const char *directory,unsigned char *rgba,size_t bytes,char *message,size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
