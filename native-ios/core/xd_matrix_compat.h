#ifndef ORRE_XD_MATRIX_COMPAT_H
#define ORRE_XD_MATRIX_COMPAT_H

#include "colo.h"

void *orre_xd_matrix_copy_buffer(uint32_t address);
float orre_xd_matrix_read(uint32_t address);
void orre_xd_matrix_write(uint32_t address, float value);

/* mtx.c からの固定アドレス参照を、現在のゲスト窓へ切り替える。G は48バイトのコピー専用。 */
#define G(address) orre_xd_matrix_copy_buffer(address)
#define rdf32(address) orre_xd_matrix_read(address)
#define wrf32(address, value) orre_xd_matrix_write(address, value)

#endif
