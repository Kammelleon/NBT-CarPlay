// the menu pages' focus, and the About and Logging pages' texts
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "apps/hmi-plugin/sys_restart.hpp"
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
namespace hmi_plugin {
namespace {
// the session logs and the bytes of one logs folder (missing: nothing)
void logCount(const char* dir,int* sessions,long long* bytes) {
    DIR* d=opendir(dir);
    if(!d)return;
    struct dirent* e;
    while((e=readdir(d))!=0){
        char path[200];snprintf(path,sizeof(path),"%s/%s",dir,e->d_name);
        struct stat st;
        if(stat(path,&st)!=0||!S_ISREG(st.st_mode))continue;
        *bytes+=st.st_size;
        const char* n=e->d_name;   // carplay-<session>.log, capture-<session>.log (not the -last copies)
        const char* rest=!strncmp(n,"carplay-",8)?n+8:!strncmp(n,"capture-",8)?n+8:0;
        if(rest&&*rest>='0'&&*rest<='9')++*sessions;
    }
    closedir(d);
}
}
// pages 40 (settings), 42 (advanced), 44 (reset): models up to date while one is on screen
bool Entry::menuFocusBit(Entry* e,const bmw::Parcel& p,unsigned bit,const char* what) {
    bool focused=false;p.readBool(focused);
    if(focused)e->menuMask|=bit; else e->menuMask&=~bit;
    e->lastFocusMs=now_ms();
    e->target.start();
    plog(what,focused);
    if(focused&&!e->stopping){
        e->showModels(true);
        e->startPolling(50);
    }
    return true;
}
bool Entry::settingsFocus(void* self,const bmw::Parcel& p) {
    return menuFocusBit(static_cast<Entry*>(self),p,2,"settings focus"); }
bool Entry::advancedFocus(void* self,const bmw::Parcel& p) {
    return menuFocusBit(static_cast<Entry*>(self),p,4,"advanced focus"); }
bool Entry::resetFocus(void* self,const bmw::Parcel& p) {
    return menuFocusBit(static_cast<Entry*>(self),p,8,"reset page focus"); }
// About: its texts at each focus (the slots only change with an install or a reboot)
bool Entry::aboutFocus(void* self,const bmw::Parcel& p) {
    Entry* e=static_cast<Entry*>(self);
    menuFocusBit(e,p,16,"about focus");
    if((e->menuMask&16)&&!e->stopping&&e->app)e->aboutModels();
    return true;
}
// "Slot A: <version> (in use)", "Slot B: <version>", "Slot B: empty" or "(broken)" (a mark on the slot not in use:
// its last start did not run 2 minutes); English only. The button and page 53 offer the slot not in use.
void Entry::aboutModels() {
    char line[96];
    for(int i=0;i<2;++i){
        const char s=(char)('a'+i);
        char v[64];slotVersion(s,v,sizeof(v));
        if(!slotHas(s,kSlotMain))snprintf(line,sizeof(line),"Slot %c: empty",'A'+i);
        else snprintf(line,sizeof(line),"Slot %c: %s%s",'A'+i,v[0]?v:"no version file",
                      s==g_slot?" (in use)":slotHas(s,kSlotMark)?" (broken)":"");
        app->updateModel(kAboutSlotModel[i],line);
    }
    g_aboutSlot=g_slot=='a'?'b':g_slot=='b'?'a':slotSelected();
    bmw::TextID tb(g_aboutSlot=='a'?kTxtUseSlotA:kTxtUseSlotB);app->updateModel(kAboutButtonModel,tb);
    bmw::TextID tq(g_aboutSlot=='a'?kTxtAskSlotA:kTxtAskSlotB);app->updateModel(kSlotAskModel,tq);
    static bmw::Parcel* yes=new bmw::Parcel(true);
    static bmw::Parcel* no=new bmw::Parcel(false);
    app->setProperty(kAboutButton,kPropEnabled,slotHas(g_aboutSlot,kSlotMain)?*yes:*no);
    plog("about: shown, the button offers slot",g_aboutSlot);
}
// logging: its grey lines at each focus (see kLogState)
bool Entry::loggingFocus(void* self,const bmw::Parcel& p) {
    Entry* e=static_cast<Entry*>(self);
    menuFocusBit(e,p,64,"logging focus");
    if((e->menuMask&64)&&!e->stopping&&e->app)e->loggingModels();
    return true;
}
void Entry::loggingModels() {
    const bool on=flagSet(kFlagSessionLogs), active=access(kLogActive,F_OK)==0;
    char line[4][96];
    int sessions=0; long long bytes=0;
    char dir[128];pkgPath("logs",dir,sizeof(dir));
    logCount(dir,&sessions,&bytes);
    pkgPath("logs.prev",dir,sizeof(dir));
    logCount(dir,&sessions,&bytes);
    snprintf(line[0],sizeof(line[0]),"%s",on&&active?"Logging since the last start":on?"Logging starts after a reboot"
                                             :"Logging stops after a reboot");
    snprintf(line[1],sizeof(line[1]),"Sessions logged: %d",sessions);
    snprintf(line[2],sizeof(line[2]),"Space used: %.1f MB of %lld MB",bytes/1048576.0,kLogLimit/1048576);
    struct statvfs fs;
    if(statvfs(kPkgDir,&fs)==0){
        const double unit=fs.f_frsize?(double)fs.f_frsize:(double)fs.f_bsize;
        snprintf(line[3],sizeof(line[3]),"Storage: %.0f MB free of %.0f MB",fs.f_bavail*unit/1048576.0,
                 fs.f_blocks*unit/1048576.0);
    } else snprintf(line[3],sizeof(line[3]),"Storage: size not known");
    const bool shown=on||active;
    static bmw::Parcel* yes=new bmw::Parcel(true);
    static bmw::Parcel* no=new bmw::Parcel(false);
    for(int i=0;i<4;++i){
        app->updateModel(kLogModel[i],line[i]);
        app->setProperty(kLogLine[i],kPropVisible,shown?*yes:*no);
    }
    plog(line[0],shown?1:0);
    plog(line[1],0);
    plog(line[2],0);
    plog(line[3],0);
}
}
