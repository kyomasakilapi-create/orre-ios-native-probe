#include "xd_render_diagnostics.h"
#include "xd_fifo.h"
#include "renderer_namespace.h"
#include "guest_bridge.h"
#include "sms_gx/gx_pc.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <new>
#include <vector>
extern "C" void orre_sms_fifo_set_guard(int (*guard)(uint32_t), int (*displayListGuard)(const void *, uint32_t));
extern "C" int orre_sms_fifo_recording(void);
extern "C" int orre_sms_display_list_recording(void);
extern "C" void orre_sms_cancel_display_list(void);
namespace {
enum { BASE=0,TOP=4,SIZE=8,HI=12,LO=16,RD=20,WR=24,COUNT=28,CPU=32,GP=33 };
constexpr uint32_t xfbBase=0x804e1b60, xfbDescriptor=xfbBase+0x60;
struct Buffer {
    uint32_t object,base,size,origin,high,low;
    uint64_t produced=0,committed=0,consumed=0;
    uint64_t version=0;
    uint32_t linear=0; // ゲームが書き込んだ一回分のコマンド。CPUの循環FIFOにはしない。
};
OrreXdFifo *owner;
}
struct OrreXdFifo {
    OrreRuntime *runtime;
    uint64_t generation;
    std::map<uint32_t,Buffer> buffers;
    std::map<uint32_t,uint64_t> versions;
    std::vector<unsigned char> replayBytes;
    unsigned clients=0;
    uint32_t cpu=0,gpu=0,stop=0,pi=0;
    uint64_t wrapOrigin=0;
    bool recording=false,armed=false,hit=false,pending=false,running=false,dispatching=false,poison=false;
    bool synchronousGp=false;
    OrreEventFunction callback=nullptr;
    void *context=nullptr;
    uint32_t token=0;
    uint32_t sequence=0,pendingSequence=0;
    const char *error="";
};
namespace {
bool active(const OrreXdFifo *s) {
    return s && s==owner && orre_runtime_active(s->runtime) && s->generation==s->runtime->generation &&
           orre_renderer_memory_window()==s->runtime->window;
}
bool fail(OrreXdFifo *s,const char *message,bool poison=false) {
    if(s && s==owner){s->error=message;s->poison|=poison;}return false;
}
bool healthy(OrreXdFifo *s) {return active(s) && !s->poison && !s->running;}
bool ready(OrreXdFifo *s) {
    return healthy(s) && (!orre_sms_display_list_recording() || fail(s,"描画リスト記録中にFIFOを変更できません"));
}
unsigned char *mem(OrreXdFifo *s,uint32_t a,size_t n) {return static_cast<unsigned char*>(orre_guest_pointer(s->runtime->window,a,n));}
uint32_t span(const Buffer& b) {return b.linear ? b.linear : b.size;}
uint32_t position(const Buffer& b,uint64_t n) {return b.base+uint32_t(b.linear ? b.origin+n : (b.origin+n)%b.size);}
void store(OrreXdFifo *s,const Buffer& b) {
    auto *p=mem(s,b.object,128);
    orre_write_be32(p+RD,position(b,b.consumed));orre_write_be32(p+WR,position(b,b.committed));
    orre_write_be32(p+COUNT,uint32_t(b.committed-b.consumed));
}
Buffer *find(OrreXdFifo *s,uint32_t address) {
    auto it=s->buffers.find(address);if(it==s->buffers.end())return nullptr;
    Buffer& b=it->second;auto *p=mem(s,b.object,128);
    auto version=s->versions.find(b.base);
    if(version==s->versions.end() || b.version!=version->second || !p || orre_read_be32(p+BASE)!=b.base || orre_read_be32(p+TOP)!=b.base+b.size-4 ||
       orre_read_be32(p+SIZE)!=b.size || orre_read_be32(p+HI)!=b.high || orre_read_be32(p+LO)!=b.low || orre_read_be32(p+RD)!=position(b,b.consumed) ||
       orre_read_be32(p+WR)!=position(b,b.committed) || orre_read_be32(p+COUNT)!=b.committed-b.consumed ||
       p[CPU]!=(s->cpu==b.object) || p[GP]!=(s->gpu==b.object))return nullptr;
    return &b;
}
bool address(OrreXdFifo *s,const void *p,size_t size,uint32_t& a) {
    if(!p || !orre_guest_checked(s->runtime->window,p,size,&a))return false;
    // FIFO記述子とリングはキャッシュ側MEM1で管理する。GXが消費する素材の別名とは別扱い。
    return a>=ORRE_MEM1_BASE && uint64_t(a)+size<=uint64_t(ORRE_MEM1_BASE)+ORRE_MAIN_SIZE;
}
bool overlaps(uint32_t a,uint32_t n,uint32_t b,uint32_t m) {return uint64_t(a)<uint64_t(b)+m && uint64_t(b)<uint64_t(a)+n;}
int displayListGuard(const void *pointer,uint32_t size) {
    auto *s=owner;
    uint32_t logical=0;
    if (!ready(s) || !pointer || (size&31) || !orre_guest_logical(s->runtime->window,pointer,&logical) ||
        (logical&31) || orre_guest_main(s->runtime->window,logical,size)!=pointer) return 0;
    const uint32_t base = logical >= ORRE_MEM1_UNCACHED_BASE
        ? logical - (ORRE_MEM1_UNCACHED_BASE - ORRE_MEM1_BASE) : logical;
    for (const auto& [object,buffer] : s->buffers) {
        if (overlaps(base,size,object,128) || overlaps(base,size,buffer.base,span(buffer))) return 0;
    }
    return 1;
}
bool valid_positions(const Buffer& b, uint32_t read, uint32_t write) {
    if ((read&31) || (write&31) || read<b.base || write<b.base) return false;
    const uint32_t end = b.base + span(b);
    return b.linear ? read<=write && write<=end : read<end && write<end;
}
Buffer *reject_adoption(OrreXdFifo *s, const char *message) {
    fail(s,message);
    return nullptr;
}
Buffer *adopt_guest_fifo(OrreXdFifo *s, uint32_t object, uint32_t read, uint32_t write) {
    if (s->cpu==object || s->gpu==object)
        return reject_adoption(s,"接続中のFIFO記述子が内部状態と一致しません");
    auto *raw = mem(s, object, 128);
    const uint32_t base = orre_read_be32(raw+BASE), size = orre_read_be32(raw+SIZE);
    Buffer next{object,base,size,0,orre_read_be32(raw+HI),orre_read_be32(raw+LO)};
    // 固定XDのXFBコマンド配列は96バイト。SDK用の公称値0x10000の直後に
    // 広がるリングとして扱うと記述子や周辺のデータを読んでしまう。
    if (base==xfbBase) {
        auto original=s->buffers.find(xfbDescriptor);
        if (size!=0x10000 || (object!=xfbDescriptor && (original==s->buffers.end() || original->second.linear!=0x60)))
            return reject_adoption(s,"XFB用FIFOの大きさと元記述子が一致しません");
        next.linear=0x60;
    }
    uint32_t logical=0;
    if (size<64 || (size&31) || (object&3) || (base&31) ||
        !address(s,reinterpret_cast<void*>(uintptr_t(base)),span(next),logical) ||
        overlaps(object,128,base,span(next)))
        return reject_adoption(s,"原作FIFOの配置・大きさ・整列が不正です");
    if (!valid_positions(next,read,write))
        return reject_adoption(s,"原作FIFOの読取/書込位置が範囲外または非整列です");
    if (orre_read_be32(raw+TOP)!=base+size-4 || next.high!=size-(size>>4) || next.low!=size/2 ||
        orre_read_be32(raw+RD)!=base || orre_read_be32(raw+WR)!=base || orre_read_be32(raw+COUNT) ||
        raw[CPU] || raw[GP])
        return reject_adoption(s,"原作FIFO記述子の初期値が不一致です");
    for (const auto& item : s->buffers) {
        const Buffer& other=item.second;
        if (other.object==object) continue;
        const bool sameRing=other.base==base && other.size==size && other.linear==next.linear;
        if (overlaps(object,128,other.object,128) || overlaps(object,128,other.base,span(other)) ||
            overlaps(base,span(next),other.object,128) || (!sameRing && overlaps(base,span(next),other.base,span(other))))
            return reject_adoption(s,"原作FIFOの配置が登録済みのFIFOと重複しています");
    }
    try {
        auto [version,inserted]=s->versions.try_emplace(base,1);
        next.version=version->second;
        try {return &s->buffers.insert_or_assign(object,next).first->second;}
        catch (const std::bad_alloc&) {if(inserted)s->versions.erase(version);throw;}
    } catch (const std::bad_alloc&) {
        return reject_adoption(s,"原作FIFOの管理領域を確保できません");
    }
}
void initialize_descriptor(OrreXdFifo *s,const Buffer& b) {
    auto *p=mem(s,b.object,128);
    std::memset(p,0,128);
    orre_write_be32(p+BASE,b.base);orre_write_be32(p+TOP,b.base+b.size-4);orre_write_be32(p+SIZE,b.size);
    orre_write_be32(p+HI,b.high);orre_write_be32(p+LO,b.low);store(s,b);
}
int guard(uint32_t n) {
    auto *s=owner;if(!active(s) || s->poison)return 0;
    if(s->running || !s->recording)return fail(s,"管理外の書込先への記録を拒否しました",true);
    Buffer *b=find(s,s->cpu);
    if(!b || GXPC_FifoRecordPtr()!=mem(s,position(*b,b->produced),0))return fail(s,"FIFO記録ポインターまたは記述子が不一致です",true);
    Buffer *gp = s->gpu && s->gpu!=s->cpu ? find(s,s->gpu) : nullptr;
    if(s->gpu && s->gpu!=s->cpu && !gp)return fail(s,"GP FIFO記述子が不一致です",true);
    const bool shared = gp && gp->base==b->base;
    if(shared && gp->committed!=gp->consumed)
        return fail(s,"GPが読取中の共有リングへの書込を拒否しました",true);
    if(b->produced<b->consumed || b->produced-b->consumed>b->size-32 || !n || n>b->size-32-(b->produced-b->consumed))return fail(s,"FIFOの未読領域を上書きする書込を拒否しました",true);
    if(b->version==UINT64_MAX)return fail(s,"FIFOの内容世代が上限に達しました",true);
    s->versions.at(b->base)=++b->version;
    // 空になった接続中のGP記述子は、次の完了通知まで状態を問い合わせられる。
    if(shared) gp->version=b->version;
    b->produced+=n;return 1;
}
bool sync(OrreXdFifo *s) {
    if(!s->recording)return true;
    GXPC_FlushDirtyState();if(s->poison)return false;
    Buffer *b=find(s,s->cpu);if(!b)return fail(s,"CPU FIFOの記述子が不一致です",true);
    while(position(*b,b->produced)&31){GXPC_Write8(0);if(s->poison)return false;}
    b->committed=b->produced;store(s,*b);
    uint32_t w=position(*b,b->committed);
    bool wrapped=(b->origin+b->produced)/b->size>s->wrapOrigin;
    s->pi=(w&0x03ffffffu)|(wrapped?1u<<26:0);return true;
}
void recording(OrreXdFifo *s) {
    bool enabled=s->cpu && s->cpu!=s->gpu;
    if(enabled) {
        Buffer& b=s->buffers.at(s->cpu);
        GXPC_FifoRecord(mem(s,position(b,b.produced),0),mem(s,b.base,b.size),b.size);
    } else if(s->recording) GXPC_FifoRecordEnd();
    s->recording=enabled;
    if(s->cpu) {const Buffer& b=s->buffers.at(s->cpu);bool wrapped=(b.origin+b.produced)/b.size>s->wrapOrigin;
        s->pi=(position(b,b.produced)&0x03ffffffu)|(wrapped?1u<<26:0);}
    else s->pi=0;
}
void notification(void *context,int32_t result,uint32_t token) {
    auto *s=static_cast<OrreXdFifo*>(context);
    if(!active(s)||!s->pending||token!=s->pendingSequence)return;
    s->pending=false;s->dispatching=true;
    if(s->callback)s->callback(s->context,result,s->token);
    s->dispatching=false;
}
}
extern "C" OrreXdFifo *orre_xd_fifo_open(OrreRuntime *r) {
    if(owner || !orre_runtime_active(r) || orre_renderer_memory_window()!=r->window || r->dependents==SIZE_MAX || orre_sms_fifo_recording())return nullptr;
    auto *s=new(std::nothrow) OrreXdFifo{};if(!s)return nullptr;
    s->runtime=r;s->generation=r->generation;owner=s;++r->dependents;orre_sms_fifo_set_guard(guard,displayListGuard);return s;
}
extern "C" int orre_xd_fifo_close(OrreXdFifo *s) {
    if(!active(s) || s->clients || s->running || s->dispatching || s->runtime->polling)return 0;
    orre_runtime_remove_events(s->runtime,notification,s);
    orre_sms_cancel_display_list();
    orre_sms_fifo_set_guard(nullptr,nullptr);if(s->recording)GXPC_FifoRecordEnd();
    for(const auto& item:s->buffers){auto *p=mem(s,item.first,128);if(p){p[CPU]=0;p[GP]=0;}}
    --s->runtime->dependents;owner=nullptr;delete s;return 1;
}
extern "C" int orre_xd_fifo_retain(OrreXdFifo *s) {
    if(!ready(s)||s->dispatching||s->runtime->polling||s->clients==UINT32_MAX)return 0;
    ++s->clients;return 1;
}
extern "C" int orre_xd_fifo_release(OrreXdFifo *s) {
    if(!active(s)||!s->clients||s->running||s->dispatching||s->runtime->polling)return 0;
    --s->clients;return 1;
}
extern "C" int orre_xd_fifo_init(OrreXdFifo *s,void *object,void *buffer,uint32_t size) {
    if(!ready(s))return 0;uint32_t o,a;
    if(size<64 || (size&31) || !address(s,object,128,o) || (o&3) || !address(s,buffer,size,a) || (a&31) ||
       s->cpu==o || s->gpu==o || overlaps(o,128,a,size))return fail(s,"FIFOの配置・サイズ・整列が不正です");
    const auto previous=s->buffers.find(o);
    const uint32_t oldBase=previous==s->buffers.end()?a:previous->second.base;
    bool oldBaseShared=false;
    for(const auto& item:s->buffers){const Buffer& b=item.second;
        if(b.object==o)continue;
        oldBaseShared|=b.base==oldBase;
        if(overlaps(o,128,b.object,128)||overlaps(o,128,b.base,span(b))||overlaps(a,size,b.object,128)||overlaps(a,size,b.base,span(b)))return fail(s,"FIFOの配置が他のFIFOと重複しています");}
    Buffer b{o,a,size,0,size>=0x8000?size-0x4000:size-32,(size/2)&~31u};
    try {
        auto [version,inserted]=s->versions.try_emplace(a,0);
        if(version->second==UINT64_MAX)return fail(s,"FIFOの内容世代が上限に達しました");
        b.version=version->second+1;
        try {s->buffers.insert_or_assign(o,b);}
        catch(const std::bad_alloc&){if(inserted)s->versions.erase(version);throw;}
        version->second=b.version;
    } catch(const std::bad_alloc&){return fail(s,"FIFO記述子の記憶領域を確保できません");}
    if(oldBase!=a&&!oldBaseShared)s->versions.erase(oldBase);
    initialize_descriptor(s,b);
    s->error="";return 1;
}
extern "C" int orre_xd_fifo_reinitialize(OrreXdFifo *s,void *object,void *buffer,uint32_t size) {
    uint32_t o,a;
    if(!ready(s) || s->dispatching || s->runtime->polling || bool(orre_sms_fifo_recording())!=s->recording)
        return 0;
    if(size<0x10000 || (size&31) || !address(s,object,128,o) || (o&3) ||
       !address(s,buffer,size,a) || (a&31) || overlaps(o,128,a,size))
        return fail(s,"再初期化するFIFOの配置・サイズ・整列が不正です");
    if((s->cpu && !find(s,s->cpu)) || (s->gpu && !find(s,s->gpu)))
        return fail(s,"再初期化前のFIFO記述子が不正です",true);

    // 記憶領域が確保できるまで、古いリングと未配信の通知を保持する。
    std::map<uint32_t,Buffer> buffers;
    std::map<uint32_t,uint64_t> versions;
    Buffer next{o,a,size,0,size-0x4000,(size/2)&~31u};
    next.version=1;
    try {
        buffers.emplace(o,next);
        versions.emplace(a,next.version);
    } catch(const std::bad_alloc&) {
        return fail(s,"再初期化するFIFOの記憶領域を確保できません");
    }
    if(!orre_xd_fifo_cancel_breakpoint(s))return 0;
    if(s->recording)GXPC_FifoRecordEnd();
    if(s->cpu)mem(s,s->cpu,128)[CPU]=0;
    if(s->gpu)mem(s,s->gpu,128)[GP]=0;
    s->recording=false;s->synchronousGp=false;s->cpu=s->gpu=s->pi=0;s->wrapOrigin=0;
    s->buffers.swap(buffers);s->versions.swap(versions);
    initialize_descriptor(s,next);
    s->error="";return 1;
}
extern "C" int orre_xd_fifo_save(OrreXdFifo *s,void *object,int gpu) {
    if(!ready(s))return 0;uint32_t o;
    if(!address(s,object,128,o)||(o&3))return fail(s,"FIFO保存先が範囲外または非整列です");
    uint32_t source=gpu?s->gpu:s->cpu;
    if(!source || ((o==s->cpu||o==s->gpu)&&o!=source))return fail(s,"FIFO保存先が別の接続中FIFOです");
    for(const auto& item:s->buffers){const Buffer& b=item.second;
        if((o!=b.object&&overlaps(o,128,b.object,128))||overlaps(o,128,b.base,span(b)))return fail(s,"FIFO保存先が記述子/リングと重複しています");}
    if(!gpu&&!sync(s))return 0;
    Buffer *from=find(s,source);if(!from)return fail(s,"保存元FIFOが不正です");
    Buffer saved=*from;saved.object=o;
    try{s->buffers.insert_or_assign(o,saved);}catch(const std::bad_alloc&){return fail(s,"FIFO保存先を確保できません");}
    if(o!=source)std::memcpy(mem(s,o,128),mem(s,source,128),128);
    auto *p=mem(s,o,128);p[CPU]=s->cpu==o;p[GP]=s->gpu==o;store(s,saved);return 1;
}
extern "C" int orre_xd_fifo_release_layer_ring(OrreXdFifo *s,void *buffer) {
    if (!ready(s)) return 0;
    uint32_t base;
    if (!address(s,buffer,1,base) || (base&31))
        return fail(s,"解放する描画レイヤーのFIFOが範囲外または非整列です");
    if (base==xfbBase) return fail(s,"固定のXFB用FIFOを解放できません");
    if (s->cpu && s->buffers.at(s->cpu).base==base)
        return fail(s,"CPUが接続中の描画レイヤーのFIFOを解放できません");
    if (s->gpu && s->buffers.at(s->gpu).base==base) {
        const Buffer *gp=find(s,s->gpu);
        if (!gp || gp->committed!=gp->consumed || s->pending || s->dispatching)
            return fail(s,"GPの読取や完了通知が残っている描画レイヤーのFIFOを解放できません");
        if (!orre_xd_fifo_cancel_breakpoint(s)) return 0;
        mem(s,s->gpu,128)[GP]=0;
        s->gpu=0;
        s->synchronousGp=false;
    }
    // レイヤーの記述子と、同じリングを参照するGP別記述子・保存記述子を一緒に外す。
    for (auto it=s->buffers.begin(); it!=s->buffers.end();) {
        if (it->second.base==base) it=s->buffers.erase(it);
        else ++it;
    }
    s->versions.erase(base);
    s->error="";
    return 1;
}
extern "C" int orre_xd_fifo_pointers(OrreXdFifo *s,void *object,void *read,void *write) {
    if(!ready(s))return 0;uint32_t o,r,w;
    if(!address(s,object,128,o) || !address(s,read,0,r) || !address(s,write,0,w))
        return fail(s,"FIFOオブジェクトまたは読取/書込位置が範囲外です");
    Buffer *b=find(s,o);
    if (!b) b=adopt_guest_fifo(s,o,r,w);
    if(!b)return 0;
    if(b->linear && r>w && w==position(*b,b->committed)) {
        const Buffer *gp = s->gpu && s->gpu!=o ? find(s,s->gpu) : nullptr;
        // XFBのコマンドを実行したGP別記述子から、元の線形記述子へ完了位置を返す。
        if(gp && gp->base==b->base && s->hit && gp->committed==gp->consumed && r==position(*gp,gp->consumed)) w=r;
    }
    if(!valid_positions(*b,r,w))return fail(s,"FIFOの読取/書込位置がバッファーの範囲外または非整列です");
    const bool repositionRecorder=s->recording && s->cpu==o;
    if(repositionRecorder) {
        if(b->produced!=b->committed || GXPC_FifoRecordPtr()!=mem(s,position(*b,b->produced),0))
            return fail(s,"記録中のFIFOに未確定の書込があります");
        const Buffer *gp = s->gpu ? find(s,s->gpu) : nullptr;
        if(gp && gp->base==b->base && gp->committed!=gp->consumed)
            return fail(s,"GPが読取中の共有リングの位置を変更できません");
    }
    b->origin=r-b->base;b->consumed=0;b->produced=b->committed=b->linear ? w-r : (w+b->size-r)%b->size;
    store(s,*b);
    if(repositionRecorder) {
        s->wrapOrigin=(b->origin+b->produced)/b->size;
        recording(s);
    }
    s->error="";return 1;
}
extern "C" int orre_xd_fifo_limits(OrreXdFifo *s,void *object,uint32_t high,uint32_t low) {
    if(!ready(s))return 0;uint32_t o;
    if(!address(s,object,128,o))return fail(s,"FIFOオブジェクトが範囲外です");
    Buffer *b=find(s,o);
    if(!b || (high&31) || (low&31) || low>=high || high>b->size-32)return fail(s,"FIFOのwatermarkが不正です");
    b->high=high;b->low=low;auto *p=mem(s,o,128);orre_write_be32(p+HI,high);orre_write_be32(p+LO,low);return 1;
}
extern "C" int orre_xd_fifo_info(OrreXdFifo *s,void *object,OrreXdFifoInfo *out) {
    if(!healthy(s) || !out)return 0;uint32_t o;
    if(!address(s,object,128,o))return fail(s,"FIFOオブジェクトが範囲外です");
    Buffer *b=find(s,o);if(!b)return fail(s,"FIFO記述子が不一致です");
    *out={b->base,b->size,position(*b,b->consumed),position(*b,b->committed),uint32_t(b->committed-b->consumed),
          b->high,b->low,int(s->cpu==o),int(s->gpu==o),int((uint64_t(b->origin)+b->produced)/b->size!=0),int(s->gpu==o&&s->hit)};
    return 1;
}
extern "C" void *orre_xd_fifo_bound(OrreXdFifo *s,int gpu) {
    if(!healthy(s))return nullptr;uint32_t o=gpu?s->gpu:s->cpu;
    if(!o)return nullptr;
    if(!find(s,o)){fail(s,"接続中FIFOの記述子が不一致です",true);return nullptr;}
    return mem(s,o,128);
}
extern "C" OrreGuestWindow *orre_xd_fifo_window(OrreXdFifo *s) {return active(s)?s->runtime->window:nullptr;}
extern "C" int orre_xd_fifo_cpu(OrreXdFifo *s,void *object) {
    if(!ready(s))return 0;uint32_t o=0;if(object && (!address(s,object,128,o)||!find(s,o)))return fail(s,"CPU FIFOが不正です");
    if(o&&s->buffers.at(o).linear)return fail(s,"XFBコマンドをCPUの循環FIFOには接続できません");
    if(o&&s->gpu&&o!=s->gpu&&s->buffers.at(o).base==s->buffers.at(s->gpu).base) {
        const Buffer *gp=find(s,s->gpu);
        if(!s->synchronousGp || !gp || gp->committed!=gp->consumed)
            return fail(s,"GPが読取中の共有リングをCPUへ接続できません");
    }
    if(!sync(s))return 0;
    if(o&&!find(s,o))return fail(s,"FIFO保存後にリングが変更されました");
    if(s->cpu)mem(s,s->cpu,128)[CPU]=0;
    s->cpu=o;if(o){mem(s,o,128)[CPU]=1;auto& b=s->buffers.at(o);s->wrapOrigin=(b.origin+b.produced)/b.size;}
    recording(s);return 1;
}
static int set_gpu(OrreXdFifo *s,void *object,bool synchronous) {
    if(!ready(s))return 0;uint32_t o=0;if(object && (!address(s,object,128,o)||!find(s,o)))return fail(s,"GP FIFOが不正です");
    bool next=s->cpu && s->cpu!=o;
    if(o&&s->cpu&&o!=s->cpu&&s->buffers.at(o).base==s->buffers.at(s->cpu).base) {
        const Buffer& cpu=s->buffers.at(s->cpu);
        if(!synchronous || cpu.produced!=cpu.committed)
            return fail(s,"共有リングには確定済みの同期転送が必要です");
    }
    if(s->recording && !next && !sync(s))return 0;
    if(s->gpu)mem(s,s->gpu,128)[GP]=0;
    s->gpu=o;s->synchronousGp=synchronous;s->hit=false;if(o)mem(s,o,128)[GP]=1;recording(s);return 1;
}
extern "C" int orre_xd_fifo_gpu(OrreXdFifo *s,void *object) {
    return set_gpu(s,object,false);
}
extern "C" int orre_xd_fifo_submit(OrreXdFifo *s,void *object) {
    return set_gpu(s,object,true) && (!object || orre_xd_fifo_run(s));
}
extern "C" int orre_xd_fifo_flush(OrreXdFifo *s) {return ready(s) && sync(s);}
extern "C" int orre_xd_fifo_breakpoint(OrreXdFifo *s,void *pointer,OrreEventFunction callback,void *context,uint32_t token) {
    if(!ready(s) || s->pending)return 0;uint32_t p=0;
    if(pointer && (!address(s,pointer,0,p)||(p&31)))return fail(s,"ブレークポイントが不正です");
    s->stop=p;s->armed=pointer!=nullptr;s->hit=false;s->callback=callback;s->context=context;s->token=token;return 1;
}
extern "C" int orre_xd_fifo_cancel_breakpoint(OrreXdFifo *s) {
    if(!active(s)||s->running)return 0;
    orre_runtime_remove_events(s->runtime,notification,s);s->pending=false;s->pendingSequence=0;s->armed=false;s->hit=false;
    s->stop=0;s->callback=nullptr;s->context=nullptr;s->token=0;return 1;
}
extern "C" int orre_xd_fifo_discard_gp(OrreXdFifo *s) {
    if(!ready(s)||s->dispatching||s->runtime->polling)return 0;
    if(!s->gpu)return 1;
    Buffer *b=find(s,s->gpu);
    if(!b)return fail(s,"GP FIFO記述子が不一致です",true);
    Buffer *cpu=s->recording ? find(s,s->cpu) : nullptr;
    if(s->recording && !cpu)return fail(s,"CPU FIFO記述子が不一致です",true);
    if(b->version==UINT64_MAX)return fail(s,"FIFOの内容世代が上限に達しました");
    if(!orre_xd_fifo_cancel_breakpoint(s))return 0;
    s->versions.at(b->base)=++b->version;
    if(cpu && cpu->base==b->base) cpu->version=b->version;
    b->origin=0;
    b->produced=b->committed=b->consumed=0;
    store(s,*b);
    if(s->cpu==s->gpu) {
        s->wrapOrigin=0;
        s->pi=b->base&0x03ffffffu;
    }
    s->error="";
    return 1;
}
static int run_fifo(OrreXdFifo *s, OrreRenderAudioService audio_service) {
    if(!ready(s) || !s->gpu)return 0;Buffer *b=find(s,s->gpu);if(!b)return fail(s,"GP FIFO記述子が不一致です",true);
    uint64_t available=b->committed-b->consumed,amount=available;
    if(s->armed) {
        const uint32_t from=position(*b,b->consumed), end=b->base+span(*b);
        if(s->stop<b->base || (b->linear ? s->stop>end || s->stop<from : s->stop>=end))
            return fail(s,"ブレークポイントがGP FIFOの範囲外です");
        amount=b->linear ? s->stop-from : (uint64_t(s->stop)+b->size-from)%b->size;
        if(amount>available)return fail(s,"未記録領域のブレークポイントを拒否しました");
    }
    if(!amount && (!s->armed || s->hit))return 1;
    if(s->armed && s->callback && (s->pending || s->runtime->pending==ORRE_EVENT_LIMIT))return fail(s,"完了通知キューに空きがありません");
    if(s->armed&&s->callback&&s->sequence==UINT32_MAX)return fail(s,"通知世代の上限に達しました");
    const int measured = amount ? orre_runtime_work_begin(s->runtime, ORRE_WORK_FIFO_REPLAY) : 0;
    std::vector<unsigned char> temporary;
    auto &bytes = orre_sms_gx_optimization() ? s->replayBytes : temporary;
    try {bytes.resize(static_cast<size_t>(amount));}catch(const std::bad_alloc&){
        orre_runtime_work_end(s->runtime, ORRE_WORK_FIFO_REPLAY, measured);
        return fail(s,"FIFO読取領域を確保できません");
    }
    uint32_t r=position(*b,b->consumed);
    size_t first=std::min<size_t>(bytes.size(),b->base+span(*b)-r);
    if(first)std::memcpy(bytes.data(),mem(s,r,first),first);if(first<bytes.size())std::memcpy(bytes.data()+first,mem(s,b->base,bytes.size()-first),bytes.size()-first);
    s->running = true;
    orre_sms_gx_set_audio_service(audio_service, s->runtime);
    uint32_t used = 0;
    if (!bytes.empty()) {
        const OrreRenderTimer parse(ORRE_RENDER_FIFO);
        orre_sms_gx_begin_fifo_sync_batch();
        used = GXPC_FifoRun(bytes.data(), uint32_t(bytes.size()));
        orre_sms_gx_end_fifo_sync_batch();
    }
    orre_sms_gx_set_audio_service(nullptr, nullptr);
    s->running = false;
    orre_runtime_work_end(s->runtime, ORRE_WORK_FIFO_REPLAY, measured);
    if(used>bytes.size())return fail(s,"FIFO解析長が要求範囲を超えました",true);
    b->consumed+=used;store(s,*b);
    if(used!=bytes.size())return fail(s,"FIFOが未完の命令で終了しました。再初期化が必要です",true);
    if(s->armed){s->hit=true;if(s->callback){s->pending=true;s->pendingSequence=++s->sequence;if(!orre_runtime_enqueue(s->runtime,notification,s,0,s->pendingSequence))return fail(s,"完了通知の登録に失敗しました",true);}}
    return 1;
}
extern "C" int orre_xd_fifo_run(OrreXdFifo *s) {
    return run_fifo(s, orre_runtime_service_render_audio);
}

extern "C" int orre_xd_fifo_submit_frame(OrreXdFifo *s, void *object, int allow_audio) {
    return set_gpu(s, object, true) && (!object || run_fifo(s,
        allow_audio ? orre_runtime_service_frame_audio : orre_runtime_service_render_audio));
}

extern "C" uint32_t orre_xd_fifo_pi_write(const OrreXdFifo *s) {return active(s)?s->pi:0;}
extern "C" int orre_xd_fifo_fault(const OrreXdFifo *s) {return active(s)?int(s->poison):1;}
extern "C" const char *orre_xd_fifo_error(const OrreXdFifo *s) {return active(s)?s->error:"FIFOの所有・寿命が不正です";}
