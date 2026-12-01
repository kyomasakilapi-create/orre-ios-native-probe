// 固定版card.cの後ろに取り込み、カードの一覧とアトミックな置換処理を共有する。
static CFile *native_card_file(s32 file) {
    load_dir();
    return file >= 0 && file < MAXFILES && files[file].used ? &files[file] : NULL;
}

static int native_card_remove_auxiliary(const char *name, const char *extension) {
    char path[600];
    path_of(name, extension, path, sizeof path);
    return remove(path) && errno != ENOENT;
}

static s32 native_card_delete(CFile *file) {
    char path[600];
    path_of(file->name, "dat", path, sizeof path);
    if (remove(path) && errno != ENOENT) return IOERROR;
    file->used = 0;
    int stat_error = native_card_remove_auxiliary(file->name, "stat");
    int attr_error = native_card_remove_auxiliary(file->name, "attr");
    sync_dir();
    return stat_error || attr_error ? IOERROR : READY;
}

s32 orre_rules_CARDCreateAsync(s32 channel, gptr name, u32 length, gptr info, gptr callback) {
    if (nocard(channel)) return done(channel, callback, NOCARD);
    load_dir();
    const char *filename = G(name);
    size_t name_length = strlen(filename);
    if (!name_length || name_length > 32) return done(channel, callback, NAMETOOLONG);
    if (find(filename) >= 0) return done(channel, callback, EXIST);
    if (!length || length % SECTOR) return done(channel, callback, IOERROR);
    if (used_blocks() + length / SECTOR > BLOCKS) return done(channel, callback, INSSPACE);

    for (s32 index = 0; index < MAXFILES; ++index) {
        if (files[index].used) continue;
        CFile entry = {.used=1, .size=length};
        memcpy(entry.name, filename, name_length);
        memcpy(entry.stat, filename, name_length);
        char data_path[600], stat_path[600];
        path_of(filename, "dat", data_path, sizeof data_path);
        path_of(filename, "stat", stat_path, sizeof stat_path);
        if (native_card_remove_auxiliary(filename, "attr") ||
            write_whole(stat_path, entry.stat, sizeof entry.stat, 0)) return done(channel, callback, IOERROR);
        // .dat がカードの目録に加わるのは、メタデータの保存が済んだ後。
        if (write_whole(data_path, NULL, 0, length)) {
            remove(stat_path);
            return done(channel, callback, IOERROR);
        }
        files[index] = entry;
        fill_info(info, channel, index);
        return done(channel, callback, READY);
    }
    return done(channel, callback, INSSPACE);
}

s32 orre_rules_CARDWriteAsync(gptr info, gptr source, s32 length, s32 offset, gptr callback) {
    s32 channel = (s32)rd32(info);
    if (nocard(channel)) return done(channel, callback, NOCARD);
    CFile *file = native_card_file((s32)rd32(info + 4));
    if (!file) return done(channel, callback, NOFILE);
    if (length < 0 || offset < 0 || (u32)offset > file->size || (u32)length > file->size - (u32)offset)
        return done(channel, callback, IOERROR);
    char path[600];
    path_of(file->name, "dat", path, sizeof path);
    if (length && write_range(path, file->size, G(source), (u32)length, (u32)offset))
        return done(channel, callback, IOERROR);
    return done(channel, callback, READY);
}

s32 orre_rules_CARDSetStatusAsync(s32 channel, s32 index, gptr status, gptr callback) {
    if (nocard(channel)) return done(channel, callback, NOCARD);
    CFile *file = native_card_file(index);
    if (!file) return done(channel, callback, NOFILE);
    char path[600];
    path_of(file->name, "stat", path, sizeof path);
    const void *contents = G(status);
    if (write_whole(path, contents, sizeof file->stat, 0)) return done(channel, callback, IOERROR);
    memcpy(file->stat, contents, sizeof file->stat);
    return done(channel, callback, READY);
}

s32 orre_rules_CARDSetAttributesAsync(s32 channel, s32 index, u8 attributes, gptr callback) {
    if (nocard(channel)) return done(channel, callback, NOCARD);
    CFile *file = native_card_file(index);
    if (!file) return done(channel, callback, NOFILE);
    char path[600];
    path_of(file->name, "attr", path, sizeof path);
    return done(channel, callback, write_whole(path, &attributes, 1, 0) ? IOERROR : READY);
}

s32 orre_rules_CARDGetAttributes(s32 channel, s32 index, gptr attributes) {
    if (nocard(channel)) return NOCARD;
    CFile *file = native_card_file(index);
    if (!file) return NOFILE;
    char path[600];
    path_of(file->name, "attr", path, sizeof path);
    FILE *stream = fopen(path, "rb");
    int value = 0;
    if (stream) {
        value = fgetc(stream);
        int failed = fclose(stream);
        if (value == EOF || failed) return IOERROR;
    } else if (errno != ENOENT) {
        return IOERROR;
    }
    if (attributes) wr8(attributes, (u8)value);
    return READY;
}

s32 orre_rules_CARDDeleteAsync(s32 channel, gptr name, gptr callback) {
    if (nocard(channel)) return done(channel, callback, NOCARD);
    load_dir();
    CFile *file = native_card_file(find(G(name)));
    return done(channel, callback, file ? native_card_delete(file) : NOFILE);
}

s32 orre_rules_CARDFormatAsync(s32 channel, gptr callback) {
    if (nocard(channel)) return done(channel, callback, NOCARD);
    load_dir();
    s32 result = READY;
    for (s32 i = 0; i < MAXFILES; ++i) {
        if (files[i].used && native_card_delete(&files[i]) != READY) result = IOERROR;
    }
    return done(channel, callback, result);
}

s32 orre_rules_CARDCancel(gptr info) {
    s32 channel = (s32)rd32(info);
    if (nocard(channel)) return NOCARD;
    // 読書きは通知を登録する前に確定する。この時点で取り消せる転送は残らない。
    return native_card_file((s32)rd32(info + 4)) ? READY : NOFILE;
}
