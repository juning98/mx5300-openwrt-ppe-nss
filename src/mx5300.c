/* SPDX-License-Identifier: GPL-2.0-only
 * Read-only rpcd exec plugin. No user-supplied paths or shell commands.
 * Source formats: qca_ppe_flow.c, nss_{core,flow,bridge,wifili}.c at 618dace8.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <glob.h>
#include <limits.h>
#include <ctype.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <sys/wait.h>
#ifndef ROOT
#define ROOT ""
#endif
#include "ct.h"
#define DBG ROOT "/sys/kernel/debug/"
typedef unsigned long long U64;

static const char *base(const char *s)
{
    const char *p = strrchr(s, '/');
    return p ? p+1 : s;
}

static bool safe(const char *s)
{
    return *s && strspn(s,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.:") == strlen(s);
}

static FILE *openat_ro(const char *dir, const char *file)
{
    char path[PATH_MAX];
    if (!dir || snprintf(path,sizeof(path),"%s/%s",dir,file) >= (int)sizeof(path))
        return NULL;
    return fopen(path,"r");
}

static int flag(const char *dir, const char *file)
{
    FILE *f = openat_ro(dir,file);
    if (!f) return -1;
    int ch = getc(f);
    fclose(f);
    if (ch == '1' || ch == 'Y') return 1;
    if (ch == '0' || ch == 'N') return 0;
    return -1;
}

/* Arguments are constants. Only list, never create or clear an nft object. */
static FILE *nft_list(pid_t *child)
{
    int fd[2];
    if (pipe(fd)) return NULL;
    pid_t pid=fork();
    if (!pid) {
        close(fd[0]);
        if (dup2(fd[1],STDOUT_FILENO)<0) _exit(1);
        close(fd[1]);
        int nullfd=open("/dev/null",O_WRONLY);
        if (nullfd>=0) dup2(nullfd,STDERR_FILENO);
        alarm(2);
        execl("/usr/sbin/nft","nft","-t","list","table","inet","fw4",(char *)NULL);
        _exit(1);
    }
    close(fd[1]);
    if (pid<0) { close(fd[0]); return NULL; }
    *child=pid;
    FILE *f=fdopen(fd[0],"r");
    if (!f) { close(fd[0]); waitpid(pid,NULL,0); }
    return f;
}

static bool nft_done(FILE *f,pid_t pid)
{
    int status;
    bool ok=!ferror(f);
    if (fclose(f)) ok=false;
    return waitpid(pid,&status,0)==pid && ok && WIFEXITED(status) && !WEXITSTATUS(status);
}

/* Read the live fw4 table. Flags describe intent, not actual hardware hits. */
static const char *flowtable(void)
{
    pid_t pid;
    FILE *f=nft_list(&pid);
    if (!f) return "unknown";
    char line[1024];
    bool inside=false,found=false,hw=false;
    while (fgets(line,sizeof(line),f)) {
        char *s=line+strspn(line," \t");
        if (!strncmp(s,"flowtable ft {",14)) inside=found=true;
        if (inside && !strncmp(s,"flags offload",13)) hw=true;
        if (inside && *s=='}') inside=false;
    }
    if (!nft_done(f,pid)) return "unknown";
    return hw?"hardware":found?"software":"off";
}

static void cpus(void)
{
    char line[512], sep = ' ';
    FILE *f = fopen(ROOT "/proc/stat","r");
    printf("\"cpu\":[");
    while (f && fgets(line,sizeof(line),f)) {
        U64 u,n,s,idle,wait,irq,soft,steal;
        unsigned i;
        if (sscanf(line,"cpu%u %llu %llu %llu %llu %llu %llu %llu %llu",
                   &i,&u,&n,&s,&idle,&wait,&irq,&soft,&steal) != 9 ||
            !isdigit((unsigned char)line[3])) continue;
        printf("%c[%u,%llu,%llu]",sep,i,u+n+s+idle+wait+irq+soft+steal,idle+wait);
        sep = ',';
    }
    if (f) fclose(f);
    printf("]");
}

#include "wan_stats.h"

static void netdevs(void)
{
    glob_t paths = {0};
    glob(ROOT "/sys/class/net/*",0,NULL,&paths);
    char sep = ' ';
    printf(",\"ports\":[");
    for (size_t i=0; i<paths.gl_pathc; ++i) {
        const char *dir=paths.gl_pathv[i], *name=base(dir);
        char path[PATH_MAX], link[PATH_MAX], driver[48]="", phy[32]="";
        if (!safe(name)) continue;
        if (snprintf(path,sizeof(path),"%s/phy80211",dir) >= (int)sizeof(path)) continue;
        ssize_t len=readlink(path,link,sizeof(link)-1);
        if (len>0) {
            link[len]=0;
            if (!safe(base(link)) || strlen(base(link)) >= sizeof(phy)) continue;
            strcpy(phy,base(link));
            snprintf(path,sizeof(path),ROOT "/sys/class/ieee80211/%s/device/driver",phy);
            len=readlink(path,link,sizeof(link)-1);
            if (len>0) {
                link[len]=0;
                if (safe(base(link)) && strlen(base(link)) < sizeof(driver))
                    strcpy(driver,base(link));
            }
        } else if (strcmp(name,"wan") && strcmp(name,"br-lan") &&
                   !(strlen(name)==4 && !strncmp(name,"lan",3))) continue;
        printf("%c{\"name\":\"%s\",\"phy\":\"%s\",\"driver\":\"%s\"",sep,name,phy,driver);
        sep=',';
        bool wan=!strcmp(name,"wan");
        if (wan) wan_snapshot(dir);
        const char *keys[]={"rx_bytes","tx_bytes","rx_errors","tx_errors","rx_dropped","tx_dropped",NULL};
        for (int j=0;keys[j];j++) {
            if (wan && !strcmp(keys[j],"rx_dropped")) continue;
            snprintf(path,sizeof(path),"statistics/%s",keys[j]);
            FILE *f=openat_ro(dir,path);
            U64 v;
            if (f && fscanf(f,"%llu",&v)==1) printf(",\"%s\":%llu",keys[j],v);
            if (f) fclose(f);
        }
        printf("}");
    }
    printf("]");
    globfree(&paths);
}

static void ppe_status(const char *dir)
{
    char line[256], key[64], sep=' ';
    FILE *f=openat_ro(dir,"offload");
    U64 v;
    printf(",\"ppe\":{");
    while (f && fgets(line,sizeof(line),f)) {
        if (sscanf(line,"%63s %llu",key,&v)==2 && safe(key)) {
            printf("%c\"%s\":%llu",sep,key,v);
            sep=',';
        }
    }
    if (f) fclose(f);
    sep=wan_bm(dir,sep);
    /* MX5300 DTS: DSA port 5 is WAN. This is a raw u32, not the
     * accumulated rtnl_link_stats64 value. Stop before the VSI table. */
    f=openat_ro(dir,"ingress");
    unsigned port,prx,parsed;
    if (f && fgets(line,sizeof(line),f) &&
        !strcmp(line,"port prx_drops parsed_packets parsed_bytes\n")) {
        while (fgets(line,sizeof(line),f) &&
               sscanf(line,"%u %u %u %llu",&port,&prx,&parsed,&v)==4) {
            if (port==5) {
                printf("%c\"wanPrxDrops\":%u",sep,prx);
                break;
            }
        }
    }
    if (f) fclose(f);
    printf("}");
}

static void ppe_table(const char *dir)
{
    FILE *f=openat_ro(dir,"flows");
    unsigned index, v4=0, v6=0, matched=0;
    U64 packets=0,bytes=0,p,b;
    char line[256], family[10];
    bool ok=f && fgets(line,sizeof(line),f) && strstr(line,"index type proto") &&
        strstr(line,"packets bytes");
    while (ok && fgets(line,sizeof(line),f)) {
        if (sscanf(line,"%u %9s %*u %*u %*u %*u %*u %llu %llu",
                   &index,family,&p,&b)!=4 || index>=4096) { ok=false; break; }
        if (!strcmp(family,"ipv4")) v4++;
        else if (!strcmp(family,"ipv6")) v6++;
        else { ok=false; break; }
        packets+=p; bytes+=b;
        if (p) matched++;
    }
    if (f) { if (ferror(f)) ok=false; fclose(f); }
    if (!ok || v4+2*v6>4096) { puts("{\"table\":null}"); return; }
    printf("{\"table\":{\"v4\":%u,\"v6\":%u,\"slots\":%u,\"capacity\":4096,"
           "\"hits\":%u,\"packets\":%llu,\"bytes\":%llu}}\n",
           v4,v6,v4+2*v6,matched,packets,bytes);
}

#include "wifi_stats.h"
#include "nss_health.h"

/* NSS core directories expose the same global flow and Wi-Fi counters.
 * Read once. Some debugfs files such as wifili_start have side effects! */
static void nss_status(void)
{
    glob_t paths={0};
    glob(DBG "*.nss",0,NULL,&paths);
    const char *dir=NULL;
    int running=0;
    printf(",\"cores\":[");
    for (size_t i=0;i<paths.gl_pathc;i++) {
        int boot=flag(paths.gl_pathv[i],"boot");
        if (!dir || boot==1) dir=paths.gl_pathv[i];
        running+=boot==1;
        printf("%s%d",i?",":"",boot);
    }
    printf("],\"pending\":%s,\"ath11k\":%d,\"nss\":{\"running\":%d",
           access(ROOT "/etc/nss-wifi.pending",F_OK) ? "false":"true",
           flag(ROOT "/sys/module/ath11k/parameters","nss_offload"),running);
    char line[2048];
    unsigned a,b,c,d,e,g,h,k,v4=0,v6=0,bridged=0,recent_fw=0,recent_four=0;
    bool alloc_seen=false;
    U64 rx=0,tx=0,fr,ft,rr,rt;
    FILE *f=openat_ro(dir,"flows");
    bool have=false;
    while (f && fgets(line,sizeof(line),f)) {
        if (sscanf(line,"bound %u pushed %u",&a,&b)==2) {
            printf(",\"bound\":%u,\"pushed\":%u",a,b);
            have=true;
        }
        if (sscanf(line,"bridged on %u pushed %u entries %u learn %u ready %u active %u",
                   &a,&b,&c,&d,&e,&g)==6)
            printf(",\"bridgeActive\":%u,\"bridgePushed\":%u",g,b);
        if (!strncmp(line,"rejected ",9) || !strncmp(line,"bridged rejected ",17)) {
            const char *fw=strstr(line," firmware ");
            if (fw && sscanf(fw," firmware %u",&a)==1)
                printf(",\"%s\":%u",line[0]=='b'?"bridgeFirmwareReject":"flowFirmwareReject",a);
        }
        if (!strncmp(line,"reject firmware dir ",20)) {
            const char *detail=strstr(line," detail ");
            if (detail && sscanf(detail," detail %u",&a)==1) {
                recent_fw++;
                recent_four+=a==4;
            }
        }
        if (!alloc_seen &&
            sscanf(line,"create_alloc route %u bridge %u retried %u recovered %u enabled %u",
                   &a,&b,&c,&d,&e)==5 && e<=1) {
            printf(",\"createAlloc\":{\"route\":%u,\"bridge\":%u,\"retried\":%u,"
                   "\"recovered\":%u,\"enabled\":%s}",a,b,c,d,e?"true":"false");
            alloc_seen=true;
        }
        if (sscanf(line,"node ipv%u rx %u tx %u drop %u/%u/%u/%u",&a,&b,&c,&d,&e,&g,&h)==7 &&
            (a==4 || a==6)) {
            U64 exc=0;
            const char *pos=strstr(line,"exceptions");
            while (pos && (pos=strchr(pos,':'))) {
                if (sscanf(++pos,"%u",&k)==1) exc+=k;
            }
            printf(",\"node%u\":{\"rx\":%u,\"tx\":%u,\"drop\":%llu,\"exceptions\":%llu}",
                   a,b,c,(U64)d+e+g+h,exc);
        }
        char *p=strstr(line," fw flow rx ");
        if (sscanf(line,"proto %u v%u",&a,&b)!=2 || !strstr(line," installed 1 ")) continue;
        if (strstr(line," bridged ")) bridged++;
        else if (b==4) v4++;
        else if (b==6) v6++;
        if (p && sscanf(p," fw flow rx %llu tx %llu return rx %llu tx %llu",&fr,&ft,&rr,&rt)==4) {
            rx+=fr+rr; tx+=ft+rt;
        }
    }
    if (f && !ferror(f) && have)
        printf(",\"v4\":%u,\"v6\":%u,\"bridged\":%u,\"rx\":%llu,\"tx\":%llu",
               v4,v6,bridged,rx,tx);
    if (f && !ferror(f) && have)
        printf(",\"recentFirmware\":%u,\"recentDetail4\":%u",recent_fw,recent_four);
    if (f) fclose(f);
    nss_health(dir);
    wifi_stats(dir);
    printf("}");
    globfree(&paths);
}

int main(int argc, char **argv)
{
    if (argc==2 && !strcmp(argv[1],"list")) {
        puts("{\"status\":{},\"table\":{}}");
        return 0;
    }
    if (argc!=3 || strcmp(argv[1],"call") ||
        (strcmp(argv[2],"table") && strcmp(argv[2],"status"))) return 1;
    alarm(8);
    glob_t entries={0};
    glob(DBG "*/offload",0,NULL,&entries);
    char *dir=NULL;
    for (size_t i=0;i<entries.gl_pathc;i++) {
        char *s=entries.gl_pathv[i];
        *strrchr(s,'/')=0;
        FILE *f=openat_ro(s,"drop_code");
        if (f) { fclose(f); dir=s; break; }
    }
    if (!strcmp(argv[2],"table")) ppe_table(dir);
    else {
        const char *ft=flowtable();
        printf("{\"monitorVersion\":3,\"fw4\":\"%s\",",ft);
        struct timespec ts;
        if (!clock_gettime(CLOCK_BOOTTIME,&ts))
            printf("\"sampleMs\":%llu,",(U64)ts.tv_sec*1000 + ts.tv_nsec/1000000);
        cpus();
        netdevs();
        ppe_status(dir);
        nss_status();
        ct_print();
        puts("}");
    }
    globfree(&entries);
    return 0;
}
