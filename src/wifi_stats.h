/* SPDX-License-Identifier: GPL-2.0-only
 * nss_wifili.c (618dace8): the SoC and VDEV reports are independent.
 * The driver already accumulated VDEV deltas. Never add successive reads.
 */
struct wifi_slot {
    unsigned id, reports, rcvd, enqueue, fail, ring, desc, dropped;
};

static bool wifi_field(const char **p, const char *label, unsigned *out)
{
    size_t n=strlen(label);
    if (strncmp(*p,label,n) || !isdigit((unsigned char)(*p)[n])) return false;
    char *end;
    errno=0;
    unsigned long v=strtoul(*p+n,&end,10);
    if (errno || v>UINT32_MAX) return false;
    *out=v;
    *p=end;
    return true;
}

static void wifi_stats(const char *dir)
{
    struct { unsigned id, reports, present; } soc[3]={0};
    struct wifi_slot slot[32]={0};
    unsigned ns=0,nv=0,radios=0;
    bool pending=false,split=false;
    U64 reports=0,vr=0,fail=0,ring=0,drops=0,enq_fail=0;
    char line[512];
    FILE *f=openat_ro(dir,"wifili_rx");
    if (!f) {
        const char *state=!dir || errno==ENOENT ? "missing" :
                          errno==EACCES || errno==EPERM ? "denied" : "io";
        printf(",\"wifiState\":\"%s\"",state);
        return;
    }
    const char *error=NULL;
    while (fgets(line,sizeof(line),f)) {
        const char *p=line+strspn(line," \t");
        if (!strchr(p,'\n')) { error="invalid"; break; }
        if (!strncmp(p,"wifili",6)) {
            if (nv || pending || ns>=3 ||
                !wifi_field(&p,"wifili ",&soc[ns].id) ||
                !wifi_field(&p," reports ",&soc[ns].reports) || strcmp(p,"\n")) {
                error="invalid"; break;
            }
            for (unsigned j=0;j<ns;j++)
                if (soc[j].id==soc[ns].id) error="invalid";
            reports+=soc[ns++].reports;
        } else if (!strncmp(p,"radio",5)) {
            unsigned id,replenished,unavailable;
            if (!ns || pending || nv || !wifi_field(&p,"radio",&id) || id>=3 ||
                !wifi_field(&p," replenished ",&replenished) ||
                !wifi_field(&p," hw_desc_unavailable ",&unavailable)) {
                error="invalid"; break;
            }
            if (replenished) soc[ns-1].present |= 1u<<id;
        } else if (!strncmp(p,"vdev",4)) {
            if (pending || nv>=32 || !wifi_field(&p,"vdev if ",&slot[nv].id) ||
                slot[nv].id>=228 || !wifi_field(&p," reports ",&slot[nv].reports) ||
                strcmp(p,"\n")) { error="invalid"; break; }
            /* The driver can reuse an earlier empty slot while a later
             * slot still holds the same if_num. Preserve both raw rows. */
            for (unsigned j=0;j<nv;j++)
                if (slot[j].id==slot[nv].id) split=true;
            pending=true;
        } else if (!strncmp(p,"tx ",3)) {
            if (!pending) { error="invalid"; break; }
            struct wifi_slot *v=&slot[nv];
            if (!wifi_field(&p,"tx rcvd ",&v->rcvd) ||
                !wifi_field(&p," enqueue ",&v->enqueue) ||
                !wifi_field(&p," fail ",&v->fail) ||
                !wifi_field(&p," hw_ring_full ",&v->ring) ||
                !wifi_field(&p," desc_fail ",&v->desc) ||
                !wifi_field(&p," dropped ",&v->dropped) || strcmp(p,"\n")) {
                error="invalid"; break;
            }
            vr+=v->reports; fail+=v->desc; ring+=v->ring;
            drops+=v->dropped; enq_fail+=v->fail;
            nv++;
            pending=false;
        } else if (strncmp(p,"rx ",3) && strncmp(p,"me ",3) &&
                   strncmp(p,"reo",3) && strncmp(p,"wbm",3) && *p!='\n') {
            error="invalid"; break;
        }
    }
    if (pending) error="invalid";
    if (ferror(f)) error="io";
    fclose(f);
    if (!error && !ns && !nv) error="empty";
    if (error) { printf(",\"wifiState\":\"%s\"",error); return; }
    printf(",\"wifiState\":\"ok\",\"socs\":[");
    for (unsigned i=0;i<ns;i++) {
        printf("%s{\"ifnum\":%u,\"reports\":%u}",i?",":"",soc[i].id,soc[i].reports);
        radios+=__builtin_popcount(soc[i].present);
    }
    printf("]");
    /* reports remains the original SoC-only field for old clients. */
    if (ns) printf(",\"reports\":%llu,\"socReports\":%llu,\"rxRadios\":%u",reports,reports,radios);
    printf(",\"splitVdev\":%s,\"vdevs\":[",split?"true":"false");
    for (unsigned i=0;i<nv;i++) {
        const struct wifi_slot *v=&slot[i];
        printf("%s{\"ifnum\":%u,\"reports\":%u,\"txRcvd\":%u,\"txEnqueue\":%u,"
               "\"txEnqueueFail\":%u,\"ringFull\":%u,\"descFail\":%u,\"dropped\":%u}",
               i?",":"",v->id,v->reports,v->rcvd,v->enqueue,v->fail,v->ring,v->desc,v->dropped);
    }
    printf("]");
    if (nv) printf(",\"vdevReports\":%llu,\"txEnqueueFail\":%llu,\"descFail\":%llu,"
                   "\"ringFull\":%llu,\"dropped\":%llu",vr,enq_fail,fail,ring,drops);
}
