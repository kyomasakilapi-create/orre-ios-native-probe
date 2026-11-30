#include "dvd_services.h"
#include <string.h>
extern void abort(void) __attribute__((noreturn));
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
    ++runtime->dependents; current=dvd; return 1;
}
int orre_dvd_unbind(OrreDvd *dvd) {
    if(!active(dvd) || dvd!=current || dvd->pending) return 0;
    --dvd->runtime->dependents; current=NULL; *dvd=(OrreDvd){0}; return 1;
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
       !orre_disc_reader_find(current->reader,name,&file)) return -1;
    return (int32_t)file.entry;
}
int32_t DVDFastOpen(int32_t entry,void *pointer) {
    uint32_t address; unsigned char *info=information(pointer,&address); OrreDiscFile file;
    if(!info || entry<0 || !orre_disc_reader_entry(current->reader,(uint32_t)entry,&file) || file.directory) return 0;
    OrreDvdHandle *slot=NULL;
    for(size_t i=0;i<ORRE_DVD_HANDLES;++i) {
        OrreDvdHandle *h=current->handles+i;
        if(h->address==address) { if(h->pending) return 0; slot=h; break; }
        if(!slot && !h->address) slot=h;
    }
    if(!slot) return 0;
    *slot=(OrreDvdHandle){current,address,(uint32_t)entry,++current->serial,0,0};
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
static int32_t read_file(OrreDvdHandle *h,unsigned char *info,void *pointer,int32_t length,int32_t offset) {
    OrreDiscFile file;
    if(length<0 || offset<0 || !orre_disc_reader_entry(current->reader,h->entry,&file)) return -1;
    if(orre_read_be32(info+0x30)!=file.offset || orre_read_be32(info+0x34)!=file.size) return -1;
    uint32_t n=(uint32_t)offset>=file.size ? 0 : file.size-(uint32_t)offset;
    if(n>(uint32_t)length) n=(uint32_t)length;
    uint32_t address=0; void *buffer=NULL;
    if(n && !(buffer=orre_guest_checked(current->runtime->window,pointer,n,&address))) return -1;
    if(n && !orre_disc_reader_read_file(current->reader,h->entry,(uint32_t)offset,buffer,n)) return -1;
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
    orre_write_be32(info+0xc,result<0 ? UINT32_MAX : 0);
    if(callback) {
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
        orre_write_be32(info+0xc,10); h->pending=0; h->callback=0; --dvd->pending;
    }
    return orre_dvd_unbind(dvd);
}
static int callback_address(void *pointer,uint32_t *address) {
    *address=0; if(!pointer) return 1;
    return orre_guest_logical(current->runtime->window,pointer,address) && orre_dispatch_lookup(current->dispatch,(uintptr_t)pointer)!=NULL;
}
static int post(OrreDvdHandle *h,unsigned char *info,uint32_t callback,int32_t result) {
    if(!orre_runtime_enqueue(current->runtime,done,h,result,h->serial)) return 0;
    h->pending=1; h->callback=callback; ++current->pending;
    orre_write_be32(info+0xc,1); orre_write_be32(info+0x28,callback); orre_write_be32(info+0x38,callback); return 1;
}
int32_t DVDReadAsyncPrio(void *pointer,void *buffer,int32_t length,int32_t offset,void *callback,int32_t priority) {
    (void)priority; unsigned char *info; OrreDvdHandle *h=handle(pointer,&info); uint32_t cb;
    if(!h || h->pending || current->runtime->pending==ORRE_EVENT_LIMIT || !callback_address(callback,&cb)) return 0;
    int32_t result=read_file(h,info,buffer,length,offset); return post(h,info,cb,result);
}
int32_t DVDSeekAsyncPrio(void *pointer,int32_t offset,void *callback,int32_t priority) {
    (void)priority; unsigned char *info; OrreDvdHandle *h=handle(pointer,&info); OrreDiscFile file; uint32_t cb;
    if(!h || h->pending || offset<0 || current->runtime->pending==ORRE_EVENT_LIMIT ||
       !callback_address(callback,&cb) || !orre_disc_reader_entry(current->reader,h->entry,&file) || (uint32_t)offset>file.size) return 0;
    orre_write_be32(info+8,2); orre_write_be32(info+0x10,(uint32_t)offset); orre_write_be32(info+0x20,0);
    return post(h,info,cb,0);
}
int32_t DVDGetCommandBlockStatus(void *pointer) {
    if(!active(current)) return -1;
    orre_runtime_poll(current->runtime);
    const unsigned char *info=information(pointer,NULL); return info ? (int32_t)orre_read_be32(info+0xc) : -1;
}
int32_t DVDGetDriveStatus(void) {
    if(!active(current)) return 4;
    orre_runtime_poll(current->runtime); return 0;
}
void *DVDGetCurrentDiskID(void) { return active(current) ? current->runtime->window->mem1 : NULL; }
void DVDSetAutoFatalMessaging(int32_t enabled) { if(!active(current)) abort(); current->auto_fatal=!!enabled; }
