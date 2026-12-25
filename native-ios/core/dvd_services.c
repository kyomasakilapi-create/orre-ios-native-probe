#include "dvd_services.h"
#include <stdlib.h>
#include <string.h>
#if defined(ORRE_GC6E01_COMPLETIONS)
#include "colosseum_boot_abi.h"
#include <stdio.h>
#endif
#ifdef ORRE_XD_ASSET_PACKS
void colo_pokemon_packs_init(void);
void colo_pokemon_packs_open(int32_t entry);
#endif
#ifdef ORRE_XD_PLAYER
void colo_hd_models_open(int32_t entry);
#endif

#define OVERLAY_BASE UINT32_C(0xf0000000)
enum { OVERLAY_LIMIT = 2048, DVD_RESULT_CANCELED = -3, DVD_STATE_CANCELED = 10 };
struct OrreDvdOverlay {
    OrreDvdOverlay *older;
    uint32_t entry, offset, length, capacity, from, original_length, head_length;
    int writable;
    unsigned char *head, *tail;
    char *name;
};

static OrreDvd *current;
static int active(const OrreDvd *dvd) {
    return dvd && dvd->reader && dvd->runtime && dvd->dispatch &&
        orre_runtime_active(dvd->runtime) && dvd->generation==dvd->runtime->window->generation &&
        dvd->dispatch->window==dvd->runtime->window && dvd->dispatch->generation==dvd->generation;
}
int orre_dvd_bind(OrreDvd *dvd,OrreRuntime *runtime,OrreDispatchState *dispatch,OrreDiscReader *reader) {
    if(!dvd || !orre_runtime_active(runtime) || !dispatch || !reader || active(current) ||
        dispatch->window!=runtime->window || dispatch->generation!=runtime->generation) return 0;
    OrreDiscLayout layout;
    if(!orre_disc_reader_inspect(reader,&layout) || memcmp(layout.game_id,runtime->window->mem1,6)) return 0;
    *dvd=(OrreDvd){0}; dvd->runtime=runtime; dvd->dispatch=dispatch; dvd->reader=reader; dvd->generation=runtime->generation;
    dvd->disc_size=layout.logical_size; dvd->disc_entries=dvd->next_entry=layout.fst_entries;
    dvd->next_overlay_offset=OVERLAY_BASE;
    ++runtime->dependents; current=dvd;
#ifdef ORRE_XD_ASSET_PACKS
    colo_pokemon_packs_init();
#endif
    return 1;
}
int orre_dvd_unbind(OrreDvd *dvd) {
    if(!active(dvd) || dvd!=current || dvd->pending) return 0;
    while (dvd->overlays) {
        OrreDvdOverlay *old = dvd->overlays;
        dvd->overlays = old->older;
        free(old->head); free(old->tail); free(old->name); free(old);
    }
    --dvd->runtime->dependents; current=NULL; *dvd=(OrreDvd){0}; return 1;
}

static OrreDvdOverlay *latest(uint32_t entry) {
    for (OrreDvdOverlay *file = current->overlays; file; file = file->older)
        if (file->entry == entry) return file;
    return NULL;
}

static int entry_view(uint32_t entry, OrreDiscFile *out) {
    const OrreDvdOverlay *file = latest(entry);
    if (!file) return entry < current->disc_entries && orre_disc_reader_entry(current->reader, entry, out);
    *out = (OrreDiscFile){entry, file->offset, file->length, 0};
    return 1;
}

static int visible_root_file(const char *path, const char *name) {
    while (*path == '/') ++path;
    if (path[0] == '.' && path[1] == '/') path += 2;
    while (*path && *name) {
        unsigned char a = (unsigned char)*path++, b = (unsigned char)*name++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return !*path && !*name;
}

static int find_entry(const char *path, OrreDiscFile *out) {
    for (const OrreDvdOverlay *file = current->overlays; file; file = file->older) {
        if (file->name && visible_root_file(path, file->name)) return entry_view(file->entry, out);
    }
    return orre_disc_reader_find(current->reader, path, out) && entry_view(out->entry, out);
}

uint32_t colo_fst_count(void) { return active(current) ? current->next_entry : 0; }

const char *colo_fst_name(int32_t entry) {
    if (!active(current) || entry < 0 || (uint32_t)entry >= current->next_entry) return NULL;
    if ((uint32_t)entry < current->disc_entries) return orre_disc_reader_entry_name(current->reader, (uint32_t)entry);
    for (const OrreDvdOverlay *file = current->overlays; file; file = file->older)
        if (file->entry == (uint32_t)entry && file->name) return file->name;
    return NULL;
}

int32_t colo_fst_entry(int32_t entry, uint32_t *offset, uint32_t *size, int32_t *directory) {
    OrreDiscFile file;
    if (!active(current) || entry < 0 || !entry_view((uint32_t)entry, &file)) return 0;
    if (offset) *offset = file.offset;
    if (size) *size = file.size;
    if (directory) *directory = file.directory;
    return 1;
}

int32_t colo_fst_find(const char *path, uint32_t *offset, uint32_t *size) {
    OrreDiscFile file;
    if (!active(current) || !path || !find_entry(path, &file) || file.directory) return -1;
    if (offset) *offset = file.offset;
    if (size) *size = file.size;
    return (int32_t)file.entry;
}

static size_t within(uint64_t length, size_t request) { return length < request ? (size_t)length : request; }

static size_t read_span(OrreDvd *dvd, unsigned char *out, uint64_t offset, size_t length) {
    if (offset < dvd->disc_size) {
        size_t n = within(dvd->disc_size - offset, length);
        int measured = orre_runtime_work_begin(dvd->runtime, ORRE_WORK_DVD_READ);
        const int result = orre_disc_reader_read(dvd->reader, offset, out, n);
        orre_runtime_work_end(dvd->runtime, ORRE_WORK_DVD_READ, measured);
        return result ? n : 0;
    }
    for (const OrreDvdOverlay *file = dvd->overlays; file; file = file->older) {
        if (offset < file->offset || offset - file->offset >= file->capacity) continue;
        uint32_t at = (uint32_t)(offset - file->offset);
        size_t n = within(file->capacity - at, length), left = n;
        if (at < file->head_length) {
            size_t part = within(file->head_length - at, left);
            memcpy(out, file->head + at, part);
            at += (uint32_t)part; out += part; left -= part;
        }
        uint32_t original_end = file->head_length + file->original_length;
        if (left && at < original_end) {
            size_t part = within(original_end - at, left);
            if (read_span(dvd, out, (uint64_t)file->from + at - file->head_length, part) != part) return 0;
            at += (uint32_t)part; out += part; left -= part;
        }
        if (left && file->tail) memcpy(out, file->tail + at - original_end, left);
        else if (left) memset(out, 0, left);
        return n;
    }
    return 0;
}

int64_t colo_disc_read(void *destination, uint64_t offset, uint64_t length) {
    if (!active(current) || !destination || length > SIZE_MAX || length > INT64_MAX) return 0;
    return (int64_t)read_span(current, destination, offset, (size_t)length);
}

static unsigned char *copy_bytes(const void *source, uint32_t size) {
    if (!size || !source) return NULL;
    unsigned char *copy = malloc(size);
    if (copy) memcpy(copy, source, size);
    return copy;
}

static int add_overlay(OrreDvdOverlay overlay, const void *head, const void *tail, uint32_t tail_length,
                       const char *name) {
    uint64_t offset = current->next_overlay_offset;
    uint64_t end = offset + (overlay.capacity ? overlay.capacity : 1u);
    if (end > UINT32_MAX || offset < current->disc_size) return 0;
    unsigned count = 0;
    for (const OrreDvdOverlay *p = current->overlays; p; p = p->older) if (++count == OVERLAY_LIMIT) return 0;
    OrreDvdOverlay *file = malloc(sizeof *file);
    if (!file) return 0;
    overlay.head = copy_bytes(head, overlay.head_length);
    overlay.tail = copy_bytes(tail, tail_length);
    if (name) overlay.name = (char *)copy_bytes(name, (uint32_t)strlen(name) + 1);
    if ((overlay.head_length && !overlay.head) || (tail_length && !overlay.tail) || (name && !overlay.name)) {
        free(overlay.head); free(overlay.tail); free(overlay.name); free(file);
        return 0;
    }
    overlay.offset = (uint32_t)offset;
    overlay.older = current->overlays;
    *file = overlay;
    current->overlays = file;
    current->next_overlay_offset = (end + 31) & ~UINT64_C(31);
    return 1;
}

int32_t colo_disc_rebuild(int32_t entry, const uint8_t *head, uint32_t head_size, uint32_t from,
                          const uint8_t *tail, uint32_t tail_size) {
    OrreDiscFile original;
    if (!active(current) || entry < 0 || !entry_view((uint32_t)entry, &original) || original.directory ||
        from > original.size) return 0;
    uint32_t original_length = original.size - from;
    uint64_t length = (uint64_t)head_size + original_length + tail_size;
    if (length > UINT32_MAX || (uint64_t)original.offset + from > UINT32_MAX) return 0;
    OrreDvdOverlay file = {.entry=(uint32_t)entry, .length=(uint32_t)length, .capacity=(uint32_t)length,
                           .from=original.offset + from, .original_length=original_length, .head_length=head_size};
    return add_overlay(file, head, tail, tail_size, NULL);
}

int32_t colo_disc_overlay(int32_t entry, const uint8_t *head, uint32_t head_size,
                          const uint8_t *tail, uint32_t tail_size) {
    return colo_disc_rebuild(entry, head, head_size, head_size, tail, tail_size);
}

static int32_t add_root_file(const char *name, const uint8_t *data, uint32_t size, uint32_t capacity, int writable) {
    if (!active(current) || !name || !*name || strlen(name) > 255 || strchr(name, '/') || strchr(name, '\\') ||
        !strcmp(name, ".") || !strcmp(name, "..") || current->next_entry > INT32_MAX) return -1;
    OrreDiscFile existing;
    if (find_entry(name, &existing)) return -1;
    OrreDvdOverlay file = {.entry=current->next_entry, .length=size, .capacity=capacity,
                           .head_length=size, .writable=writable};
    return add_overlay(file, data, NULL, 0, name) ? (int32_t)current->next_entry++ : -1;
}

int32_t colo_disc_add_file(const char *name, const uint8_t *data, uint32_t size) {
    return add_root_file(name, data, size, size, 0);
}

int32_t colo_disc_add_space(const char *name, uint32_t capacity) {
    return capacity ? add_root_file(name, NULL, 0, capacity, 1) : -1;
}

int32_t colo_disc_fill(int32_t entry, const uint8_t *data, uint32_t size) {
    if (!active(current) || entry < 0) return 0;
    OrreDvdOverlay *file = latest((uint32_t)entry);
    if (!file || !file->writable || size > file->capacity) return 0;
    unsigned char *copy = copy_bytes(data, size);
    if (size && !copy) return 0;
    free(file->head);
    file->head = copy;
    file->head_length = file->length = size;
    return 1;
}
static unsigned char *information(const void *p,uint32_t *address) {
    if(!active(current)) return NULL;
    return orre_guest_checked(current->runtime->window,p,0x3c,address);
}
static OrreDvdHandle *handle(const void *p,unsigned char **data) {
    uint32_t address; unsigned char *info=information(p,&address);
    if(!info) return NULL;
    for(size_t i=0;i<ORRE_DVD_HANDLES;++i) if(current->handles[i].address==address) {
        if(data) *data=info;
        return current->handles+i;
    }
    return NULL;
}
void DVDInit(void) { if(!active(current)) abort(); current->initialized=1; }
int32_t DVDConvertPathToEntrynum(const void *path) {
    if(!active(current)) return -1;
    char name[4096]; OrreDiscFile file;
    if(!orre_guest_string(current->runtime->window,path,name,sizeof(name)) ||
       !find_entry(name,&file)) return -1;
    return (int32_t)file.entry;
}
int32_t DVDFastOpen(int32_t entry,void *pointer) {
    uint32_t address; unsigned char *info=information(pointer,&address); OrreDiscFile file;
    if(!info || entry<0 || !entry_view((uint32_t)entry,&file) || file.directory) return 0;
    OrreDvdHandle *slot=NULL;
    for(size_t i=0;i<ORRE_DVD_HANDLES;++i) {
        OrreDvdHandle *h=current->handles+i;
        if(h->address==address) { if(h->pending) return 0; slot=h; break; }
        if(!slot && !h->address) slot=h;
    }
    if(!slot) return 0;
#ifdef ORRE_XD_ASSET_PACKS
    colo_pokemon_packs_open(entry);
#endif
#ifdef ORRE_XD_PLAYER
    colo_hd_models_open(entry);
#endif
#if defined(ORRE_XD_ASSET_PACKS) || defined(ORRE_XD_PLAYER)
    if(!entry_view((uint32_t)entry,&file)) return 0;
#endif
    *slot=(OrreDvdHandle){.owner=current,.address=address,.offset=file.offset,.size=file.size,.serial=++current->serial};
    memset(info,0,0x3c); orre_write_be32(info+0x30,file.offset); orre_write_be32(info+0x34,file.size); return 1;
}
int32_t DVDOpen(const void *path,void *info) {
    int32_t entry=DVDConvertPathToEntrynum(path); return entry<0 ? 0 : DVDFastOpen(entry,info);
}
int32_t DVDClose(void *pointer) {
    unsigned char *info; OrreDvdHandle *h=handle(pointer,&info);
    if(!h || h->pending) return 0;
    memset(info,0,0x3c); *h=(OrreDvdHandle){0}; return 1;
}
#if defined(ORRE_GC6E01_COMPLETIONS)
enum { TraceRead = 1, TraceReadResult = 2, TraceQueued = 4, TraceDelivered = 8, TraceRejection = 16 };

static void trace_dvd(OrreDvd *dvd, uint32_t flag, const char *phase, int32_t value, uint32_t callback) {
    if (!dvd->runtime->xd_diagnostic_mode || dvd->startup_trace & flag) return;
    dvd->startup_trace |= flag;
    char message[160];
    snprintf(message, sizeof message, "GC6E01 DVD｜%s ／ 値=%d ／ 完了先=%08x", phase, value, callback);
    orre_gc6e01_boot_trace(message);
}
#endif

static int32_t read_file(OrreDvdHandle *h,unsigned char *info,void *pointer,int32_t length,int32_t offset) {
    if(length<0 || offset<0 || orre_read_be32(info+0x30)!=h->offset || orre_read_be32(info+0x34)!=h->size) return -1;
    uint32_t n=(uint32_t)offset>=h->size ? 0 : h->size-(uint32_t)offset;
    if(n>(uint32_t)length) n=(uint32_t)length;
    uint32_t address=0; void *buffer=NULL;
    if(n && !(buffer=orre_guest_checked(current->runtime->window,pointer,n,&address))) return -1;
    if(n) {
#if defined(ORRE_GC6E01_COMPLETIONS)
        trace_dvd(current, TraceRead, "読込開始（要求バイト）", (int32_t)n, 0);
#endif
        const int read_ok = read_span(current,buffer,(uint64_t)h->offset+(uint32_t)offset,n)==n;
#if defined(ORRE_GC6E01_COMPLETIONS)
        trace_dvd(current, TraceReadResult, "読込から復帰（結果）", read_ok ? (int32_t)n : -1, 0);
#endif
        if(!read_ok) return -1;
    }
    orre_write_be32(info+8,1); orre_write_be32(info+0x10,(uint32_t)offset); orre_write_be32(info+0x14,(uint32_t)length);
    orre_write_be32(info+0x18,address); orre_write_be32(info+0x1c,n); orre_write_be32(info+0x20,n);
    return (int32_t)n;
}
int32_t DVDReadPrio(void *pointer,void *buffer,int32_t length,int32_t offset,int32_t priority) {
    (void)priority; unsigned char *info; OrreDvdHandle *h=handle(pointer,&info);
    if(!h || h->pending) return -1;
    int32_t result=read_file(h,info,buffer,length,offset);
    orre_write_be32(info+0xc,result<0 ? UINT32_MAX : 0); return result;
}
static void done(void *context,int32_t result,uint32_t serial) {
    OrreDvdHandle *h=context; OrreDvd *dvd=h->owner;
    if(!active(dvd) || !h->pending || h->serial!=serial) abort();
    uint32_t address=h->address,callback=h->callback;
    unsigned char *info=orre_guest_pointer(dvd->runtime->window,address,0x3c);
    if(!info) abort();
    h->pending=0; h->callback=0; --dvd->pending;
    orre_write_be32(info+0xc,result==DVD_RESULT_CANCELED ? DVD_STATE_CANCELED : result<0 ? UINT32_MAX : 0);
    if(callback) {
#if defined(ORRE_GC6E01_COMPLETIONS)
        trace_dvd(dvd, TraceDelivered, "非同期の完了を通知（結果）", result, callback);
#endif
        OrreNativeFunction function=orre_dispatch_lookup(dvd->dispatch,callback);
        if(!function) abort();
        ((void (*)(int32_t,void *))function)(result,info);
    }
}
int orre_dvd_shutdown(OrreDvd *dvd) {
    if(!active(dvd) || dvd!=current || dvd->runtime->polling) return 0;
    for(size_t i=0;i<ORRE_DVD_HANDLES;++i) {
        OrreDvdHandle *h=dvd->handles+i;
        if(!h->pending) continue;
        if(orre_runtime_remove_events(dvd->runtime,done,h)!=1) abort();
        unsigned char *info=orre_guest_pointer(dvd->runtime->window,h->address,0x3c);
        if(!info) abort();
        orre_write_be32(info+0xc,DVD_STATE_CANCELED); h->pending=0; h->callback=0; --dvd->pending;
    }
    return orre_dvd_unbind(dvd);
}
static int callback_address(void *pointer,uint32_t *address) {
    *address=0; if(!pointer) return 1;
    const int valid = orre_guest_logical(current->runtime->window,pointer,address) &&
        orre_dispatch_lookup(current->dispatch,(uintptr_t)pointer)!=NULL;
#if defined(ORRE_GC6E01_COMPLETIONS)
    if (!valid) trace_dvd(current, TraceRejection, "完了先のアドレスを関数表で確認できません", -1, *address);
#endif
    return valid;
}
static int post(OrreDvdHandle *h,unsigned char *info,uint32_t callback,int32_t result) {
#if defined(ORRE_GC6E01_COMPLETIONS)
    if(!orre_runtime_enqueue_completion(current->runtime,done,h,result,h->serial,0)) return 0;
#else
    if(!orre_runtime_enqueue(current->runtime,done,h,result,h->serial)) return 0;
#endif
    h->pending=1; h->callback=callback; ++current->pending;
#if defined(ORRE_GC6E01_COMPLETIONS)
    if (callback) trace_dvd(current, TraceQueued, "非同期の完了を登録（結果）", result, callback);
#endif
    orre_write_be32(info+0xc,1); orre_write_be32(info+0x28,callback); orre_write_be32(info+0x38,callback); return 1;
}
int32_t DVDReadAsyncPrio(void *pointer,void *buffer,int32_t length,int32_t offset,void *callback,int32_t priority) {
    (void)priority; unsigned char *info; OrreDvdHandle *h=handle(pointer,&info); uint32_t cb;
    if(!h || h->pending || current->runtime->pending==ORRE_EVENT_LIMIT || !callback_address(callback,&cb)) return 0;
    int32_t result=read_file(h,info,buffer,length,offset); return post(h,info,cb,result);
}
int32_t DVDSeekAsyncPrio(void *pointer,int32_t offset,void *callback,int32_t priority) {
    (void)priority; unsigned char *info; OrreDvdHandle *h=handle(pointer,&info); uint32_t cb;
    if(!h || h->pending || offset<0 || current->runtime->pending==ORRE_EVENT_LIMIT ||
       !callback_address(callback,&cb) || (uint32_t)offset>h->size) return 0;
    orre_write_be32(info+8,2); orre_write_be32(info+0x10,(uint32_t)offset); orre_write_be32(info+0x20,0);
    return post(h,info,cb,0);
}
int32_t DVDCancel(void *pointer) {
    OrreDvdHandle *h=handle(pointer,NULL);
    if(!h) return -1;
    if(!h->pending) return 0;
    // I/O is performed on the guest thread. Remove the queued completion
    // before reporting cancellation so it cannot also deliver success.
    if(orre_runtime_remove_events(current->runtime,done,h)!=1) return -1;
    const int32_t interrupts=OSDisableInterrupts();
    done(h,DVD_RESULT_CANCELED,h->serial);
    OSRestoreInterrupts(interrupts);
    return 0;
}
int32_t DVDGetCommandBlockStatus(void *pointer) {
    if(!active(current)) return -1;
    orre_runtime_poll(current->runtime);
    const unsigned char *block=orre_guest_checked(current->runtime->window,pointer,0x30,NULL);
    if(!block) return -1;
    int32_t state=(int32_t)orre_read_be32(block+0xc);
    return state==3 ? 1 : state;
}
int32_t DVDGetDriveStatus(void) {
    if(!active(current)) return 4;
    orre_runtime_poll(current->runtime); return 0;
}
void *DVDGetCurrentDiskID(void) { return active(current) ? current->runtime->window->mem1 : NULL; }
void DVDSetAutoFatalMessaging(int32_t enabled) { if(!active(current)) abort(); current->auto_fatal=!!enabled; }
