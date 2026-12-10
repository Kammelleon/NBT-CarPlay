// the takeover's RTTI walk: vtables by class name, base class offsets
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
static int oeVtableValid(const OeMap* m,int n,unsigned long vt){
    if(!vt||!oeInRodata(m,n,vt)||!oeInRodata(m,n,vt-8))return 0;
    if(*(int*)(vt-8)!=0)return 0;
    const unsigned long f=*(unsigned int*)vt;
    return oeInMaps(m,n,f,1)&&oeInMaps(m,n,f+2,1)&&oeIsFunc(f);
}
static unsigned long oeFindVtableInRange(const OeMap* m,int n,unsigned long ti,
                                         unsigned long long start,unsigned long long end){
    const unsigned long long a=(start+3ULL)&~3ULL;
    if(a+4ULL>end)return 0;
    const unsigned int* p=(const unsigned int*)(unsigned long)a;
    const unsigned int* e=(const unsigned int*)(unsigned long)(end&~3ULL);
    const unsigned int want=(unsigned int)ti;
    for(;p<e;++p){
        if(*p!=want)continue;
        const unsigned long vt=(unsigned long)p+4;
        if(oeVtableValid(m,n,vt))return vt;
    }
    return 0;
}
static unsigned long oeVtableForTi(const OeMap* m,int n,unsigned long ti,int preferMap){
    static const unsigned long long kTail=8ULL*1024*1024;
    if(preferMap>=0&&!m[preferMap].w){
        const unsigned long long tail=(m[preferMap].end-m[preferMap].start>kTail)?(m[preferMap].end-kTail):
                                                                                  m[preferMap].start;
        const unsigned long vt=oeFindVtableInRange(m,n,ti,tail,m[preferMap].end);
        if(vt)return vt;
    }
    for(int pass=0;pass<2;++pass){
        for(int j=0;j<n;++j){
            if(m[j].w)continue;
            const int mainImg=(m[j].start<0x10000000ULL);
            if((pass==0)!=mainImg)continue;
            const unsigned long long tail=(m[j].end-m[j].start>kTail)?(m[j].end-kTail):m[j].start;
            unsigned long vt=oeFindVtableInRange(m,n,ti,tail,m[j].end);
            if(vt)return vt;
            if(tail>m[j].start){
                vt=oeFindVtableInRange(m,n,ti,m[j].start,tail);
                if(vt)return vt;
            }
        }
    }
    return 0;
}
// RTTI: mangled name string to type_info (+4 == nameAddr) to primary vtable (-4 == typeInfo, -8 == 0)
unsigned long oeVtableByRtti(const OeMap* m,int n,unsigned long nameAddr){
    static const unsigned long long kTail=8ULL*1024*1024;
    const unsigned int want=(unsigned int)nameAddr;
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<n;++i){
            if(m[i].w)continue;
            const int mainImg=(m[i].start<0x10000000ULL);
            if((pass==0)!=mainImg)continue;
            const unsigned long long tail=(m[i].end-m[i].start>kTail)?(m[i].end-kTail):m[i].start;
            for(int half=0;half<2;++half){
                const unsigned long long rs=(half==0)?tail:m[i].start;
                const unsigned long long re=(half==0)?m[i].end:tail;
                if(rs>=re)continue;
                const unsigned int* p=(const unsigned int*)(unsigned long)((rs+3ULL)&~3ULL);
                const unsigned int* e=(const unsigned int*)(unsigned long)(re&~3ULL);
                for(;p<e;++p){
                    if(*p!=want)continue;
                    const unsigned long ti=(unsigned long)p-4;
                    const unsigned long vt=oeVtableForTi(m,n,ti,i);
                    if(vt)return vt;
                }
            }
        }
    }
    return 0;
}
const char* oeTiName(const OeMap* m,int n,unsigned long ti){
    if(!oeInMaps(m,n,ti,0)||!oeInMaps(m,n,ti+11,0))return 0;
    const unsigned long nm=*(unsigned int*)(ti+4);
    if(!oeInMaps(m,n,nm,0))return 0;
    const char c=*(const char*)nm;
    return (c>='1'&&c<='9')||c=='N'?(const char*)nm:0;
}
// walk Itanium C++ ABI __si_class_type_info / __vmi_class_type_info base tree for base class `want`
long oeBaseOffset(const OeMap* m,int n,unsigned long ti,const char* want,long off,int depth,
                         long parentEnd,long* end){
    const char* nm=oeTiName(m,n,ti);
    if(!nm||depth>8)return -1;
    if(strcmp(nm,want)==0){ if(end)*end=parentEnd; return off; }
    const unsigned flags=*(unsigned int*)(ti+8),cnt=*(unsigned int*)(ti+12);
    if(flags<16&&cnt>0&&cnt<16&&oeInMaps(m,n,ti+16+8*cnt-1,0)){
        int ok=1;
        for(unsigned k=0;k<cnt&&ok;++k) if(!oeTiName(m,n,*(unsigned int*)(ti+16+8*k)))ok=0;
        if(ok){
            for(unsigned k=0;k<cnt;++k){
                const long of=*(long*)(ti+20+8*k);
                if(of&1)continue;   // virtual base
                long kEnd=parentEnd;
                for(unsigned j=k+1;j<cnt;++j){ const long oj=*(long*)(ti+20+8*j); if(!(oj&1)){kEnd=off+(oj>>8);break;} }
                const long r=oeBaseOffset(m,n,*(unsigned int*)(ti+16+8*k),want,off+(of>>8),depth+1,kEnd,end);
                if(r>=0)return r;
            }
            return -1;
        }
    }
    const unsigned long b=*(unsigned int*)(ti+8);
    return oeTiName(m,n,b)?oeBaseOffset(m,n,b,want,off,depth+1,parentEnd,end):-1;
}
}
