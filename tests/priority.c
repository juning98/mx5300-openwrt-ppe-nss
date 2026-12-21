/* SPDX-License-Identifier: GPL-2.0-only */
/* Exercise unmodified driver functions against emulated DMA, rings and skbs. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef unsigned long long u64;
typedef int spinlock_t;
typedef u32 dma_addr_t;
#include "decl.inc"

enum dma_data_direction {DMA_TO_DEVICE=1, DMA_FROM_DEVICE, DMA_BIDIRECTIONAL};
enum { ETH_HLEN=14, PACKET_MULTICAST=2, CHECKSUM_NONE=0, CHECKSUM_UNNECESSARY=1,
       CHECKSUM_COMPLETE=2, CHECKSUM_PARTIAL=3, NETIF_F_RXCSUM=128 };
struct net_device { u32 real_num_rx_queues, features; };
struct napi_struct { int dummy; };
struct sk_buff {
    u8 *head,*data,*tail;
    u32 len,priority,protocol,pkt_type,ip_summed,hash,queue_mapping;
    u32 slot,dma;
    bool tx,bidir,gso,nonlinear;
};
struct nss_if_mem_map {u32 h2n_hlos_index[NSS_H2N_RINGS],h2n_nss_index[NSS_H2N_RINGS];};
struct nss_core {
    bool running;
    struct { bool target,active; } mx;
    struct net_device *iface[NSS_INTERFACE_MAX];
    struct nss_if_mem_map *if_map;
    struct nss_h2n_ring h2n[NSS_H2N_RINGS];
    struct nss_n2h_ring n2h[NSS_N2H_RINGS];
    u32 empty_room;
    long long mx_linear_fail,mx_head_fail,mx_dma_fail,mx_slot_fail,mx_busy;
};

static int maps,unmaps,claims,returns,doorbells,raw,handled,ether,snoops,stats,delivered;
static int fail_dma,fail_slot,fail_linear,fail_cow;
static unsigned int cpu;
static bool nss_tx_reusable;
static int last_dir;
static struct net_device dev;
static struct nss_core core;
static struct nss_if_mem_map mem;
static struct h2n_descriptor rings[NSS_H2N_RINGS][NSS_RING_ENTRIES];
static struct napi_struct napi;
static u8 room[2176];
static struct sk_buff skb;
#define READ_ONCE(v) (v)
#define WRITE_ONCE(v,n) ((v)=(n))
#define atomic64_inc(v) (++*(v))
#define atomic64_read(v) (*(v))
#define rcu_dereference_bh(p) (p)
#define rcu_access_pointer(p) (p)
#define dma_unmap_single(d,a,l,dir) do{assert((a)==0x1800 && (l)==sizeof(room));last_dir=(dir);unmaps++;}while(0)
#define dma_map_single(d,a,l,dir) (assert((a)==room && (l)==sizeof(room)),last_dir=(dir),maps++,fail_dma?0:0x1800)
#define dma_mapping_error(d,a) (!(a))
#define skb_reserve(s,n) do{(s)->data+=(n);(s)->tail+=(n);}while(0)
#define skb_put(s,n) do{(s)->len+=(n);(s)->tail+=(n);assert((s)->tail<=room+sizeof(room));}while(0)
#define nss_wifili_rx_80211(i,d,s,n) (handled++,raw)
#define eth_type_trans(s,d) (ether++,0x0800)
#define nss_wifili_me_snoop(i,s) (++snoops)
#define dev_sw_netstats_rx_add(d,n) (++stats)
#define napi_gro_receive(n,s) (++delivered)
#define skb_record_rx_queue(s,q) ((s)->queue_mapping=(q)+1)
#define skb_get_hash(s) ((s)->hash)
#define skb_is_nonlinear(s) ((s)->nonlinear)
#define skb_is_gso(s) ((s)->gso)
#define skb_linearize(s) (fail_linear)
#define skb_headroom(s) ((u32)((s)->data-(s)->head))
#define skb_cow_head(s,n) (fail_cow)
#define skb_set_tail_pointer(s,n) ((s)->tail=(s)->data+(n))
#define skb_end_pointer(s) ((s)->head+sizeof(room))
#define nss_lent_take(c,s) (fail_slot?-1:(claims++,7))
#define nss_lent_put(c,x) do{assert((x)==7);returns++;}while(0)
#define NSS_SKB_CB(s) (s)
#define scoped_guard(type,l) if ((void)(l),true)
#define dma_wmb() ((void)0)
#define nss_doorbell(c,n) do{assert((n)==1);doorbells++;}while(0)
#define raw_smp_processor_id() (cpu)
#include "actual.inc"

static void init(void)
{
    skb=(struct sk_buff){.head=room,.data=room,.tail=room};
    maps=unmaps=claims=returns=doorbells=raw=handled=ether=snoops=stats=delivered=0;
    fail_dma=fail_slot=fail_linear=fail_cow=0;
    nss_tx_reusable=false;
    core.running=core.mx.target=core.mx.active=true;
    core.iface[30]=&dev;
    core.empty_room=sizeof(room);
    core.if_map=&mem;
    dev.real_num_rx_queues=4;
    dev.features=NETIF_F_RXCSUM;
}
static bool receive(struct n2h_descriptor *d,unsigned int q)
{
    return nss_data_recv(&core,&napi,d,&skb,q);
}
static void rx(void)
{
    int total=0;
    struct n2h_descriptor d={.buffer_type=3,.interface_num=30,.buffer=0x1800,
        .payload_len=1500,.payload_offs=128};
    for(unsigned int pri=0;pri<256;pri++)
    for(unsigned int q=0;q<6;q++)
    for(unsigned int flags=0;flags<16;flags++)
    for(int mode=0;mode<7;mode++){
        init(); total++;
        d.pri=pri;d.bit_flags=flags;d.service_code=(mode==1);
        core.mx.target=(mode!=2);core.mx.active=(mode!=3);
        if(mode==4)dev.features=0;
        if(mode==5)dev.real_num_rx_queues=1;
        raw=(mode==6);
        skb.pkt_type=(pri&1)?PACKET_MULTICAST:0;
        bool take=!raw && mode!=1 && mode!=2 && mode!=3 && q && q<5 && (flags&12)==12;
        assert(receive(&d,q));
        assert(unmaps==1 && last_dir==DMA_FROM_DEVICE && handled==1);
        assert(skb.len==1500 && skb.data==room+128 && skb.tail==room+1628);
        assert(skb.priority==(take?pri:0));
        assert(skb.queue_mapping==((take && q<=dev.real_num_rx_queues)?q:0));
        assert(skb.ip_summed==(take && mode!=4 && (flags&2)?CHECKSUM_UNNECESSARY:CHECKSUM_NONE));
        assert(ether==!raw && stats==!raw && delivered==!raw && snoops==(!raw && (pri&1)));
    }
    init();d.service_code=0;
    d.interface_num=NSS_INTERFACE_MAX;assert(!receive(&d,1));
    d.interface_num=29;assert(!receive(&d,1));
    d.interface_num=30;d.payload_offs=65530;assert(!receive(&d,1));
    d.payload_offs=0;d.payload_len=13;assert(!receive(&d,1));
    d.payload_len=14;d.buffer_type=6;assert(!receive(&d,1));
    assert(!handled && !delivered && !unmaps);
    d.buffer_type=3;d.payload_offs=2162;assert(receive(&d,UINT32_MAX));
    assert(!skb.priority && !skb.queue_mapping);
    printf("R%d RX=%d guards, raw path, priority, service, L4 and queue OK\n",7,total);
}
static void frame(void)
{
    init();skb_reserve(&skb,16);skb_put(&skb,60);
    memset(skb.data,0x35,60);
}
static void tx(void)
{
    u64 total=0;
    for(u32 i=3;i<11;i++)core.h2n[i].desc=rings[i];
    for(unsigned int p=0;p<258;p++)
    for(cpu=0;cpu<8;cpu++)
    for(unsigned int cs=0;cs<4;cs++)
    for(int mode=0;mode<8;mode++){
        frame();total++;
        u32 pr=p<256?p:(p==256?0x10003:UINT32_MAX);
        u16 flags=mode==1?0x2000:0;
        skb.priority=pr;skb.hash=(cpu*41+p*7+cs*101);
        skb.ip_summed=cs;skb.queue_mapping=(cpu+2)&3;
        if(mode==2)core.mx.active=false;
        if(mode==3)core.mx.target=false;
        if(mode==4)core.iface[30]=NULL;
        if(mode==5)skb.gso=true;
        if(mode==6)nss_tx_reusable=true;
        unsigned int iface=mode==7?NSS_INTERFACE_MAX:30;
        bool pair=mode==0 && pr<=15;
        unsigned int q=pair?3+2*(cpu%4)+!!pr:3+skb.hash%8;
        assert(q>=3 && q<=10);
        struct nss_h2n_ring *t=&core.h2n[q];
        t->hlos_index=127;mem.h2n_nss_index[q]=1;mem.h2n_hlos_index[q]=127;
        memset(&t->desc[127],0xcc,sizeof(struct h2n_descriptor));
        assert(nss_data_send(&core,&skb,iface,flags)==0);
        assert(maps==1 && !unmaps && claims==1 && !returns && doorbells==1);
        assert(last_dir==(flags?DMA_BIDIRECTIONAL:DMA_TO_DEVICE));
        assert(skb.queue_mapping==((cpu+2)&3) && skb.priority==pr && skb.bidir==!!flags);
        assert(skb.tx && skb.dma==0x1800 && skb.slot==7);
        assert(!t->hlos_index && !mem.h2n_hlos_index[q]);
        struct h2n_descriptor *d=&t->desc[127];
        assert(d->qos_tag==(pair?pr:0));
        u32 expected=12|flags|(cs==3?3:0)|(pair && cs==1?16:0)|(mode==6?0x8000:0);
        assert(d->bit_flags==expected && d->opaque==(uintptr_t)&skb);
        assert(d->buffer==0x1800 && d->buffer_type==2 && d->buffer_len==2176);
        assert(d->interface_num==iface && d->payload_offs==16 && d->payload_len==60 && d->mss==0);
    }
    printf("R%d TX=%llu AC unchanged, ring wrap, tags and fallbacks OK\n",7,total);
}
static void negative(void)
{
    frame();core.running=false;assert(nss_data_send(&core,&skb,30,0)==-ENODEV && !maps);
    frame();skb.nonlinear=true;fail_linear=1;
    assert(nss_data_send(&core,&skb,30,0)==-ENOMEM && !maps);
    frame();skb.data++;fail_cow=true;
    assert(nss_data_send(&core,&skb,30,0)==-ENOBUFS && !maps);
    frame();fail_dma=true;
    assert(nss_data_send(&core,&skb,30,0)==-ENOMEM && maps==1 && !unmaps && !claims);
    frame();fail_slot=true;
    assert(nss_data_send(&core,&skb,30,0)==-ENOBUFS && maps==1 && unmaps==1 && !claims && !doorbells);
    for(int i=3;i<11;i++){
        frame();cpu=(i-3)/2;skb.priority=(i-3)&1;skb.hash=i-3;
        mem.h2n_nss_index[i]=1;
        struct h2n_descriptor saved=rings[i][0];
        assert(nss_data_send(&core,&skb,30,0)==-EBUSY);
        assert(!memcmp(&saved,&rings[i][0],sizeof(saved)));
        assert(claims==1 && returns==1 && !doorbells && maps==1 && unmaps==1 && !skb.tx);
        assert(core.h2n[i].hlos_index==0 && !mem.h2n_hlos_index[i]);
        assert(core.mx_busy==i-2);
    }
    assert(core.mx_linear_fail==1 && core.mx_head_fail==1);
    assert(core.mx_dma_fail==1 && core.mx_slot_fail==1);
    puts("PASS early failures, busy on all eight data rings, descriptor untouched, DMA and slot returned");
}
int main(void){rx();tx();negative();return 0;}
