#ifndef ORRE_DISC_READER_H
#define ORRE_DISC_READER_H
#include <stddef.h>
#include <stdint.h>

/* 同じreaderの並列利用は不可。read_atのcontextはcloseまで呼出側が保持する。 */
typedef int (*OrreReadAt)(void *context, uint64_t offset, void *destination, size_t size);
typedef struct OrreDiscReader OrreDiscReader;
typedef struct {
    char game_id[7];
    int rvz;
    uint32_t codec, chunk_size, dol_entry, code_sections, data_sections;
    uint32_t fst_entries, file_count, bss_size;
    uint64_t physical_size, logical_size, dol_bytes_read;
} OrreDiscLayout;

OrreDiscReader *orre_disc_reader_open(OrreReadAt read_at, void *context, uint64_t size, char *error, size_t capacity);
void orre_disc_reader_close(OrreDiscReader *reader);
int orre_disc_reader_read(OrreDiscReader *reader, uint64_t offset, void *destination, size_t size);
const char *orre_disc_reader_error(const OrreDiscReader *reader);
int orre_disc_reader_inspect(OrreDiscReader *reader, OrreDiscLayout *layout);
/* ROMを使わないPRNG・パック・SHA-1の自己検証。 */
int orre_disc_reader_self_test(char *message, size_t capacity);
#endif
