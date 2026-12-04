#ifndef ORRE_COLOSSEUM_REL_LAYOUT_H
#define ORRE_COLOSSEUM_REL_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t raw_offset;
    uint32_t size;
} OrreGc6e01RelSection;

typedef struct {
    uint32_t id, base, size, bss, bss_size;
    const OrreGc6e01RelSection *sections;
    size_t section_count;
    uint32_t entry_addresses[3]; /* prolog、epilog、unresolved の順。 */
    uint8_t disc_sha1[20];
} OrreGc6e01RelLayout;

typedef struct {
    uint32_t address, size;
} OrreGc6e01DolRange;

typedef struct {
    const OrreGc6e01RelLayout *layout;
    unsigned char *image; /* 未リンクのヘッダーを持つ画像と、それに続くBSS。 */
} OrreGc6e01RelStage;

/* 固定版の配置と未リンク画像の構造を照合する。 */
int orre_gc6e01_rel_image_matches(const OrreGc6e01RelLayout *layout, const void *image, size_t size);
int orre_gc6e01_rel_executable_address(const OrreGc6e01RelLayout *layout, uint32_t address);
/* 同じ未リンク画像を固定版の構造とSHA-1で照合する。再配置や実行解禁は行わない。
 * 呼出し側は照合から再配置の開始まで、画像を変更せずに保持する。 */
const OrreGc6e01RelLayout *orre_gc6e01_rel_verify_image(const void *image, size_t size);

/* 構造・再配置の範囲だけを検査する。DOL範囲には、照合済みのDOL/BSSの範囲を渡す。
 * 他のRELが現在ロード済みか、再配置の値を命令に収められるかは別途検証する。 */
int orre_gc6e01_rel_relocations_valid(const OrreGc6e01RelLayout *layout, const void *image, size_t size,
                                    const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count);

/* 照合済みDOL/BSSの範囲と、処理中に有効性を維持する既存REL配置を渡す。
 * 入力と別の空の出力構造体を渡し、成功時に私有の再配置済みコピーを受け取る。
 * ゲストへの掲載、ヘッダーの書換え、入口の呼出しは行わない。 */
int orre_gc6e01_rel_stage_image(const void *image, size_t size, const OrreGc6e01DolRange *dol_ranges,
                              size_t dol_range_count, const OrreGc6e01RelLayout *const *linked,
                              size_t linked_count, OrreGc6e01RelStage *stage);
void orre_gc6e01_rel_release_stage(OrreGc6e01RelStage *stage);

/* 登録表ツールから生成する。リンク・解禁前に候補アドレスを実行しない。 */
extern const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[];
extern const size_t orre_gc6e01_rel_layout_count;

#endif
