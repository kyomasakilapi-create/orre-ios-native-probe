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
} OrreGc6e01RelLayout;

/* 固定版の配置と未リンク画像の構造を照合する。内容ハッシュと再配置先の検証は別工程。 */
int orre_gc6e01_rel_image_matches(const OrreGc6e01RelLayout *layout, const void *image, size_t size);
int orre_gc6e01_rel_executable_address(const OrreGc6e01RelLayout *layout, uint32_t address);

/* 登録表ツールから生成する。リンク・解禁前に候補アドレスを実行しない。 */
extern const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[];
extern const size_t orre_gc6e01_rel_layout_count;

#endif
