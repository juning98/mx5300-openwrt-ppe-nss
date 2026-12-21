/* SPDX-License-Identifier: BSD-3-Clause-Clear */
/* Capture the actual HAL register writer's I/O without touching a device. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t u8;
typedef uint32_t u32;
#define BIT(n) (1u<<(n))
#define GENMASK(h,l) ((~0U<<(l)) & (~0U >> (31-(h))))
#define FIELD_PREP(mask,v) (((u32)(v) << __builtin_ctz(mask)) & (mask))
#define HAL_SEQ_WCSS_UMAC_TCL_REG 0x4000
#define ATH11K_HW_IPQ8074 12
#define ATH11K_FIRMWARE_MODE_NORMAL 3
#define HK "WLAN.HK.2.9.0.1-02146-QCAHKSWPL_SILICONZ-1"
struct ath11k_base {
    bool nss_offload;
    int hw_rev,fw_mode,nss_soc;
    struct {struct {const char *fw_build_id;} target;} qmi;
};
static bool board,ath11k_mx5300_oem_ap,ath11k_nss_host_tx;
static int logs;
static bool of_machine_is_compatible(const char *s){assert(!strcmp(s,"linksys,mx5300"));return board;}
#define ath11k_info(...) do { logs++; } while (0)
static u32 ath11k_hif_read32(struct ath11k_base *ab,u32 addr);
static void ath11k_hif_write32(struct ath11k_base *ab,u32 addr,u32 value);
#include "map.inc"
static u32 ctrl,ctl_writes,reads,words[48*6],nwords;
static u32 ath11k_hif_read32(struct ath11k_base *ab,u32 addr)
{
    assert(addr==0x4014);reads++;
    return ctrl;
}
static void ath11k_hif_write32(struct ath11k_base *ab,u32 addr,u32 value)
{
    if(addr==0x4014){
        assert(((ctl_writes%2)==0)==!!(value&BIT(17)));
        assert((value&~BIT(17))==0x52000042);
        ctrl=value;ctl_writes++;
    }else{
        assert(ctrl&BIT(17));assert(nwords<48*6 && addr==0x402c+4*nwords);
        words[nwords++]=value;
    }
}
static unsigned int tid(unsigned id,unsigned dscp)
{
    u8 *bytes=(u8 *)&words[id*6];
    unsigned off=dscp*3;
    unsigned v=bytes[off/8];
    if((off%8)>5)v|=(unsigned)bytes[off/8+1]<<8;
    return (v>>(off%8))&7;
}
static unsigned int rfc(unsigned v)
{
    switch(v){
    case 10: case 12: case 14: case 16: return 0;
    case 18: case 20: case 22: return 3;
    case 24: case 26: case 28: case 30: return 4;
    case 44: case 46: return 6;
    case 48: return 7;
    default: return v>>3;
    }
}
int main(void)
{
    static const char *ids[]={HK,"QC_IMAGE_VERSION_STRING=" HK,"",HK ".extra","WLAN.HK.2.8"};
    int tests=0;
    for(int i=0;i<128;i++)for(unsigned k=0;k<5;k++){
        struct ath11k_base ab={.nss_offload=!!(i&1),.hw_rev=(i&2)?12:33,
            .fw_mode=(i&4)?3:1,.nss_soc=(i&8)?0:-1,.qmi.target.fw_build_id=ids[k]};
        board=i&16;ath11k_mx5300_oem_ap=i&32;ath11k_nss_host_tx=i&64;
        bool eligible=(i&119)==55;
        assert(ath11k_mx5300_soc(&ab)==(eligible && (i&8)));
        assert(ath11k_mx5300_tcl(&ab)==(eligible && k<2));
        ctrl=0x52000042;ctl_writes=reads=nwords=logs=0;
        memset(words,0xcc,sizeof(words));
        for(int j=0;j<48;j++)ath11k_hal_tx_set_dscp_tid_map(&ab,j);
        assert(nwords==288 && reads==96 && ctl_writes==96 && ctrl==0x52000042);
        assert(logs==0);
        for(unsigned j=0;j<48;j++){
            int diff=0;
            for(unsigned v=0;v<64;v++){
                bool simple=!ab.nss_offload || (eligible && k<2);
                assert(tid(j,v)==(simple?v>>3:rfc(v)));
                diff+=rfc(v)!=(v>>3);tests++;
            }
            assert(diff==14);
        }
    }
    printf("PASS TCL mocked I/O, 640 configurations x 48 tables x 64 DSCP, %d decoded TIDs, gates and control bits OK\n",tests);
    return 0;
}
