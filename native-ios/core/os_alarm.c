#include "os_alarm.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ALARMS 128u
typedef struct {
    uint32_t address,handler;
    int64_t fire;
    uint64_t serial;
    int64_t start,period;
    int active;
} Alarm;
struct OrreAlarms {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    uint32_t interrupt_context;
    uint64_t serial;
    Alarm alarms[ALARMS];
};
static OrreAlarms *current;
static int active(OrreAlarms *a) {
    return a && orre_runtime_active(a->runtime) && a->dispatch &&
        a->dispatch->window==a->runtime->window && a->dispatch->generation==a->runtime->generation;
}
static OrreAlarms *required(void) { if(!active(current)) abort(); return current; }
static void write64(unsigned char *p,uint64_t v) { orre_write_be32(p,(uint32_t)(v>>32)); orre_write_be32(p+4,(uint32_t)v); }
static uint64_t read64(const unsigned char *p) { return (uint64_t)orre_read_be32(p)<<32|orre_read_be32(p+4); }
static unsigned char *memory(OrreAlarms *a,uint32_t address,size_t n) {
    unsigned char *p=orre_guest_pointer(a->runtime->window,address,n); if(!p) abort(); return p;
}
static uint32_t checked(OrreAlarms *a,const void *pointer) {
    uint32_t address;
    if(!pointer || !orre_guest_checked(a->runtime->window,pointer,0x28,&address) ||
       (address<a->interrupt_context+ORRE_CONTEXT_SIZE && a->interrupt_context<address+0x28)) abort();
    return address;
}
static uint32_t callback(OrreAlarms *a,const void *pointer) {
    uint32_t address;
    if(!pointer || !orre_guest_logical(a->runtime->window,pointer,&address) || !orre_dispatch_lookup(a->dispatch,address)) abort();
    return address;
}
static Alarm *find(OrreAlarms *a,uint32_t address,int create) {
    Alarm *free_slot=NULL;
    for(unsigned i=0;i<ALARMS;++i) {
        Alarm *e=a->alarms+i;
        if(e->address==address) return e;
        if(!e->active && !free_slot) free_slot=e;
    }
    if(!create) return NULL;
    if(!free_slot) abort();
    *free_slot=(Alarm){0}; free_slot->address=address; return free_slot;
}
static size_t sorted(OrreAlarms *a,Alarm **items) {
    size_t n=0;
    for(unsigned i=0;i<ALARMS;++i) {
        Alarm *e=a->alarms+i; if(!e->active) continue;
        size_t j=n;
        while(j && (items[j-1]->fire>e->fire || (items[j-1]->fire==e->fire && items[j-1]->serial>e->serial))) {
            items[j]=items[j-1]; --j;
        }
        items[j]=e; ++n;
    }
    return n;
}
static void sync_queue(OrreAlarms *a) {
    Alarm *items[ALARMS]; size_t n=sorted(a,items);
    for(size_t i=0;i<n;++i) {
        Alarm *e=items[i]; unsigned char *p=memory(a,e->address,0x28);
        orre_write_be32(p,e->handler); write64(p+8,e->fire);
        orre_write_be32(p+0x10,i ? items[i-1]->address : 0);
        orre_write_be32(p+0x14,i+1<n ? items[i+1]->address : 0);
        write64(p+0x18,(uint64_t)e->period); write64(p+0x20,(uint64_t)e->start);
    }
}
static void cancel(OrreAlarms *a,Alarm *e) {
    if(!e) return;
    e->active=0; e->handler=0;
    unsigned char *p=memory(a,e->address,0x28);
    orre_write_be32(p,0); orre_write_be32(p+0x10,0); orre_write_be32(p+0x14,0);
}
static int next_period(int64_t start,int64_t period,uint64_t now,int strict,uint64_t *result) {
    if(period<=0 || now>INT64_MAX) return 0;
    if(start>=0 && ((uint64_t)start>now || (!strict && (uint64_t)start==now))) { *result=(uint64_t)start; return 1; }
    uint64_t p=(uint64_t)period,phase;
    if(start>=0) phase=(uint64_t)start%p;
    else { uint64_t magnitude=(uint64_t)(-(start+1))+1; phase=(p-magnitude%p)%p; }
    if(now<phase) { *result=phase; return 1; }
    uint64_t cycles=(now-phase)/p+1;
    if(cycles>((uint64_t)INT64_MAX-phase)/p) return 0;
    *result=phase+cycles*p; return 1;
}
static uint64_t deadline(void *context) {
    OrreAlarms *a=context; uint64_t next=UINT64_MAX;
    for(unsigned i=0;i<ALARMS;++i) if(a->alarms[i].active) {
        uint64_t fire=a->alarms[i].fire<=0 ? 0 : (uint64_t)a->alarms[i].fire;
        if(fire<next) next=fire;
    }
    return next;
}
static size_t dispatch(void *context,uint64_t now) {
    OrreAlarms *a=context; Alarm *items[ALARMS]; uint64_t serials[ALARMS]; size_t n=sorted(a,items),count=0;
    for(size_t i=0;i<n;++i) serials[i]=items[i]->serial;
    for(size_t i=0;i<n;++i) {
        Alarm *e=items[i];
        if(!e->active || e->serial!=serials[i] || (e->fire>=0 && (uint64_t)e->fire>now)) continue;
        uint32_t address=e->address,handler=e->handler;
        if(e->period>0) {
            uint64_t fire;
            if(next_period(e->start,e->period,now,1,&fire)) { e->fire=(int64_t)fire; e->serial=++a->serial; }
            else cancel(a,e);
        } else cancel(a,e);
        sync_queue(a);
        void *original=OSGetCurrentContext(); uint32_t original_address;
        if(!original || !orre_guest_logical(a->runtime->window,original,&original_address) ||
           (original_address<a->interrupt_context+ORRE_CONTEXT_SIZE && a->interrupt_context<original_address+ORRE_CONTEXT_SIZE)) abort();
        void *temporary=memory(a,a->interrupt_context,ORRE_CONTEXT_SIZE);
        memset(temporary,0,ORRE_CONTEXT_SIZE); OSSetCurrentContext(temporary); a->runtime->interrupts=0;
        OrreNativeFunction fn=orre_dispatch_lookup(a->dispatch,handler); if(!fn) abort();
        ((void (*)(void *,void *))fn)(memory(a,address,0x28),original);
        a->runtime->interrupts=0; OSClearContext(temporary); orre_context_switch(a->runtime,original_address); ++count;
    }
    return count;
}
OrreAlarms *orre_alarms_bind(OrreRuntime *runtime,OrreDispatchState *table,void *interrupt_context,char *error,size_t capacity) {
    uint32_t address;
    if(active(current) || !orre_runtime_active(runtime) || !table || table->window!=runtime->window ||
       table->generation!=runtime->generation || !interrupt_context ||
       !orre_guest_checked(runtime->window,interrupt_context,ORRE_CONTEXT_SIZE,&address)) goto invalid;
    OrreAlarms *a=calloc(1,sizeof(*a)); if(!a) goto invalid;
    a->runtime=runtime; a->dispatch=table; a->interrupt_context=address;
    OrreRuntimeSource source={a,deadline,dispatch};
    if(!orre_runtime_add_source(runtime,&source)) { free(a); goto invalid; }
    memset(memory(a,address,ORRE_CONTEXT_SIZE),0,ORRE_CONTEXT_SIZE); current=a; return a;
invalid:
    if(error && capacity) snprintf(error,capacity,"アラーム基盤の初期化条件または資源確保が不正です。");
    return NULL;
}
int orre_alarms_shutdown(OrreAlarms *a) {
    if(!active(a) || a!=current || a->runtime->polling || !orre_runtime_remove_source(a->runtime,a)) return 0;
    for(unsigned i=0;i<ALARMS;++i) if(a->alarms[i].active) cancel(a,a->alarms+i);
    current=NULL; free(a); return 1;
}
void OSInitAlarm(void) { (void)required(); }
void OSCreateAlarm(void *pointer) {
    OrreAlarms *a=required(); uint32_t address=checked(a,pointer); Alarm *e=find(a,address,1);
    if(e->active) abort();
    *e=(Alarm){0}; e->address=address; memset(memory(a,address,0x28),0,0x28);
}
static void set(OrreAlarms *a,void *pointer,int64_t fire,int64_t start,int64_t period,void *handler) {
    uint32_t address=checked(a,pointer),fn=callback(a,handler); Alarm *e=find(a,address,1);
    if(e->active) abort();
    *e=(Alarm){address,fn,fire,++a->serial,start,period,1}; sync_queue(a);
}
void OSSetAlarm(void *pointer,int64_t ticks,void *handler) {
    OrreAlarms *a=required(); uint64_t now=orre_runtime_ticks(a->runtime);
    if(now>INT64_MAX || (ticks>0 && (uint64_t)ticks>(uint64_t)INT64_MAX-now)) abort();
    set(a,pointer,(int64_t)now+ticks,0,0,handler);
}
void OSSetAbsAlarm(void *pointer,int64_t time,void *handler) { set(required(),pointer,time,0,0,handler); }
void OSSetPeriodicAlarm(void *pointer,int64_t start,int64_t period,void *handler) {
    OrreAlarms *a=required(); uint64_t fire;
    if(!next_period(start,period,orre_runtime_ticks(a->runtime),0,&fire)) abort();
    set(a,pointer,(int64_t)fire,start,period,handler);
}
void OSCancelAlarm(void *pointer) {
    OrreAlarms *a=required(); cancel(a,find(a,checked(a,pointer),0)); sync_queue(a);
}
void OSSetAlarmTag(void *pointer,uint32_t tag) { OrreAlarms *a=required(); orre_write_be32(memory(a,checked(a,pointer),0x28)+4,tag); }
void OSCancelAlarms(uint32_t tag) {
    OrreAlarms *a=required();
    for(unsigned i=0;i<ALARMS;++i) {
        Alarm *e=a->alarms+i;
        if(e->active && orre_read_be32(memory(a,e->address,0x28)+4)==tag) cancel(a,e);
    }
    sync_queue(a);
}
int32_t OSCheckAlarmQueue(void) {
    OrreAlarms *a=required(); Alarm *items[ALARMS]; size_t n=sorted(a,items);
    for(size_t i=0;i<n;++i) {
        unsigned char *p=memory(a,items[i]->address,0x28);
        if(orre_read_be32(p)!=items[i]->handler || read64(p+8)!=(uint64_t)items[i]->fire ||
           read64(p+0x18)!=(uint64_t)items[i]->period || read64(p+0x20)!=(uint64_t)items[i]->start ||
           orre_read_be32(p+0x10)!=(i ? items[i-1]->address : 0) ||
           orre_read_be32(p+0x14)!=(i+1<n ? items[i+1]->address : 0)) return 0;
    }
    return 1;
}
