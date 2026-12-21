/* SPDX-License-Identifier: GPL-2.0-only */
#include "nss_resources.h"

/* The original monitor read tx_pool immediately after the first line.
 * Accept the additional 12.5 records while retaining the original ABI. */
static void nss_health(const char *dir)
{
    int push=flag(ROOT "/sys/module/nss_wifi_drv/parameters","stats_push");
    if (push>=0) printf(",\"statsPush\":%s",push?"true":"false");
    mx_resources(dir);
    FILE *f=openat_ro(dir,"wifili_health");
    if (!f) return;
    struct mx_row header,soc={0},post={0},pools[4],totals[4];
    unsigned nt=0,np=0,nlines=0;
    char line[512];
    bool ok=fgets(line,sizeof(line),f) && !strncmp(line,"stats ",6) &&
            mx_parse(line+6,"if requested !rc response error seen short last_len",&header) &&
            header.v[0]==203 && header.v[1]<=1;
    while (ok && fgets(line,sizeof(line),f)) {
        char *p=strchr(line,' ');
        if (++nlines>24 || !p || !strchr(line,'\n')) { ok=false; break; }
        *p++=0;
        if (!strcmp(line,"mx_soc"))
            ok=!soc.schema && mx_parse(p,"generation valid full bad last_ms gap_max_ms",&soc);
        else if (!strcmp(line,"mx_post"))
            ok=!post.schema && mx_parse(p,"attempted !rc size low high",&post);
        else if (!strcmp(line,"mx_pool")) {
            ok=nt<4 && mx_parse(p,"@id peak fail limit ext_peak ext_fail",&totals[nt]) && totals[nt].v[0]==nt;
            if (ok) nt++;
        } else if (!strcmp(line,"tx_pool")) {
            ok=np<4 && mx_parse(p,"@id used fail limit_drop ext_used ext_fail",&pools[np]) && pools[np].v[0]==np;
            if (ok) np++;
        }
    }
    if (ferror(f)) ok=false;
    fclose(f);
    if (!ok) return;
    const U64 *v=header.v;
    printf(",\"internalStats\":{\"requested\":%s,\"rc\":%s%llu,\"response\":%llu,"
           "\"error\":%llu,\"seen\":%llu,\"short\":%llu,\"lastLen\":%llu,\"txPools\":[",
           v[1]?"true":"false",(header.neg & 4U)?"-":"",v[2],v[3],v[4],v[5],v[6],v[7]);
    for (unsigned i=0;i<np;i++) {
        const U64 *t=pools[i].v;
        printf("%s{\"id\":%llu,\"used\":%llu,\"fail\":%llu,\"limitDrop\":%llu,"
               "\"extUsed\":%llu,\"extFail\":%llu}",i?",":"",t[0],t[1],t[2],t[3],t[4],t[5]);
    }
    printf("]");
    mx_object("soc",&soc);
    mx_object("post",&post);
    if (nt==4) mx_array("totals",totals,nt);
    printf("}");
}
