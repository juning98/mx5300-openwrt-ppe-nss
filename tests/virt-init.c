/* SPDX-License-Identifier: GPL-2.0-only */
/* Only for PID 1 in a diskless ARM64 virt guest with no NIC or NSS devices. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <unistd.h>

#define PARAM "/sys/module/nss_wifi_drv/parameters/"
static int match(const char *path, const char *expected, int exact)
{
    char data[1024] = {0};
    int fd=open(path,O_RDONLY);
    if (fd<0) return 0;
    int n=read(fd,data,sizeof(data)-1);
    close(fd);
    if(n<=0) return 0;
    data[strcspn(data,"\n")]=0;
    return exact ? !strcmp(data,expected) : strstr(data,expected)!=NULL;
}
static int run(int oem,int id)
{
    char arg[96]={0},value[20];
    const char *file="/combined.ko";
    if(oem>=0)
        snprintf(arg,sizeof(arg),"mx5300_oem=%d mx5300_2g=%d",oem,id);
    snprintf(value,sizeof(value),"%d",id);
    int fd=open(file,O_RDONLY);
    if(fd<0 || syscall(SYS_finit_module,fd,arg,0)) {perror(file);return 1;}
    close(fd);
    if(!match("/proc/modules","nss_wifi_drv ",0))return 2;
    if(!match(PARAM "mx5300_oem",oem==0?"N":"Y",1))return 3;
    if(!match(PARAM "mx5300_2g",value,1))return 4;
    for(int i=0;i<2;i++){
        char ch='0'+i;
        int k=open(PARAM "mx5300_2g",O_WRONLY);
        if(k<0 || write(k,&ch,1)!=1 || close(k) || !match(PARAM "mx5300_2g",i?"1":"0",1))return 5;
    }
    if(!access(PARAM "mx5300_trial",F_OK) || !access(PARAM "mx5300_match_radio",F_OK)
       || !access(PARAM "msg_trace",F_OK) || !access(PARAM "probe_dst",F_OK)
       || !access(PARAM "probe_vdev",F_OK) || !access(PARAM "mx5300_post_water",F_OK))return 6;
    if(!match(PARAM "pool_size","16384",1) || !match(PARAM "pool_low","4352",1))return 7;
    if(!match(PARAM "pbuf_bytes","3100000",1) || !match(PARAM "payloads","8192",1))return 8;
    if(!match(PARAM "radio_bufs","8192",1) || !match(PARAM "stats_push","Y",1))return 9;
    if(!match(PARAM "retry_alloc4","N",1))return 10;
    if(syscall(SYS_delete_module,"nss_wifi_drv",O_NONBLOCK)) {perror("unload");return 11;}
    if(!access("/sys/module/nss_wifi_drv",F_OK))return 12;
    printf("PASS load/unload firmware module mx5300_oem=%d mx5300_2g=%d preboot=0,1\n",oem,id);
    return 0;
}
static int modules(const char *setting, const char *expected, const char *he)
{
    static const char *names[]={"nss_wifi_drv","compat","cfg80211","mac80211",
                                "qmi_helpers","ath11k","ath11k_ahb"};
    const unsigned n=sizeof(names)/sizeof(*names);
    for(unsigned j=0;j<n;j++) {
        char p[96];
        snprintf(p,sizeof(p),"/%s.ko",j?names[j]:"combined");
        int fd=open(p,O_RDONLY);
        if(fd<0||syscall(SYS_finit_module,fd,j==5?setting:"",0)){
            perror(p);return 20+j;
        }
        close(fd);
    }
    if(!match("/sys/module/ath11k/parameters/mx5300_oem_ap",expected,1))return 30;
    if(!match("/sys/module/ath11k/parameters/mx5300_oem_he",he,1))return 31;
    for(unsigned j=n;j>0;j--){
        /* cfg80211 reads the image regulatory.db asynchronously. Only
         * retry the temporary busy state. Never force an unload.
         */
        for(int t=0;;t++){
            if(!syscall(SYS_delete_module,names[j-1],O_NONBLOCK)) break;
            if(errno!=EAGAIN || t==100){perror(names[j-1]);return 40+j;}
            usleep(10000);
        }
    }
    printf("PASS actual R7 modules NSS, compat, cfg80211, mac80211, QMI, ath11k, AHB load/unload mx5300_oem_ap=%s he=%s\n",expected,he);
    return 0;
}
int main(void)
{
    if(getpid()!=1 || access("/mx5300-qemu-only",F_OK))return 99;
    if(mount("proc","/proc","proc",0,NULL)||mount("sysfs","/sys","sysfs",0,NULL))return 98;
    if(!match("/proc/cmdline","mx_test=isolated",0) ||
       !match("/sys/firmware/devicetree/base/model","linux,dummy-virt",1))return 97;
    if(mount("devtmpfs","/dev","devtmpfs",0,NULL))return 96;
    int console=open("/dev/console",O_RDWR);
    if(console<0)return 95;
    for(int i=0;i<3;i++)dup2(console,i);
    setvbuf(stdout,NULL,_IONBF,0);
    struct utsname u;
    uname(&u);
    printf("ARM64 registration only %s %s, no NSS or radios\n",u.machine,u.release);
    int rc=strcmp(u.release,"7.3.8") || strcmp(u.machine,"aarch64");
    for (int round=0;round<16 && !rc;round++) {
        rc=run(-1,2);
        for (int oem=0;oem<2 && !rc;oem++)
            for (int id=0;id<3 && !rc;id++)
                rc=run(oem,id);
    }
    if (!rc) rc=modules("","Y","3");
    if (!rc) rc=modules("mx5300_oem_ap=0","N","3");
    if (!rc) rc=modules("mx5300_oem_ap=1 mx5300_oem_he=0","Y","0");
    if (!rc) rc=modules("mx5300_oem_ap=1 mx5300_oem_he=1","Y","1");
    if (!rc) rc=modules("mx5300_oem_ap=1 mx5300_oem_he=2","Y","2");
    printf("R7_ARM_EXIT=%d\n",rc);
    reboot(RB_POWER_OFF);
    return rc;
}
