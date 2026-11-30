#include "gx_geometry.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { POSITION=9,COLOR=11,MAX_PAYLOAD=1048560 };
typedef struct { uint8_t components,type,fraction; } Format;
typedef struct { uint32_t address; uint8_t stride; } Array;
struct OrreGXGeometry {
    OrreRuntime *runtime; OrreGXTriangles triangles; void *context;
    Format formats[8][2]; Array arrays[2]; uint8_t descriptors[26];
    unsigned char header[3],*payload; size_t header_size,used,needed,allocated,vertex_size;
    unsigned primitive,format,count; int emitting,failed; char error[192];
};
static OrreGXGeometry *current;
static int valid(OrreGXGeometry *g) { return g && g==current && orre_runtime_active(g->runtime); }
static int fail(OrreGXGeometry *g,const char *error) { g->failed=1; snprintf(g->error,sizeof(g->error),"%s",error); return 0; }
static OrreGXGeometry *required(void) { if(!valid(current) || current->failed || current->emitting) abort(); return current; }
static int idle(OrreGXGeometry *g) { return !g->header_size && !g->needed && !g->emitting; }
int orre_gx_geometry_ready(void) { return !current || (valid(current) && !current->failed && idle(current)); }
OrreGXGeometry *orre_gx_geometry_bind(OrreRuntime *r,OrreGXTriangles triangles,void *context,char *error,size_t capacity) {
    if(current || !orre_runtime_active(r) || !triangles) {
        if(error && capacity) snprintf(error,capacity,"頂点読取基盤の初期化条件が不正です。");
        return NULL;
    }
    OrreGXGeometry *g=calloc(1,sizeof(*g)); if(!g) return NULL;
    g->runtime=r; g->triangles=triangles; g->context=context;
    for(unsigned f=0;f<8;++f) { g->formats[f][0]=(Format){3,4,0}; g->formats[f][1]=(Format){4,5,0}; }
    ++r->dependents; current=g; return g;
}
int orre_gx_geometry_reset(OrreGXGeometry *g) {
    if(!valid(g) || g->emitting) return 0;
    g->header_size=g->used=g->needed=0; g->failed=0; g->error[0]=0; return 1;
}
int orre_gx_geometry_shutdown(OrreGXGeometry *g) {
    if(!valid(g) || !idle(g)) return 0;
    --g->runtime->dependents; current=NULL; free(g->payload); free(g); return 1;
}
const char *orre_gx_geometry_error(OrreGXGeometry *g) { return valid(g) ? g->error : "頂点読取基盤が無効です。"; }
static int slot(uint32_t attribute) { return attribute==POSITION ? 0 : attribute==COLOR ? 1 : -1; }
void GXClearVtxDesc(void) { OrreGXGeometry *g=required(); if(!idle(g)) abort(); memset(g->descriptors,0,sizeof(g->descriptors)); }
void GXSetVtxDesc(uint32_t attribute,uint32_t mode) {
    OrreGXGeometry *g=required(); if(!idle(g) || attribute>=26 || mode>3 || (mode && slot(attribute)<0)) abort();
    g->descriptors[attribute]=(uint8_t)mode;
}
void GXSetVtxAttrFmt(uint32_t format,uint32_t attribute,uint32_t components,uint32_t type,uint8_t fraction) {
    OrreGXGeometry *g=required(); int index=slot(attribute);
    if(!idle(g) || format>=8 || index<0 || components>1 || fraction>31 || (index==0 ? type>4 : type>5)) abort();
    Format f={(uint8_t)(index==0 ? components+2 : type<3 ? 3 : 4),(uint8_t)type,fraction};
    g->formats[format][index]=f;
}
void GXSetArray(uint32_t attribute,const void *base,uint8_t stride) {
    OrreGXGeometry *g=required(); int index=slot(attribute); uint32_t address;
    if(!idle(g) || index<0 || !stride || !base || !orre_guest_checked(g->runtime->window,base,1,&address)) abort();
    g->arrays[index]=(Array){address,stride};
}
static size_t bytes(Format f,int color) {
    static const unsigned char sizes[6]={2,3,4,2,3,4};
    return color ? sizes[f.type] : (size_t)f.components*(f.type<2 ? 1 : f.type<4 ? 2 : 4);
}
static int begin(OrreGXGeometry *g,unsigned opcode,unsigned count) {
    unsigned primitive=opcode&0xf8,format=opcode&7;
    if(primitive!=0x80 && primitive!=0x90 && primitive!=0x98 && primitive!=0xa0) return fail(g,"未対応の描画命令です。");
    if(count && ((primitive==0x80 && count%4) || (primitive==0x90 && count%3) || ((primitive==0x98 || primitive==0xa0) && count<3)))
        return fail(g,"描画の頂点数が不正です。");
    if(!g->descriptors[POSITION]) return fail(g,"位置の頂点記述が未設定です。");
    size_t size=0;
    for(unsigned i=0;i<2;++i) {
        unsigned mode=g->descriptors[i ? COLOR : POSITION];
        size+=mode==1 ? bytes(g->formats[format][i],i!=0) : mode==2 ? 1 : mode==3 ? 2 : 0;
    }
    if(size>16 || count>MAX_PAYLOAD/size) return fail(g,"頂点列が上限を超えています。");
    size_t needed=size*count;
    if(needed>g->allocated) {
        void *p=realloc(g->payload,needed); if(!p) return fail(g,"頂点列の領域を確保できません。");
        g->payload=p; g->allocated=needed;
    }
    g->primitive=primitive; g->format=format; g->count=count; g->vertex_size=size; g->needed=needed; g->used=0; return 1;
}
static unsigned read16(const unsigned char *p) { return (unsigned)p[0]<<8|p[1]; }
static int attribute(OrreGXGeometry *g,const unsigned char **input,unsigned index,const unsigned char **data) {
    unsigned mode=g->descriptors[index ? COLOR : POSITION]; size_t size=bytes(g->formats[g->format][index],index!=0);
    if(mode==1) { *data=*input; *input+=size; return 1; }
    unsigned value=mode==2 ? *(*input)++ : read16(*input); if(mode==3) *input+=2;
    Array a=g->arrays[index]; uint64_t address=(uint64_t)a.address+(uint64_t)value*a.stride;
    if(!a.address || !a.stride || address>UINT32_MAX || !(*data=orre_guest_pointer(g->runtime->window,(uint32_t)address,size)))
        return fail(g,"参照する頂点配列の領域が不正です。");
    return 1;
}
static float component(const unsigned char *p,Format f) {
    if(f.type==4) { uint32_t word=orre_read_be32(p); float v; memcpy(&v,&word,4); return v; }
    int value=f.type<2 ? p[0] : (int)read16(p);
    if(f.type==1 && value>=128) value-=256;
    if(f.type==3 && value>=32768) value-=65536;
    return (float)value/(float)(UINT32_C(1)<<f.fraction);
}
static unsigned char expand(unsigned value,unsigned bits) { return (unsigned char)(bits==4 ? value*17 : bits==5 ? value<<3|value>>2 : value<<2|value>>4); }
static void color(const unsigned char *p,unsigned type,unsigned char *rgba) {
    uint32_t v;
    switch(type) {
    case 0: v=read16(p); rgba[0]=expand(v>>11,5); rgba[1]=expand(v>>5&63,6); rgba[2]=expand(v&31,5); rgba[3]=255; break;
    case 1: case 2: memcpy(rgba,p,3); rgba[3]=255; break;
    case 3: v=read16(p); for(unsigned i=0;i<4;++i) rgba[i]=expand(v>>(12-i*4)&15,4); break;
    case 4: v=(uint32_t)p[0]<<16|(uint32_t)p[1]<<8|p[2]; for(unsigned i=0;i<4;++i) rgba[i]=expand(v>>(18-i*6)&63,6); break;
    default: memcpy(rgba,p,4); break;
    }
}
static int emit(OrreGXGeometry *g) {
    OrreGXVertex *vertices=calloc(g->count,sizeof(*vertices)); if(!vertices) return fail(g,"頂点の展開領域を確保できません。");
    const unsigned char *input=g->payload; Format f=g->formats[g->format][0]; int ok=0;
    for(unsigned i=0;i<g->count;++i) {
        const unsigned char *p; if(!attribute(g,&input,0,&p)) goto done;
        unsigned step=f.type<2 ? 1 : f.type<4 ? 2 : 4;
        for(unsigned c=0;c<f.components;++c) {
            vertices[i].position[c]=component(p+c*step,f);
            if(!isfinite(vertices[i].position[c])) { fail(g,"頂点位置が有限値ではありません。"); goto done; }
        }
        memset(vertices[i].rgba,255,4);
        if(g->descriptors[COLOR]) { if(!attribute(g,&input,1,&p)) goto done; color(p,g->formats[g->format][1].type,vertices[i].rgba); }
    }
    if((size_t)(input-g->payload)!=g->needed) { fail(g,"頂点の読取長が一致しません。"); goto done; }
    size_t triangles=g->primitive==0x90 ? g->count/3 : g->primitive==0x80 ? g->count/2 : g->count-2;
    OrreGXVertex *list=malloc(triangles*3*sizeof(*list)); if(!list) { fail(g,"三角形列を確保できません。"); goto done; }
    for(size_t t=0;t<triangles;++t) {
        size_t a,b,c;
        if(g->primitive==0x90) { a=t*3; b=a+1; c=a+2; }
        else if(g->primitive==0x80) { size_t start=t/2*4; a=start; b=start+1+(t&1); c=start+2+(t&1); }
        else if(g->primitive==0x98) { a=t+(t&1); b=t+1-(t&1); c=t+2; }
        else { a=0; b=t+1; c=t+2; }
        list[t*3]=vertices[a]; list[t*3+1]=vertices[b]; list[t*3+2]=vertices[c];
    }
    g->emitting=1; ok=g->triangles(g->context,list,triangles*3,g->error,sizeof(g->error)); g->emitting=0; free(list);
    if(!ok) { g->failed=1; if(!g->error[0]) snprintf(g->error,sizeof(g->error),"三角形の受信側で処理に失敗しました。"); }
done:
    free(vertices); return ok;
}
int orre_gx_geometry_feed(OrreGXGeometry *g,const unsigned char *data,size_t size) {
    if(!valid(g) || g->emitting || g->failed || (!data && size) || size>MAX_PAYLOAD+3) return 0;
    for(size_t i=0;i<size;++i) {
        if(g->needed) {
            g->payload[g->used++]=data[i];
            if(g->used==g->needed) { if(!emit(g)) return 0; g->needed=g->used=0; }
        } else if(!g->header_size && !data[i]) continue;
        else {
            g->header[g->header_size++]=data[i];
            if(g->header_size==1 && (data[i]&0x80)==0) return fail(g,"CP/BP/XFなど、この段階で未対応の描画命令です。");
            if(g->header_size==3) {
                if(!begin(g,g->header[0],read16(g->header+1))) return 0;
                g->header_size=0;
            }
        }
    }
    return 1;
}
void GXBegin(uint32_t primitive,uint32_t format,uint16_t count) {
    OrreGXGeometry *g=required(); if(!idle(g) || primitive>255 || (primitive&7) || format>=8) abort();
    unsigned char header[3]={(unsigned char)(primitive|format),(unsigned char)(count>>8),(unsigned char)count};
    if(!orre_gx_geometry_feed(g,header,3)) abort();
}
void GXEnd(void) { if(!idle(required())) abort(); }
void colo_wgpipe_i8(uint8_t value) { if(!orre_gx_geometry_feed(required(),&value,1)) abort(); }
void colo_wgpipe_i16(uint16_t value) { unsigned char p[2]={(unsigned char)(value>>8),(unsigned char)value}; if(!orre_gx_geometry_feed(required(),p,2)) abort(); }
void colo_wgpipe_i32(uint32_t value) { unsigned char p[4]; orre_write_be32(p,value); if(!orre_gx_geometry_feed(required(),p,4)) abort(); }
void colo_wgpipe_i64(uint64_t value) { unsigned char p[8]; for(unsigned i=0;i<8;++i) p[i]=(unsigned char)(value>>(56-i*8)); if(!orre_gx_geometry_feed(required(),p,8)) abort(); }
void GXCallDisplayList(const void *list,uint32_t size) {
    OrreGXGeometry *g=required(); uint32_t address; const unsigned char *p=orre_guest_checked(g->runtime->window,list,size,&address);
    if(!idle(g) || !list || !p || (address&31) || size>MAX_PAYLOAD+3 || !orre_gx_geometry_feed(g,p,size) || !idle(g)) abort();
}
