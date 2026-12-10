// the hold page's session stage, and the source behind the Listen checkbox
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "core/contract/ram3_audio.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
namespace hmi_plugin {
// "Listen to audio": the main source is Android Auto's / CarPlay's (nbt_knob's files)
bool Entry::onAaSource() {
    char a[16]={0},b[16]={0};
    int fd=open(RAM3_SOURCE,O_RDONLY);if(fd<0)return false;
    read(fd,a,sizeof(a)-1);close(fd);
    fd=open(RAM3_AUXSOURCE,O_RDONLY);
    if(fd>=0){read(fd,b,sizeof(b)-1);close(fd);}else strcpy(b,"00bb");
    return strtoul(a,0,16)==strtoul(b,0,16)&&strncmp(a,"none",4)!=0;
}
// page 13's session stage (kStepFile) on two lines in place of the status line, or the status line and an empty one
void Entry::showStep(unsigned text) {
    char step[160],line1[96],line2[96];
    step[0]=0;
    if(text==kTxtRunning||text==kTxtStarting){
        int fd=open(kStepFile,O_RDONLY);
        if(fd>=0){
            ssize_t n=read(fd,step,sizeof(step)-1);close(fd);
            step[n>0?n:0]=0;
            for(char* c=step;*c;++c)if(*c=='\n'||*c=='\r'){*c=0;break;}
            if(!strcmp(step,"ready"))step[0]=0;
        }
    }
    if(!strcmp(step,shownStep)&&shownStepping==(step[0]!=0))return;
    snprintf(shownStep,sizeof(shownStep),"%s",step);
    static bmw::Parcel* yes=new bmw::Parcel(true);
    static bmw::Parcel* no=new bmw::Parcel(false);
    if(!step[0]){
        if(shownStepping!=0){app->setProperty(kStepLabel,kPropVisible,*no);
                             app->setProperty(kStatusLabel,kPropVisible,*yes);}
        app->updateModel(kStepModel2,"");
        shownStepping=0;
        return;
    }
    // the words up to kStepWidth characters on the first line, the rest (cut at kStepWidth) on the second
    size_t len=strlen(step),cut=len;
    if(len>kStepWidth){
        cut=kStepWidth;
        while(cut>0&&step[cut]!=' ')--cut;
        if(cut==0)cut=kStepWidth;
    }
    snprintf(line1,sizeof(line1),"%*s%.*s",(int)kHoldPad,"",(int)cut,step);
    const char* rest=step+cut;
    while(*rest==' ')++rest;
    snprintf(line2,sizeof(line2),"%*s%.*s",*rest?(int)kHoldPad:0,"",(int)kStepWidth,rest);
    app->updateModel(kStepModel1,line1);
    app->updateModel(kStepModel2,line2);
    if(shownStepping!=1){app->setProperty(kStatusLabel,kPropVisible,*no);
                         app->setProperty(kStepLabel,kPropVisible,*yes);}
    shownStepping=1;
    plog(step,0);
}
}
