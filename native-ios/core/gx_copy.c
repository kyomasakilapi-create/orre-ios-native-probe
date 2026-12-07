#include "gx_copy.h"
#include "gx_geometry.h"
#include "os_context.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct OrreGXCopy {
    OrreRuntime *runtime; OrreDispatchState *dispatch;
    uint32_t width,height,irq,left,top,copy_width,copy_height,dst_width,dst_height;
    uint32_t clear_rgba,clear_depth,done_callback,sync_callback,issued,completed;
    unsigned char *rgba; uint32_t *depth;
    uint32_t gamma,field,clamp; uint8_t aa,filter[3];
    size_t pending; uint16_t token, gpu_token;
    uint16_t *sync_tokens;
    size_t sync_count, sync_capacity;
    void (*emit_sync)(uint16_t);
    int notifying_sync;
};
static OrreGXCopy *current;
static int valid(OrreGXCopy *g) {
    return g && g==current && orre_runtime_active(g->runtime) && g->dispatch &&
        g->dispatch->window==g->runtime->window && g->dispatch->generation==g->runtime->generation;
}
static OrreGXCopy *required(void) { if(!valid(current)) abort(); return current; }
static int fail(char *error,size_t capacity,const char *message) { if(error && capacity) snprintf(error,capacity,"%s",message); return 0; }
static unsigned char *checked(OrreGXCopy *g,const void *pointer,size_t size,uint32_t *address) {
    unsigned char *p=orre_guest_checked(g->runtime->window,pointer,size,address); if(!p || !pointer) abort(); return p;
}
OrreGXCopy *orre_gx_copy_bind(OrreRuntime *r,OrreDispatchState *d,uint32_t width,uint32_t height,
                             void *irq,char *error,size_t capacity) {
    uint32_t address;
    if(current || !orre_runtime_active(r) || !d || d->window!=r->window || d->generation!=r->generation ||
       !width || width>1024 || (width&1) || !height || height>1024 || !irq ||
       !orre_guest_checked(r->window,irq,ORRE_CONTEXT_SIZE,&address)) {
        fail(error,capacity,"EFB基盤の初期化条件が不正です。"); return NULL;
    }
    OrreGXCopy *g=calloc(1,sizeof(*g)); if(!g) return NULL;
    size_t pixels=(size_t)width*height; g->rgba=calloc(pixels,4); g->depth=calloc(pixels,sizeof(uint32_t));
    if(!g->rgba || !g->depth) { free(g->rgba); free(g->depth); free(g); fail(error,capacity,"EFBの領域を確保できません。"); return NULL; }
    g->runtime=r; g->dispatch=d; g->width=width; g->height=height; g->irq=address;
    g->copy_width=g->dst_width=width; g->copy_height=g->dst_height=height;
    g->clear_depth=0xffffff; g->filter[1]=64; g->clamp=3;
    current=g; ++r->dependents; return g;
}
int orre_gx_copy_upload(OrreGXCopy *g,const unsigned char *rgba,size_t stride,size_t size) {
    if(!valid(g) || !rgba || stride<(size_t)g->width*4 ||
       stride>SIZE_MAX/g->height || size<stride*(g->height-1)+(size_t)g->width*4) return 0;
    for(uint32_t y=0;y<g->height;++y) memcpy(g->rgba+(size_t)y*g->width*4,rgba+(size_t)y*stride,(size_t)g->width*4);
    return 1;
}
static void clear_region(OrreGXCopy *g) {
    for(uint32_t y=g->top;y<g->top+g->copy_height;++y) for(uint32_t x=g->left;x<g->left+g->copy_width;++x) {
        size_t pixel=(size_t)y*g->width+x; unsigned char *p=g->rgba+4*pixel;
        p[0]=(unsigned char)(g->clear_rgba>>24); p[1]=(unsigned char)(g->clear_rgba>>16);
        p[2]=(unsigned char)(g->clear_rgba>>8); p[3]=(unsigned char)g->clear_rgba; g->depth[pixel]=g->clear_depth;
    }
}
static int channel(OrreGXCopy *g,int x,int y,unsigned component) {
    int sum=0;
    for(int row=-1;row<=1;++row) {
        int yy=y+row,minimum=(g->clamp&1) ? (int)g->top : 0;
        int maximum=(g->clamp&2) ? (int)(g->top+g->copy_height-1) : (int)g->height-1;
        if(yy<minimum) yy=minimum;
        if(yy>maximum) yy=maximum;
        sum+=g->rgba[((size_t)yy*g->width+(unsigned)x)*4+component]*g->filter[row+1];
    }
    return sum/64;
}
static unsigned char clip(int n) { return (unsigned char)(n<0 ? 0 : n>255 ? 255 : n); }
/* BT.601の限定範囲。実機の全画素形式/丸めを再現したという意味ではない。 */
static int luma(const int rgb[3]) { return (16829*rgb[0]+33039*rgb[1]+6416*rgb[2]+32768)/65536+16; }
int orre_gx_copy_display(OrreGXCopy *g,void *destination,int clear,char *error,size_t capacity) {
    if(!valid(g) || (clear!=0 && clear!=1)) return fail(error,capacity,"EFBコピーの呼出条件が不正です。");
    if(!orre_gx_geometry_ready()) return fail(error,capacity,"描画命令が未完了または読取に失敗しているためコピーできません。");
    if(g->aa || g->gamma || g->field || g->copy_height!=g->dst_height || g->copy_width>g->dst_width)
        return fail(error,capacity,"今回は等倍・非AA・ガンマ1.0・プログレッシブの表示コピーだけに対応しています。");
    uint32_t address; size_t stride=(size_t)g->dst_width*2,size=stride*g->dst_height;
    unsigned char *out=orre_guest_checked(g->runtime->window,destination,size,&address);
    if(!out || !destination || (address&31)) return fail(error,capacity,"表示先の整列または書込範囲が不正です。");
    for(uint32_t y=0;y<g->copy_height;++y) for(uint32_t x=0;x<g->copy_width;x+=2) {
        int a[3],b[3],average[3];
        for(unsigned c=0;c<3;++c) { a[c]=channel(g,(int)(g->left+x),(int)(g->top+y),c); b[c]=channel(g,(int)(g->left+x+1),(int)(g->top+y),c); average[c]=(a[c]+b[c]+1)/2; }
        unsigned char *p=out+y*stride+x*2;
        p[0]=clip(luma(a)); p[2]=clip(luma(b));
        /* 分子を正に保ち、負値の右シフトや処理系依存の除算丸めを避ける。 */
        p[1]=clip((-9714*average[0]-19071*average[1]+28784*average[2]+32768+8388608)/65536);
        p[3]=clip((28784*average[0]-24103*average[1]-4681*average[2]+32768+8388608)/65536);
    }
    if(clear) clear_region(g);
    return 1;
}
void colo_GXSetCopyClear(uint32_t rgba,uint32_t depth) { OrreGXCopy *g=required(); if(depth>0xffffff) abort(); g->clear_rgba=rgba; g->clear_depth=depth; }
void GXSetDispCopySrc(uint16_t left,uint16_t top,uint16_t width,uint16_t height) {
    OrreGXCopy *g=required();
    if(!width || (width&1) || (left&1) || !height || (uint32_t)left+width>g->width || (uint32_t)top+height>g->height) abort();
    g->left=left; g->top=top; g->copy_width=width; g->copy_height=height;
}
void GXSetDispCopyDst(uint16_t width,uint16_t height) { OrreGXCopy *g=required(); if(!width || (width&15) || width>1024 || !height || height>1024) abort(); g->dst_width=width; g->dst_height=height; }
uint32_t GXSetDispCopyYScale(float scale) { OrreGXCopy *g=required(); if(scale!=1.0f) abort(); return g->copy_height; }
void GXSetDispCopyGamma(uint32_t gamma) { if(gamma>2) abort(); required()->gamma=gamma; }
void GXSetDispCopyFrame2Field(uint32_t mode) { if(mode>2) abort(); required()->field=mode; }
void GXSetCopyClamp(uint32_t clamp) { if(clamp>3) abort(); required()->clamp=clamp; }
void GXSetCopyFilter(uint8_t aa,const void *samples,uint8_t vertical,const void *filter) {
    OrreGXCopy *g=required(); if(aa>1 || vertical>1) abort();
    if(aa) { const unsigned char *p=checked(g,samples,24,NULL); for(unsigned i=0;i<24;++i) if(p[i]>15) abort(); }
    unsigned char values[3]={0,64,0};
    if(vertical) {
        const unsigned char *p=checked(g,filter,7,NULL); unsigned sum=0;
        for(unsigned i=0;i<7;++i) { if(p[i]>63) abort(); sum+=p[i]; }
        if(sum!=64) abort();
        values[0]=(unsigned char)(p[0]+p[1]); values[1]=(unsigned char)(p[2]+p[3]+p[4]); values[2]=(unsigned char)(p[5]+p[6]);
    }
    g->aa=aa; memcpy(g->filter,values,3);
}
void GXCopyDisp(void *destination,uint8_t clear) { if(!orre_gx_copy_display(required(),destination,clear,NULL,0)) abort(); }
static size_t index_at(OrreGXCopy *g,uint16_t x,uint16_t y) { if(x>=g->width || y>=g->height) abort(); return (size_t)y*g->width+x; }
void GXPokeARGB(uint16_t x,uint16_t y,uint32_t argb) { OrreGXCopy *g=required(); unsigned char *p=g->rgba+index_at(g,x,y)*4; p[0]=(unsigned char)(argb>>16); p[1]=(unsigned char)(argb>>8); p[2]=(unsigned char)argb; p[3]=(unsigned char)(argb>>24); }
void GXPeekARGB(uint16_t x,uint16_t y,void *argb) { OrreGXCopy *g=required(); const unsigned char *p=g->rgba+index_at(g,x,y)*4; orre_write_be32(checked(g,argb,4,NULL),(uint32_t)p[3]<<24|(uint32_t)p[0]<<16|(uint32_t)p[1]<<8|p[2]); }
void GXPokeZ(uint16_t x,uint16_t y,uint32_t depth) { OrreGXCopy *g=required(); if(depth>0xffffff) abort(); g->depth[index_at(g,x,y)]=depth; }
void GXPeekZ(uint16_t x,uint16_t y,void *depth) { OrreGXCopy *g=required(); orre_write_be32(checked(g,depth,4,NULL),g->depth[index_at(g,x,y)]); }
static void notify(OrreGXCopy *g,int32_t kind,uint32_t token) {
    uint32_t callback;
    if(kind==1) { g->completed=token; callback=g->done_callback; } else { g->token=(uint16_t)token; callback=g->sync_callback; }
    if(!callback) return;
    void *previous=OSGetCurrentContext(); uint32_t old;
    if(!previous || !orre_guest_logical(g->runtime->window,previous,&old) ||
       (old<g->irq+ORRE_CONTEXT_SIZE && g->irq<old+ORRE_CONTEXT_SIZE)) abort();
    void *temporary=orre_guest_pointer(g->runtime->window,g->irq,ORRE_CONTEXT_SIZE); if(!temporary) abort();
    memset(temporary,0,ORRE_CONTEXT_SIZE); OSSetCurrentContext(temporary); g->runtime->interrupts=0;
    OrreNativeFunction fn=orre_dispatch_lookup(g->dispatch,callback); if(!fn) abort();
    if(kind==1) ((void (*)(void))fn)();
    else {
        g->notifying_sync=1;
        ((void (*)(uint16_t))fn)((uint16_t)token);
        g->notifying_sync=0;
    }
    g->runtime->interrupts=0; OSClearContext(temporary); orre_context_switch(g->runtime,old);
}
static void completed(void *context,int32_t kind,uint32_t token) {
    OrreGXCopy *g=context;
    if(!valid(g) || !g->pending || (kind!=1 && kind!=2 && kind!=3)) abort();
    --g->pending;
    if (kind!=3) {
        notify(g,kind,token);
        return;
    }
    // A single FIFO replay can retire more tokens than the OS event queue has slots.
    for (size_t i=0; i<g->sync_count; ++i) notify(g,2,g->sync_tokens[i]);
    g->sync_count=0;
}
static void *set_callback(uint32_t *slot,void *pointer) {
    OrreGXCopy *g=required(); uint32_t address,old=*slot;
    if(!orre_guest_logical(g->runtime->window,pointer,&address) || (address && !orre_dispatch_lookup(g->dispatch,address))) abort();
    *slot=address; return old ? (unsigned char *)g->runtime->window->reservation+old : NULL;
}
void *GXSetDrawDoneCallback(void *callback) { return set_callback(&required()->done_callback,callback); }
void *GXSetDrawSyncCallback(void *callback) { return set_callback(&required()->sync_callback,callback); }
static void marker(OrreGXCopy *g,int32_t kind,uint32_t token) { if(!orre_gx_geometry_ready() || !orre_runtime_enqueue(g->runtime,completed,g,kind,token)) abort(); ++g->pending; }
void GXSetDrawDone(void) { OrreGXCopy *g=required(); if(g->issued==UINT32_MAX) abort(); marker(g,1,++g->issued); }
void orre_gx_copy_set_sync_backend(OrreGXCopy *g, void (*emit)(uint16_t)) {
    if (!valid(g)) abort();
    g->emit_sync=emit;
}
void orre_gx_copy_gpu_sync(uint16_t token) {
    OrreGXCopy *g=required();
    g->gpu_token=token;
    if (!g->sync_callback) return;
    if (g->sync_count==g->sync_capacity) {
        if (g->sync_capacity>SIZE_MAX/(2*sizeof *g->sync_tokens)) abort();
        size_t capacity=g->sync_capacity ? g->sync_capacity*2 : 64;
        uint16_t *tokens=realloc(g->sync_tokens,capacity*sizeof *tokens);
        if (!tokens) abort();
        g->sync_tokens=tokens;
        g->sync_capacity=capacity;
    }
    if (!g->sync_count) {
        if (!orre_runtime_enqueue(g->runtime,completed,g,3,0)) abort();
        ++g->pending;
    }
    g->sync_tokens[g->sync_count++]=token;
}
void GXSetDrawSync(uint16_t token) {
    OrreGXCopy *g=required();
    if (g->emit_sync) g->emit_sync(token);
    else marker(g,2,token);
}
uint16_t GXReadDrawSync(void) {
    OrreGXCopy *g=required();
    return g->emit_sync && !g->notifying_sync ? g->gpu_token : g->token;
}
void GXDrawDone(void) {
    OrreGXCopy *g=required(); if(g->runtime->polling) abort();
    GXSetDrawDone(); uint32_t target=g->issued;
    while(g->completed<target) if(!orre_runtime_wait(g->runtime)) abort();
}
void GXFlush(void) { OrreGXCopy *g=required(); if(!orre_gx_geometry_ready()) abort(); atomic_thread_fence(memory_order_seq_cst); orre_runtime_poll(g->runtime); }
void GXPixModeSync(void) { required(); if(!orre_gx_geometry_ready()) abort(); atomic_thread_fence(memory_order_seq_cst); }
int orre_gx_copy_shutdown(OrreGXCopy *g) {
    if(!valid(g) || g->runtime->polling) return 0;
    if(orre_runtime_remove_events(g->runtime,completed,g)!=g->pending) abort();
    --g->runtime->dependents; current=NULL; free(g->sync_tokens); free(g->rgba); free(g->depth); free(g); return 1;
}
