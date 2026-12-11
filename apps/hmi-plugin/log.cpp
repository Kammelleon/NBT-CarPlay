// the plugin's clocks, its small diagnostic log and empty flag files
#include "apps/hmi-plugin/log.hpp"
#include "core/contract/ram3_package.h"
#include <fcntl.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
namespace hmi_plugin {
void touch(const char* path) { int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644); if(fd>=0)close(fd); }
long mono_s() { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (long)t.tv_sec; }
long now_s() { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return (long)t.tv_sec; }
long long now_ms() { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
                    return (long long)t.tv_sec*1000+t.tv_nsec/1000000; }
// small diagnostic log, bounded to 64 KB
void plog(const char* what,int a) {
    const char* const path=RAM3_PLUGIN_LOG;
    struct stat st;
    int flags=O_WRONLY|O_CREAT|O_APPEND;
    if(stat(path,&st)==0&&st.st_size>65536)flags=O_WRONLY|O_CREAT|O_TRUNC;
    int fd=open(path,flags,0644);
    if(fd<0)return;
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    /* snprintf returns the untruncated length: clamp to buffer size and keep the trailing newline */
    char line[256]; int n=snprintf(line,sizeof(line),"%ld.%03ld %s %d\n",(long)t.tv_sec,t.tv_nsec/1000000,what,a);
    if(n>=(int)sizeof(line)){n=(int)sizeof(line)-1;line[n-1]='\n';}
    if(n>0)write(fd,line,(size_t)n);
    close(fd);
}
}
