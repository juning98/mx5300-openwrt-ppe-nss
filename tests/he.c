/* SPDX-License-Identifier: GPL-2.0-only */
/* Test only. Exact production helpers included in he-paths.inc. */
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
typedef uint8_t u8;
typedef uint16_t u16;
typedef uint16_t __le16;
typedef uint32_t u32;
#define static_assert _Static_assert
#define BIT(n) (1u << (n))
#define FIELD_PREP(m,v) (((v)<<__builtin_ctz(m)) & (m))
#define U16_MAX UINT16_MAX
#define module_param_named(...)
#define MODULE_PARM_DESC(...)
#define lockdep_assert_held(m) assert(*(m))
#define cpu_to_le16(v) (v)
#define rcu_access_pointer(s) (s)
#define ETH_ALEN 6
#define WMI_VDEV_PARAM_SET_HEMU_MODE 0x8002
#define WMI_VDEV_PARAM_SET_HE_SOUNDING_MODE 0x87
#define ATH11K_HW_IPQ8074 7
#define ATH11K_FIRMWARE_MODE_NORMAL 0
#define WMI_VDEV_TYPE_AP 1
#define WMI_VDEV_SUBTYPE_NONE 0
#define NL80211_IFTYPE_AP 3
#define NL80211_IFTYPE_MESH_POINT 7
#define ATH11K_FLAG_CRASH_FLUSH 0
#define IEEE80211_STA_AUTH 2
#define IEEE80211_STA_ASSOC 3
#define IEEE80211_FCTL_PROTECTED 0x4000
#define IEEE80211_FCTL_MOREFRAGS 0x0400
#define IEEE80211_FCTL_ORDER 0x8000
#define IEEE80211_FCTL_TODS 0x0100
#define IEEE80211_FCTL_FROMDS 0x0200
#define IEEE80211_SCTL_FRAG 0xf
#define ieee80211_is_assoc_resp(fc) (((fc)&0xfc)==0x10)
#define ieee80211_is_reassoc_resp(fc) (((fc)&0xfc)==0x30)
#define ieee80211_is_probe_resp(fc) (((fc)&0xfc)==0x50)
#define ieee80211_is_beacon(fc) (((fc)&0xfc)==0x80)
#define ether_addr_equal(a,b) (memcmp(a,b,6)==0)
#define IEEE80211_TX_CTL_INJECTED 1
#define ATH11K_SKB_CIPHER_SET 2
#define ATH11K_SKB_CB(skb) (skb)
#define IEEE80211_SKB_CB(skb) (skb)
#define skb_shared(skb) ((skb)->shared)
#define skb_cloned(skb) ((skb)->cloned)
#define skb_is_nonlinear(skb) ((skb)->nonlinear)
#define test_bit(bit,ptr) ((*(ptr))&BIT(bit))
enum {
    WLAN_EID_MMIE=76, WLAN_EID_FRAGMENT=242, WLAN_EID_MIC=140, WLAN_EID_MULTIPLE_BSSID=71,
    WLAN_EID_FAST_BSS_TRANSITION=55, WLAN_EID_VENDOR_SPECIFIC=221, WLAN_EID_EXTENSION=255,
    WLAN_EID_EXT_FILS_SESSION=4, WLAN_EID_EXT_FILS_KEY_CONFIRM=3,
    WLAN_EID_EXT_MULTIPLE_BSSID_CONFIGURATION=55, WLAN_EID_EXT_HE_MU_EDCA=38
};
#include "he-defs.inc"

struct ieee80211_mgmt {
    __le16 frame_control,duration;
    u8 da[6],sa[6],bssid[6];
    __le16 seq_ctrl;
    union {
        struct {u8 fixed[12];u8 variable[0];} beacon,probe_resp;
        struct {__le16 caps,status_code,aid;u8 variable[0];} assoc_resp;
    } u;
} __attribute__((packed));
struct sk_buff { u8 *data; size_t len; bool shared,cloned,nonlinear; u32 flags; };
struct ieee80211_bss_conf {
    bool he_support,nontransmitted,ema_ap,tx_bss_conf,he_su_beamformer,he_mu_beamformer;
    bool he_full_ul_mumimo,he_su_beamformee,csa_active,color_change_active;
};
struct ieee80211_vif {int type;bool p2p;u8 addr[6];struct ieee80211_bss_conf bss_conf;};
struct ath11k_base {
    int hw_rev,fw_mode,nss_soc;bool nss_offload;
    struct {struct {char fw_build_id[129];}target;}qmi;
    u32 dev_flags;
};
struct ieee80211_hw {int unused;};
struct ath11k {struct ath11k_base *ab;struct ieee80211_hw *hw;int conf_mutex;};
struct ath11k_vif {
    struct ath11k *ar;struct ieee80211_vif *vif;
    struct ath11k_mx5300_mu mx_mu;
    int nss_ifnum,vdev_type,vdev_subtype,vdev_id;
    bool is_up,is_started,do_not_send_tmpl,bcca_zero_sent;
};
struct ath11k_sta {u8 mx_mu_class;};
struct ieee80211_sta {struct {struct {bool has_he;}he_cap;}deflink;struct ath11k_sta drv;};
#define ath11k_sta_to_arsta(s) (&(s)->drv)
struct ieee80211_mutable_offsets {int tim_offset;};
static bool board,ath11k_nss_host_tx,ath11k_mx5300_oem_ap;
static int calls,fail_call,beacons,fail_beacon,mode,freed,infos;
static unsigned int id[2],value[2];
static struct ath11k_base ab;
static struct ieee80211_hw hw;
static struct ath11k ar;
static struct ieee80211_vif vif;
static struct ath11k_vif v;
static u8 buf[256],snapshot[256],last[256];
static struct sk_buff pkt;
static size_t qpos;
static bool of_machine_is_compatible(const char *s) {assert(!strcmp(s,"linksys,mx5300"));return board;}
static void logmsg(struct ath11k_base *b,const char *fmt,...) {assert(b==&ab && fmt);}
#define ath11k_warn(...) logmsg(__VA_ARGS__)
#define ath11k_info(...) do {infos++;logmsg(__VA_ARGS__);} while(0)
static int ath11k_wmi_vdev_set_param_cmd(struct ath11k *a,int vid,u32 key,u32 val) {
    assert(a==&ar && vid==30 && calls<2);id[calls]=key;value[calls]=val;
    return ++calls==fail_call ? -EIO : 0;
}
static const u8 baseac[]={0x08,0xa9,255,0x2f,0xa9,255,0x45,0x75,255,0x65,0x75,255};
static const u8 wmm[]={221,24,0,0x50,0xf2,2,1,1,0x81,0,3,164,0,0,39,164,0,0,66,67,94,0,98,50,47,0};
static const u8 addr[]={2,10,20,30,40,50};
static void packet(int type) {
    memset(buf,0,sizeof(buf));buf[0]=type;memcpy(buf+10,addr,6);memcpy(buf+16,addr,6);
    int pos=(type==0x10||type==0x30)?30:36;
    memcpy(buf+pos,(u8[]){0,2,65,66},4);pos+=4;
    memcpy(buf+pos,wmm,sizeof(wmm));pos+=sizeof(wmm);
    buf[pos++]=255;buf[pos++]=14;buf[pos++]=38;
    qpos=pos;buf[pos++]=0xb0;memcpy(buf+pos,baseac,12);pos+=12;
    buf[pos++]=1;buf[pos++]=1;buf[pos++]=0x82;
    pkt=(struct sk_buff){.data=buf,.len=(size_t)pos};
    memcpy(snapshot,buf,sizeof(buf));
}
static struct sk_buff *ieee80211_beacon_get_template(struct ieee80211_hw *h,
            struct ieee80211_vif *vi,struct ieee80211_mutable_offsets *off,int link) {
    assert(h==&hw && vi==&vif && link==0);off->tim_offset=36;
    if (mode==1) return NULL;
    packet(0x80);
    if (mode==2)buf[qpos+1]^=1;
    return &pkt;
}
static int ath11k_mac_set_vif_params(struct ath11k_vif *x,struct sk_buff *s){assert(x==&v&&s==&pkt);return mode==3;}
static bool ath11k_mac_set_nontx_vif_params(struct ath11k_vif *x,struct ath11k_vif *y,struct sk_buff *s){(void)x;(void)y;(void)s;assert(0);return false;}
static void kfree_skb(struct sk_buff *p) {assert(p==&pkt);freed++;}
static int ath11k_wmi_bcn_tmpl(struct ath11k *a,int vid,struct ieee80211_mutable_offsets *off,struct sk_buff *s,int ema) {
    assert(a==&ar&&vid==30&&off->tim_offset==36&&s==&pkt&&ema==0);beacons++;
    if(fail_beacon)return -EIO;
    memcpy(last,buf,sizeof(buf));return 0;
}

#include "he-paths.inc"

static void init(void) {
    ath11k_mx5300_oem_he=3;
    board=ath11k_mx5300_oem_ap=true;ath11k_nss_host_tx=false;
    ab=(struct ath11k_base){.hw_rev=7,.nss_offload=1};
    strcpy(ab.qmi.target.fw_build_id,"QC_IMAGE_VERSION_STRING=WLAN.HK.2.9.0.1-02146-QCAHKSWPL_SILICONZ-1");
    ar=(struct ath11k){.ab=&ab,.hw=&hw,.conf_mutex=1};
    vif=(struct ieee80211_vif){.type=3,.bss_conf={.he_support=1}};
    memcpy(vif.addr,addr,6);
    v=(struct ath11k_vif){.ar=&ar,.vif=&vif,.nss_ifnum=30,.vdev_type=1,.vdev_id=30,.is_up=1,.is_started=1};
    calls=fail_call=fail_beacon=mode=beacons=freed=infos=0;
    assert(ath11k_mx5300_tcl(&ab));
}

static void test_modes(void) {
    int n=0;
    for(int gate=0;gate<18;gate++)for(int cap=0;cap<16;cap++)for(int m=0;m<4;m++)for(int fail=0;fail<3;fail++) {
        init();struct ieee80211_bss_conf *c=&vif.bss_conf;
        c->he_su_beamformer=cap&1;c->he_mu_beamformer=cap&2;c->he_su_beamformee=cap&4;c->he_full_ul_mumimo=cap&8;
        switch(gate) {
        case 1:board=false;break;case 2:ath11k_mx5300_oem_ap=false;break;
        case 3:ath11k_nss_host_tx=true;break;case 4:ab.nss_offload=0;break;
        case 5:ab.hw_rev=1;break;case 6:ab.nss_soc=-1;break;case 7:ab.fw_mode=3;break;
        case 8:v.nss_ifnum=-1;break;case 9:v.vdev_subtype=1;break;case 10:v.vdev_type=2;break;
        case 11:vif.p2p=true;break;case 12:vif.type=7;break;case 13:c->he_support=0;break;
        case 14:ab.qmi.target.fw_build_id[32]='?';break;
        case 15:c->nontransmitted=1;break;case 16:c->ema_ap=1;break;case 17:c->tx_bss_conf=1;break;
        }
        fail_call=fail;ath11k_mx5300_oem_he=m;
        assert(ath11k_mx5300_he(&v,2)==(!gate&&!!(m&2)));
        bool old=stock_conf(&v);int oldcalls=calls;u32 oldmask=value[0];calls=0;
        bool ok=ath11k_mac_set_he_txbf_conf(&v);
        assert(old==ok && calls==oldcalls && calls==(gate==13?0:(fail==1?1:2)));
        if(calls)assert(id[0]==0x8002&&value[0]==oldmask);
        if(calls==2)assert(id[1]==0x87&&value[1]==(!gate&&(m&1)?1:9));
        assert(!infos);n++;
    }
    printf("PASS %d upstream/R7 HE capability, selector, role and send-error cases\n",n);
}

static void reference(unsigned n,unsigned h,u8 out[12]) {
    const unsigned a0[]={3,7,2,2},a1[]={8,15,5,5},lo[]={4,4,3,2},hi[]={9,9,5,5};
    memcpy(out,baseac,12);
    if(!n||h>=n)return;
    for(int i=0;i<4;i++){
        out[3*i]=i*32+(a0[i]*(n-h)+a1[i]*h)/n;
        out[3*i+1]=(i<2?160:112)+(lo[i]*(n-h)+hi[i]*h)/n;
        out[3*i+2]=(40*(n-h)+255*h)/n;
    }
}
static void test_math(void) {
    init();int count=0;
    for(unsigned n=0;n<=512;n++)for(unsigned h=0;h<=n+1;h++) {
        u8 got[12],want[12];v.mx_mu.associated=n;v.mx_mu.he=h;
        reference(n,h,want);ath11k_mx5300_mu_values(&v.mx_mu,got);
        assert(!memcmp(got,want,12));count++;
    }
    printf("PASS %d independent population/AC combinations including empty, invalid, all HE and all legacy\n",count);
}
static void check_packet(int type,int expected) {
    packet(type);
    if(expected) {
        snapshot[qpos]|=v.mx_mu.count;
        memcpy(snapshot+qpos+1,v.mx_mu.ac,12);
    }
    ath11k_mx5300_mu_response(&v,&pkt);
    assert(!memcmp(buf,snapshot,sizeof(buf)));
}
static void test_edges(void) {
    init();
    struct ieee80211_sta dev[4]={0};
    dev[0].deflink.he_cap.has_he=dev[2].deflink.he_cap.has_he=true;
    assert(!ath11k_mac_setup_bcn_tmpl_mbssid(&v,&v) && v.mx_mu.valid && !v.mx_mu.count);
    assert(beacons==1&&freed==1&&!memcmp(last,snapshot,sizeof(last)));
    event(&v,&dev[0],2,3,-EIO);assert(!v.mx_mu.associated);
    event(&v,&dev[0],2,3,0);event(&v,&dev[0],2,3,0);
    event(&v,&dev[0],3,4,0);event(&v,&dev[0],4,3,0);
    assert(v.mx_mu.associated==1&&v.mx_mu.he==1&&beacons==1);
    event(&v,&dev[1],2,3,0);
    assert(v.mx_mu.count==1 && beacons==2 && v.mx_mu.ac[0]==5&&v.mx_mu.ac[1]==0xa6&&v.mx_mu.ac[2]==147);
    event(&v,&dev[2],2,3,0);
    assert(v.mx_mu.count==2 && beacons==3 && v.mx_mu.ac[0]==6&&v.mx_mu.ac[1]==0xa7&&v.mx_mu.ac[2]==183);
    assert(!memcmp(last+qpos+1,v.mx_mu.ac,12) && last[qpos]==0xb2);
    check_packet(0x10,1);check_packet(0x30,1);check_packet(0x50,1);
    check_packet(0x80,0);check_packet(0xd0,0);check_packet(0x08,0);
    fail_beacon=1;event(&v,&dev[3],2,3,0);
    assert(beacons==4&&v.mx_mu.associated==4&&v.mx_mu.count==2&&v.mx_mu.ac[2]==183);
    check_packet(0x50,1);fail_beacon=0;
    mode=1;assert(ath11k_mac_setup_bcn_tmpl_mbssid(&v,&v)==-EPERM&&v.mx_mu.count==2);
    mode=3;assert(ath11k_mac_setup_bcn_tmpl_mbssid(&v,&v)==-EINVAL&&v.mx_mu.count==2);
    mode=0;assert(!ath11k_mac_setup_bcn_tmpl_mbssid(&v,&v)&&v.mx_mu.count==3&&v.mx_mu.ac[2]==147);
    vif.bss_conf.csa_active=true;
    event(&v,&dev[3],3,2,-EIO);event(&v,&dev[3],3,2,0);
    assert(beacons==5&&v.mx_mu.associated==3);vif.bss_conf.csa_active=false;
    dev[0].deflink.he_cap.has_he=false;event(&v,&dev[0],3,2,0);
    assert(v.mx_mu.he==1&&v.mx_mu.associated==2&&beacons==5);
    event(&v,&dev[1],3,2,0);assert(beacons==6&&!memcmp(v.mx_mu.ac,baseac,12));
    event(&v,&dev[2],3,2,0);assert(!v.mx_mu.associated&&!v.mx_mu.he&&beacons==6);
    for(unsigned i=0;i<100;i++) {
        u8 count=v.mx_mu.count;event(&v,&dev[1],2,3,0);
        assert(v.mx_mu.count==(count+1)%15&&v.mx_mu.ac[2]==40);
        event(&v,&dev[1],3,2,0);assert(v.mx_mu.count==(count+2)%15&&v.mx_mu.ac[2]==255);
    }
    mode=2;assert(!ath11k_mac_setup_bcn_tmpl_mbssid(&v,&v)&&!v.mx_mu.valid);
    assert(last[qpos+1]==9);check_packet(0x50,0);
    puts("PASS 2/3 HE live composition model, transitions, transmit generations, native override and failure edges");
}
static void test_packets(void) {
    init();v.mx_mu.associated=3;v.mx_mu.he=2;
    assert(!ath11k_mac_setup_bcn_tmpl_mbssid(&v,&v)&&v.mx_mu.valid);
    unsigned n=0;
    for(int i=0;i<47;i++) {
        packet(0x10);
        switch(i){
        case 0:pkt.shared=true;break;case 1:pkt.cloned=true;break;case 2:pkt.nonlinear=true;break;
        case 3:pkt.flags=1;break;case 4:pkt.flags=2;break;case 5:buf[1]=64;break;case 6:buf[1]=4;break;
        case 7:buf[1]=128;break;case 8:buf[22]=1;break;case 9:buf[10]++;break;case 10:buf[16]++;break;
        case 11:buf[26]=1;break;case 12:buf[qpos-2]=13;break;case 13:buf[qpos-1]=35;break;
        case 14:buf[pkt.len++]=0;break;case 15:buf[pkt.len-2]=255;break;
        case 16:memcpy(buf+pkt.len,buf+qpos-3,16);pkt.len+=16;break;
        case 17:memcpy(buf+pkt.len,wmm,sizeof(wmm));pkt.len+=sizeof(wmm);break;
        case 18:case 19:case 20:case 21:case 22:
            buf[pkt.len++]=(u8[]){76,140,55,71,242}[i-18];buf[pkt.len++]=0;break;
        case 23:case 24:case 25:
            buf[pkt.len++]=255;buf[pkt.len++]=1;buf[pkt.len++]=(u8[]){3,4,55}[i-23];break;
        case 26:buf[1]=1;break;case 27:buf[1]=2;break;
        default: if(i<40)buf[qpos+1+i-28]^=1;else buf[44+i-40]^=1;break;
        }
        memcpy(snapshot,buf,sizeof(buf));ath11k_mx5300_mu_response(&v,&pkt);
        assert(!memcmp(buf,snapshot,sizeof(buf)));n++;
    }
    packet(0x80);
    const size_t len=pkt.len;
    u32 seed=216960;
    for(unsigned i=0;i<40000;i++){
        seed=seed*1664525+1013904223;
        size_t size=seed%(len+1);
        u8 *d=malloc(size?size:1);assert(d);
        memcpy(d,buf,size);if(size && (i&1))d[(seed>>16)%size]^=(seed>>24)|1;
        struct sk_buff exact={.data=d,.len=size};
        u8 *mu=ath11k_mx5300_mu_beacon(&v,&exact);
        if(mu)assert(mu>=d+36 && mu+13<=d+size && !memcmp(mu+1,v.mx_mu.ac,12));
        free(d);
    }
    printf("PASS %u immutable frame cases, 40000 bounded synthetic IE/length variations\n",n);
}

int main(void) {
    test_modes();test_math();test_edges();test_packets();return 0;
}
