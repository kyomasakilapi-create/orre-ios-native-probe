#ifndef ORRE_GUEST_ACCESS_H
#define ORRE_GUEST_ACCESS_H
#include "guest_window.h"
int orre_guest_logical(const OrreGuestWindow *window, const void *pointer, uint32_t *address);
void *orre_guest_pointer(OrreGuestWindow *window, uint32_t address, size_t length);
void *orre_guest_checked(OrreGuestWindow *window, const void *pointer, size_t length, uint32_t *address);
int orre_guest_string(OrreGuestWindow *window, const void *pointer, char *destination, size_t capacity);
static inline uint32_t orre_read_be32(const unsigned char *p) {
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
static inline void orre_write_be32(unsigned char *p, uint32_t value) {
    p[0]=(unsigned char)(value>>24); p[1]=(unsigned char)(value>>16); p[2]=(unsigned char)(value>>8); p[3]=(unsigned char)value;
}
#endif
