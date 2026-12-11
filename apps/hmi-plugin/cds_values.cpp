// the car data (CDS) handlers: each value to the plugin log and a RAM file
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/slot.hpp"
#include "core/contract/ram3_car.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
namespace hmi_plugin {
namespace {
void cdsLog(const char* name,const char* file,const bmw::BasicString<unsigned short>& v) {
    char text[160];cdsText(v,text,sizeof(text));
    char line[200];snprintf(line,sizeof(line),"CDS %s = '%s'",name,text);
    plog(line,0);
    int fd=open(file,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){size_t l=strlen(text);text[l]='\n';write(fd,text,l+1);close(fd);}
}
void powerValue(const char* name,const char* file,const bmw::BasicString<unsigned short>& v,char* last,size_t size) {
    char text[160];cdsText(v,text,sizeof(text));
    const bool first=!last[0];
    const bool changed=!first&&strcmp(text,last)!=0;
    snprintf(last,size,"%s",text[0]?text:"(empty)");
    cdsLog(name,file,v);
    if(changed){g_powerChangeMs=now_ms();g_powerShows=0;
                plog("display / key state changed: the picture is kept in front for 12 s",0);}
}
long long g_pdcOffMs=-100000; // when it last went off over Android Auto
}
const unsigned short* cdsData(const bmw::BasicString<unsigned short>& v) {
    // data_ points to the UTF-16 text
    return *reinterpret_cast<const unsigned short* const*>(&v);
}
// CDS properties driving.gear and sensors.PDCStatus, and the early start() (README.md, Early start, Car data)
void cdsText(const bmw::BasicString<unsigned short>& v,char* out,size_t size) {
    const unsigned short* p=cdsData(v);
    size_t n=0;
    while(p&&p[n]&&n<size-1){out[n]=p[n]<0x80?(char)p[n]:'?';++n;}
    out[n]=0;
}
bool onGear(void*,const bmw::BasicString<unsigned short>& v){cdsLog("driving.gear",RAM3_GEAR,v);return true;}
// controls.headlights goes to /fs/ram3/nbt-aa-headlights, headlights on means night (README.md, Night mode)
bool onHeadlights(void*,const bmw::BasicString<unsigned short>& v){
    cdsLog("controls.headlights",RAM3_HEADLIGHTS,v);return true;}
// parking assistant over Android Auto (README.md, Parking assistant)
bool g_pdcFromAa=false;       // the parking assistant came up over the Android Auto picture
volatile bool g_pdcBack=false; // the parking assistant went off over Android Auto (TargetPoll)
long long g_pdcReturnUntil=0;  // after the parking assistant's off: iDrive's return expected until then (logged)
bool g_pdcActive=false;       // parking assistant on: never hold, picture hidden
// display coming on: any change of CDS driving.keyPosition or hmi.display opens a 12 s window (README.md, Display
// coming on)
long long g_powerChangeMs=0;
int g_powerShows=0;
bool onKeyPosition(void*,const bmw::BasicString<unsigned short>& v){
    static char last[160]="";
    powerValue("driving.keyPosition",RAM3_KEYPOSITION,v,last,sizeof(last));
    slotKeyPosition(last);
    return true;
}
bool onHmiDisplay(void*,const bmw::BasicString<unsigned short>& v){
    static char last[160]="";powerValue("hmi.display",RAM3_HMIDISPLAY,v,last,sizeof(last));return true;}
// log only: iDrive's current screen, at most 5 entries a second, nothing is decided from it (README.md, Graphical
// context); the value can hold a menu title
bool onGraphicalContext(void*,const bmw::BasicString<unsigned short>& v){
    static long long since=0;static int entries=0;
    const long long now=now_ms();
    if(now-since>=1000){since=now;entries=0;}
    if(++entries>5)return true;
    char text[160];cdsText(v,text,sizeof(text));
    // an entry of plog holds about 80 characters: a longer value goes on in "ctx+" entries (three at most)
    for(size_t at=0,len=strlen(text);at==0||at<len;at+=64){
        char line[80];snprintf(line,sizeof(line),"%s%.64s",at?"ctx+ ":"ctx ",text+at);
        plog(line,0);
    }
    return true;
}
long long g_aaLeftMs=-100000; // our page last lost the focus with the picture shown
bool onPdc(void*,const bmw::BasicString<unsigned short>& v){
    cdsLog("sensors.PDCStatus",RAM3_PDC,v);
    char text[160];cdsText(v,text,sizeof(text));
    const char* d=text;while(*d&&(*d<'0'||*d>'9'))++d;
    const int st=*d?atoi(d):-1;
    {   // diagnostic: what this status met (the trailing number: a return to our page is still waiting for the poll)
        char b[72];snprintf(b,sizeof(b),"PDC %d: was active %d, hidden %d, over our page %d, return pending",st,
                            g_pdcActive?1:0,access(kHidden,F_OK)==0?1:0,g_pdcFromAa?1:0);
        plog(b,g_pdcBack?1:0);
    }
    if(st==1){
        if(!g_pdcActive){
            g_pdcFromAa=access(kHidden,F_OK)!=0||now_ms()-g_aaLeftMs<3000||now_ms()-g_pdcOffMs<3000;
            plog("parking assistant on, Android Auto was on screen",g_pdcFromAa?1:0);
        }
        g_pdcActive=true;
        touch(kHidden);
    }
    else if(st==2){
        g_pdcActive=false;
        if(g_pdcFromAa){
            g_pdcFromAa=false;
            g_pdcOffMs=now_ms();
            unlink(kLeave);
            g_pdcBack=true;                                   // TargetPoll: iDrive's own return, then CarPlay
            plog("parking assistant off: back to Android Auto",0);
        }
    }
    return true;
}
bool onCallInfo(void*,const bmw::BasicString<unsigned short>& v){
    cdsLog("communication.currentCallInfo",RAM3_CALLINFO,v);
    return true;
}
}
