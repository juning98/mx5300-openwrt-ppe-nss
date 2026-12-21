/* SPDX-License-Identifier: GPL-2.0-only
 * MX5300: read the same WAN MAC counters as ethtool -S wan.  No raw socket,
 * packet listener, write ioctl, or cached stats index.  Ignore other labels.
 */
#include <net/if.h>
#include <sys/ioctl.h>
#include <linux/sockios.h>
#include <linux/ethtool.h>

struct wan_mac {
    U64 broadcast, short_frames, errors;
};

static bool wan_extract(const struct ethtool_gstrings *names,
                        const struct ethtool_stats *values, struct wan_mac *out)
{
    static const char *const fields[] = {
        "rx_broadcast", "rx_64byte", "rx_fcs_error", "rx_align_error", "rx_runt",
        "rx_fragment", "rx_jumbo_fcs_error", "rx_jumbo_align_error", "rx_too_long"
    };
    if (!names->len || names->len > 1024 || names->len != values->n_stats) return false;
    unsigned have = 0;
    struct wan_mac mac = {0};
    for (unsigned i=0; i<names->len; i++) {
        const char *key=(const char *)names->data + ETH_GSTRING_LEN*i;
        for (unsigned j=0; j<sizeof(fields)/sizeof(*fields); j++) {
            if (strncmp(key, fields[j], ETH_GSTRING_LEN)) continue;
            if (have & (1u<<j)) return false;
            have |= 1u<<j;
            if (!j) mac.broadcast=values->data[i];
            else if (j==1) mac.short_frames=values->data[i];
            else mac.errors+=values->data[i];
            break;
        }
    }
    if (have != (1u<<(sizeof(fields)/sizeof(*fields)))-1) return false;
    *out=mac;
    return true;
}

static bool wan_read_mac(struct wan_mac *out)
{
    struct ifreq ifr={.ifr_name="wan"};
    struct ethtool_drvinfo info={.cmd=ETHTOOL_GDRVINFO};
    struct ethtool_gstrings *names=NULL;
    struct ethtool_stats *values=NULL;
    bool ok=false;
    int fd=socket(AF_INET, SOCK_DGRAM|SOCK_CLOEXEC, 0);
    if (fd<0) return false;
    ifr.ifr_data=(void *)&info;
    if (ioctl(fd,SIOCETHTOOL,&ifr) || !info.n_stats || info.n_stats>1024) goto done;
    names=calloc(1,sizeof(*names)+info.n_stats*ETH_GSTRING_LEN);
    values=calloc(1,sizeof(*values)+info.n_stats*sizeof(values->data[0]));
    if (!names || !values) goto done;
    names->cmd=ETHTOOL_GSTRINGS;
    names->string_set=ETH_SS_STATS;
    names->len=info.n_stats;
    ifr.ifr_data=(void *)names;
    if (ioctl(fd,SIOCETHTOOL,&ifr) || names->len!=info.n_stats) goto done;
    values->cmd=ETHTOOL_GSTATS;
    values->n_stats=info.n_stats;
    ifr.ifr_data=(void *)values;
    if (!ioctl(fd,SIOCETHTOOL,&ifr) && values->n_stats==info.n_stats)
        ok=wan_extract(names,values,out);
done:
    free(values);
    free(names);
    close(fd);
    return ok;
}

static void wan_snapshot(const char *dir)
{
    U64 before,after;
    struct wan_mac m;
    FILE *f=openat_ro(dir,"statistics/rx_dropped");
    bool have=f && fscanf(f,"%llu",&before)==1;
    if (f) fclose(f);
    bool mac=wan_read_mac(&m);
    f=openat_ro(dir,"statistics/rx_dropped");
    if (f && fscanf(f,"%llu",&after)==1) {
        printf(",\"rx_dropped\":%llu",after);
        if (have) printf(",\"rx_dropped_pre\":%llu",before);
    }
    if (f) fclose(f);
    if (mac) printf(",\"rx_broadcast\":%llu,\"rx_64byte\":%llu,\"rx_mac_errors\":%llu",
                    m.broadcast,m.short_frames,m.errors);
}

/* The BM and ingress files are independent tables. Stop before the groups. */
static char wan_bm(const char *dir,char sep)
{
    FILE *f=openat_ro(dir,"bm");
    char line[256],extra;
    unsigned port;
    U64 used,react,drops,bytes,fc,fcbytes;
    if (f && fgets(line,sizeof(line),f) &&
        !strcmp(line,"port used react drop_packets drop_bytes fc_packets fc_bytes\n")) {
        while (fgets(line,sizeof(line),f) && strchr(line,'\n') &&
               sscanf(line,"%u %llu %llu %llu %llu %llu %llu %c",
                      &port,&used,&react,&drops,&bytes,&fc,&fcbytes,&extra)==7) {
            if (port==5) {
                printf("%c\"wanBmDrops\":%llu,\"wanBmFcDrops\":%llu",sep,drops,fc);
                sep=',';
                break;
            }
        }
    }
    if (f) fclose(f);
    return sep;
}
