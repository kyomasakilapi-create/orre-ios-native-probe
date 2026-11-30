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
typedef struct {
    uint32_t entry, arena_low, arena_high;
    uint64_t loaded_bytes;
} OrreDiscBoot;
typedef struct {
    char game_id[7];
    uint8_t disc_number, revision, dol_sha1[20];
    uint64_t dol_size;
} OrreDiscRevision;

OrreDiscReader *orre_disc_reader_open(OrreReadAt read_at, void *context, uint64_t size, char *error, size_t capacity);
void orre_disc_reader_close(OrreDiscReader *reader);
int orre_disc_reader_read(OrreDiscReader *reader, uint64_t offset, void *destination, size_t size);
const char *orre_disc_reader_error(const OrreDiscReader *reader);
int orre_disc_reader_inspect(OrreDiscReader *reader, OrreDiscLayout *layout);
/* DOLヘッダーから最後のセクション末尾まで（間隙を含む）を照合する。
 * 全ディスク・全アセットの同一性を保証するAPIではない。 */
int orre_disc_reader_revision(OrreDiscReader *reader, OrreDiscRevision *revision);
int orre_disc_revision_is_pinned_xd(const OrreDiscRevision *revision);
/* 初回配置専用。呼出側が新規に確保した24MiBの読み書き領域を初期化する。
 * 元のPowerPC命令もデータとしてのみ配置し、実行しない。失敗時は領域をゼロに戻す。
 * スタック・OS・関数テーブル等の起動処理を完成させるAPIではない。 */
int orre_disc_reader_load_mem1(OrreDiscReader *reader, void *memory, size_t size, OrreDiscBoot *boot);
/* ROMを使わないPRNG・パック・SHA-1の自己検証。 */
int orre_disc_reader_self_test(char *message, size_t capacity);
#endif
