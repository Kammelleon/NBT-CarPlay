// the takeover's reading of machine code: command ids from traces, thunks, vtable copies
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
// extract the first %d pushed before a unique OTF trace format string "[CMultimediaActivitySelection::%s] ...(%d..."
int oeCmdIdByTrace(const OeMap* m,int n,const char* fmt,int* sites){
    *sites=0;
    const unsigned long s=oeFindStr(m,n,fmt); if(!s)return -1;
    const unsigned int want=(unsigned int)s;
    int id=-1;
    for(int pass=0;pass<2&&*sites==0;++pass){
        for(int i=0;i<n;++i){
            if(!m[i].x)continue;
            const int mainImg=(m[i].start<0x10000000ULL);
            if((pass==0)!=mainImg)continue;
            const unsigned char* b=(const unsigned char*)(unsigned long)m[i].start;
            const unsigned char* e=(const unsigned char*)(unsigned long)m[i].end;
            const unsigned char* p=b+10;
            while(p+5<=e){
                const unsigned char* hit=(const unsigned char*)memchr(p,0x68,(size_t)(e-5-p+1));
                if(!hit)break;
                if(*(const unsigned int*)(hit+1)==want){
                    ++*sites; id=-1;
                    if(hit[-5]==0x68){
                        if(hit[-7]==0x6a)id=(signed char)hit[-6];
                        else if(hit[-10]==0x68)id=(int)(hit[-9]|(hit[-8]<<8)|(hit[-7]<<16)|((unsigned)hit[-6]<<24));
                    }
                }
                p=hit+1;
            }
        }
    }
    return *sites==1?id:-1;
}
// decode an x86 GCC non-virtual this-adjustment thunk (`addl $imm, 4(%esp)` + jmp/fallthrough) to its target function
unsigned long oeThunkTarget(const OeMap* m,int n,unsigned long thk){
    if(!oeInMaps(m,n,thk,1)||!oeInMaps(m,n,thk+15,1))return 0;
    const unsigned char* p=(const unsigned char*)thk;
    if(p[0]==0x81&&p[1]==0x44&&p[2]==0x24&&p[3]==0x04) p+=8;      // addl $imm32, 4(%esp)
    else if(p[0]==0x83&&p[1]==0x44&&p[2]==0x24&&p[3]==0x04) p+=5; // addl $imm8, 4(%esp)
    else return 0;
    if(p[0]==0xeb) p+=2+(signed char)p[1];                        // jmp rel8
    else if(p[0]==0xe9) p+=5+*(const int*)(p+1);                  // jmp rel32
    else while(p[0]==0x90) ++p;                                   // nop padding before fallthrough
    const unsigned long tgt=(unsigned long)p;
    return (oeInMaps(m,n,tgt,1)&&oeInMaps(m,n,tgt+2,1)&&oeIsFunc(tgt))?tgt:0;
}
// copy a vtable plus its 2-dword Itanium header (offset_to_top, type_info*) into `dst`; returns slot count
int oeCopyVtable(const OeMap* m,int n,unsigned long origVt,unsigned long* dst,int maxSlots){
    if(!oeInRodata(m,n,origVt-8)||!oeInRodata(m,n,origVt))return 0;
    dst[0]=*(unsigned int*)(origVt-8);
    dst[1]=*(unsigned int*)(origVt-4);
    int cnt=0;
    for(;cnt<maxSlots;++cnt){
        if(!oeInRodata(m,n,origVt+4*(unsigned long)cnt+3))break;
        const unsigned long f=*(unsigned int*)(origVt+4*(unsigned long)cnt);
        if(!oeInMaps(m,n,f,1))break;
        dst[2+cnt]=f;
    }
    return cnt;
}
int oeFindSlot(const unsigned long* vtSlots,int cnt,unsigned long target,int fallback){
    if(target){
        for(int i=0;i<cnt;++i) if(vtSlots[i]==target)return i;
    }
    return (fallback>=0&&fallback<cnt)?fallback:-1;
}
}
