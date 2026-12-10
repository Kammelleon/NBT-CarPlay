// the takeover's reading of live HmiMain3D objects: classes, table models, id maps, strings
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
unsigned long oeClassTi(const OeMap* m,int n,unsigned long x){
    if(!oeInMaps(m,n,x,0)||!oeInMaps(m,n,x+3,0))return 0;
    const unsigned long vt=*(volatile unsigned int*)x;
    if(!oeInRodata(m,n,vt)||!oeInRodata(m,n,vt-4))return 0;
    const unsigned long ti=*(unsigned int*)(vt-4);
    return oeTiName(m,n,ti)?ti:0;
}
static int oeIsTableModel(const OeMap* m,int n,unsigned long x){
    if(!oeClassTi(m,n,x))return 0;
    for(unsigned long a=*(volatile unsigned int*)x;oeInRodata(m,n,a)&&oeInRodata(m,n,a+3);a+=4){
        const unsigned long f=*(unsigned int*)a;
        if(f==g_oeRowVis)return 1;
        if(!oeInMaps(m,n,f,1))return 0;
    }
    return 0;
}
unsigned long oeModelIn(const OeMap* m,int n,unsigned long x,int words,long* at){
    unsigned long model=0; int hits=0;
    for(int i=0;i<words;++i){
        if(!oeInMaps(m,n,x+4*(unsigned long)i,0)||!oeInMaps(m,n,x+4*(unsigned long)i+3,0))break;
        const unsigned long y=*(volatile unsigned int*)(x+4*(unsigned long)i);
        if(y&&y!=model&&oeIsTableModel(m,n,y)){ model=y; *at=4*i; ++hits; }
    }
    return hits==1?model:0;
}
// walk THmiMap<uint32_t, uint32_t> binary search tree (CRemoteApplicationIds + 128) for key to value
unsigned long oeBstLookup(const OeMap* m,int n,unsigned long root,unsigned long key){
    unsigned long cur=root;
    for(int steps=0;cur&&steps<128;++steps){
        if(!oeInMaps(m,n,cur,0)||!oeInMaps(m,n,cur+19,0))return 0;
        const unsigned long k=*(volatile unsigned int*)(cur+12);
        if(k==key) return *(volatile unsigned int*)(cur+16);
        cur=*(volatile unsigned int*)(cur+(key<k?0:4));
    }
    return 0;
}

// read ASCII subset of a UTF-16 CHmiString (len at +20, cap at +24, inline/ptr buffer at +4) into `out`
int oeReadHmiString(const OeMap* m,int n,unsigned long sObj,char* out,size_t cap){
    if(!cap)return 0;
    out[0]=0;
    if(!oeInMaps(m,n,sObj,0)||!oeInMaps(m,n,sObj+27,0))return 0;
    const unsigned long len=*(volatile unsigned int*)(sObj+20);
    const unsigned long scap=*(volatile unsigned int*)(sObj+24);
    if(len==0||len>256)return 0;
    const unsigned long buf=(scap>7)?*(volatile unsigned int*)(sObj+4):(sObj+4);
    if(!oeInMaps(m,n,buf,0)||!oeInMaps(m,n,buf+2*len-1,0))return 0;
    size_t j=0;
    for(unsigned long i=0;i<len&&j+1<cap;++i){
        const unsigned short ch=*(volatile unsigned short*)(buf+2*i);
        out[j++]=(ch>=32&&ch<127)?(char)ch:'?';
    }
    out[j]=0;
    return (int)j;
}
}
