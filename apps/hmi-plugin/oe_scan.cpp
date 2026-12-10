// the takeover's scan of HmiMain3D's memory: maps, strings and functions by their references
#include "apps/hmi-plugin/oe.hpp"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/procfs.h>
namespace hmi_plugin {
int oeMaps(procfs_mapinfo* info,int cap,OeMap* out,int omax){
    int as=open("/proc/self/as",O_RDONLY); if(as<0)return 0;
    int total=0; if(devctl(as,DCMD_PROC_MAPINFO,NULL,0,&total)!=EOK||total<=0){close(as);return 0;}
    if(total>cap)total=cap; int got=0;
    if(devctl(as,DCMD_PROC_MAPINFO,info,total*sizeof(info[0]),&got)!=EOK){close(as);return 0;}
    close(as);
    int n=0;
    for(int i=0;i<got&&n<omax;++i){
        if(info[i].vaddr>=0xc0000000ULL)continue;
        if(!(info[i].flags&PROT_READ))continue;
        out[n].start=info[i].vaddr; out[n].end=info[i].vaddr+info[i].size;
        out[n].x=(info[i].flags&PROT_EXEC)?1:0; out[n].w=(info[i].flags&PROT_WRITE)?1:0; ++n;
    }
    return n;
}
int oeInMaps(const OeMap* m,int n,unsigned long a,int needExec){
    for(int i=0;i<n;++i) if(a>=m[i].start&&a<m[i].end&&(!needExec||m[i].x))return 1;
    return 0;
}
int oeInRodata(const OeMap* m,int n,unsigned long a){
    for(int i=0;i<n;++i) if(a>=m[i].start&&a<m[i].end) return !m[i].w;
    return 0;
}
static const unsigned char* oeFindBytes(const unsigned char* s,const unsigned char* e,
                                        const unsigned char* pat,size_t L){
    if(!L||s+L>e)return 0;
    const unsigned char first=pat[0];
    const unsigned char* p=s;
    while(p+L<=e){
        const unsigned char* hit=(const unsigned char*)memchr(p,first,(size_t)(e-L-p+1));
        if(!hit)return 0;
        if(L==1||memcmp(hit+1,pat+1,L-1)==0)return hit;
        p=hit+1;
    }
    return 0;
}
unsigned long oeFindStr(const OeMap* m,int n,const char* s){
    static const unsigned long long kTail=8ULL*1024*1024;
    const size_t L=strlen(s)+1;
    const unsigned char* pat=(const unsigned char*)s;
    // Scan HmiMain3D's own image (< 0x10000000) first, checking the tail (.rodata) of large segments before .text;
    // fall back to remaining non-writable maps if not found.
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<n;++i){
            if(m[i].w)continue;   // name/assert/RTTI strings live in read-only image segments
            const int mainImg=(m[i].start<0x10000000ULL);
            if((pass==0)!=mainImg)continue;
            const unsigned char* b=(const unsigned char*)(unsigned long)m[i].start;
            const unsigned char* e=(const unsigned char*)(unsigned long)m[i].end;
            if((unsigned long long)(e-b)>kTail){
                const unsigned char* mid=e-kTail;
                const unsigned char* hit=oeFindBytes(mid,e,pat,L);
                if(hit)return (unsigned long)hit;
                const unsigned char* e1=(mid+L<=e)?(mid+L):e;
                hit=oeFindBytes(b,e1,pat,L);
                if(hit)return (unsigned long)hit;
            } else {
                const unsigned char* hit=oeFindBytes(b,e,pat,L);
                if(hit)return (unsigned long)hit;
            }
        }
    }
    return 0;
}
int oeIsFunc(unsigned long f){
    return f&&*(unsigned char*)f==0x55&&*(unsigned char*)(f+1)==0x89&&*(unsigned char*)(f+2)==0xe5;
}
// find `68 <imm>` (push imm32) in executable maps; walk back to the nearest 55 89 e5; returns the function entry or 0
unsigned long oeFuncByPushRef(const OeMap* m,int n,unsigned long imm){
    const unsigned int want=(unsigned int)imm;
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<n;++i){
            if(!m[i].x)continue;
            const int mainImg=(m[i].start<0x10000000ULL);
            if((pass==0)!=mainImg)continue;
            const unsigned char* s=(const unsigned char*)(unsigned long)m[i].start;
            const unsigned char* e=(const unsigned char*)(unsigned long)m[i].end;
            const unsigned char* p=s;
            while(p+5<=e){
                const unsigned char* hit=(const unsigned char*)memchr(p,0x68,(size_t)(e-5-p+1));
                if(!hit)break;
                if(*(const unsigned int*)(hit+1)==want){
                    for(int b=0;b<0x600&&hit-b>=s;++b)
                        if(hit[-b]==0x55&&hit[-b+1]==0x89&&hit[-b+2]==0xe5) return (unsigned long)(hit-b);
                }
                p=hit+1;
            }
        }
    }
    return 0;
}
}
