/* SPDX-License-Identifier: GPL-2.0-only
 * Only known names and decimal numbers cross rpcd. No raw debugfs text,
 * arbitrary JSON keys, flow tuples, memory addresses or wifili_start reads.
 */
struct mx_row {
    const char *schema;
    unsigned neg;
    U64 v[20];
};

/* @ marks a positional ID, ! permits a signed result code. A truncated,
 * unknown or duplicate row cannot turn into a zero-valued observation. */
static bool mx_parse(const char *p, const char *schema, struct mx_row *out)
{
    const char *k=schema;
    struct mx_row row={.schema=schema};
    for (unsigned i=0; *k; ++i) {
        if (i>=sizeof(row.v)/sizeof(row.v[0])) return false;
        bool positional=*k=='@', rc=*k=='!';
        if (rc || positional) k++;
        size_t n=strcspn(k," ");
        if (!positional) {
            if (strncmp(p,k,n) || p[n]!=' ') return false;
            p+=n+1;
        }
        if (rc && *p=='-') { p++; row.neg|=1U<<i; }
        if (*p<'0' || *p>'9') return false;
        errno=0;
        char *end;
        row.v[i]=strtoull(p,&end,10);
        if (errno || (rc && row.v[i]>2147483648ULL)) return false;
        k+=n;
        if (*k) {
            if (*end!=' ') return false;
            k++;
            p=end+1;
        } else if (*end!='\n' || end[1]) return false;
    }
    *out=row;
    return true;
}
static void mx_fields(const struct mx_row *row)
{
    const char *key=row->schema;
    for (unsigned i=0;key && *key;i++) {
        if (*key=='@' || *key=='!') key++;
        int len=(int)strcspn(key," ");
        printf("%s\"%.*s\":%s%llu",i?",":"",len,key,
               (row->neg & (1U<<i))?"-":"",row->v[i]);
        key+=len;
        if (*key) key++;
    }
}
static void mx_object(const char *name,const struct mx_row *row)
{
    if (!row->schema) return;
    printf(",\"%s\":{",name);
    mx_fields(row);
    putchar('}');
}
static void mx_array(const char *name,const struct mx_row *row,unsigned count)
{
    printf(",\"%s\":[",name);
    for (unsigned i=0;i<count;i++) {
        printf("%s{",i?",":"");
        mx_fields(row+i);
        putchar('}');
    }
    putchar(']');
}

static void mx_resources(const char *dir)
{
    static const struct { const char *tag,*key,*spec; unsigned max; } formats[]={
        {"mx_profile","config","revision target active fallback tx main additional ext_start wifi radio_ack band2 detected !queue_rc !start_rc blocked",1},
        {"mx_budget","budget","high low read_high read_low pbuf_bytes acked !pbuf_rc !prepare_rc !set_rc !get_rc avail_kib min_kib",1},
        {"mx_status","status","room oversize short",1},
        {"p0_core","core","format epoch running supported ms",1},
        {"p0_boot","boot","pages allocated acked !rc",1},
        {"p0_refill","refill","sos empty added ceiling ring skb dma slot budget",1},
        {"p0_n2h","n2h","seen valid bad shape values version response body wire last_valid",1},
        {"p0_payload","payload","ms gap_max total free min fail queue_drop retries rx_drop",1},
        {"mx_fc","ranges","radio fc0 fc1 fc2 fc3",2},
        {"p0_rule","rules","ip bridge initial recovered again other missing ms sample",4},
        {"p0_at_rule","atRule","ip bridge sample age_ms free total fail",4},
        {"p0_vdev","vdevs","ifn generation reports ms gap_max short rx_bytes tx_bytes rcvd enqueue enq_fail desc_fail hw_full dropped dma_fail exception tso segments check_fail",32}
    };
    enum { ROWS=sizeof(formats)/sizeof(formats[0]) };
    struct mx_row rows[64];
    unsigned count[ROWS]={0},baseIndex[ROWS],start=0;
    for (unsigned i=0;i<ROWS;i++) {
        baseIndex[i]=start;
        start+=formats[i].max;
    }
    if (start>sizeof(rows)/sizeof(rows[0])) return;
    FILE *f=openat_ro(dir,"pressure");
    if (!f) return;
    char line[768];
    bool ok=true;
    unsigned lines=0;
    while (ok && fgets(line,sizeof(line),f)) {
        if (++lines>96 || !strchr(line,'\n')) { ok=false; break; }
        char *p=strchr(line,' ');
        if (!p) continue;
        *p++=0;
        for (unsigned i=0; i<ROWS; ++i) {
            if (strcmp(line,formats[i].tag)) continue;
            struct mx_row *first=rows+baseIndex[i];
            unsigned n=count[i];
            if (n>=formats[i].max || !mx_parse(p,formats[i].spec,first+n)) {ok=false;break;}
            if (n && formats[i].max>1)
                for (unsigned j=0; j<n; j++)
                    if (first[j].v[0]==first[n].v[0] &&
                        (formats[i].max!=4 || first[j].v[1]==first[n].v[1])) ok=false;
            count[i]++;
            break;
        }
    }
    if (ferror(f)) ok=false;
    fclose(f);
    if (!ok || !count[0] || rows[0].v[0]!=216960) return;
    printf(",\"profile\":{");
    mx_fields(&rows[0]);
    for (unsigned i=1; i<ROWS; ++i) {
        if (!count[i]) continue;
        const struct mx_row *first=rows+baseIndex[i];
        if (formats[i].max==1) mx_object(formats[i].key,first);
        else mx_array(formats[i].key,first,count[i]);
    }
    f=fopen(ROOT "/proc/meminfo","r");
    if (f) {
        unsigned long long kib;
        while (fgets(line,sizeof line,f))
            if (sscanf(line,"MemAvailable: %llu kB",&kib)==1) {
                printf(",\"availableKiB\":%llu",kib);
                break;
            }
        fclose(f);
    }
    putchar('}');
}
