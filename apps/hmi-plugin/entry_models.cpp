// the menu pages' models (texts, ticks, gauges, enabled buttons): each only when it changed
#include "apps/hmi-plugin/entry.hpp"
#include "apps/hmi-plugin/ids.hpp"
#include "apps/hmi-plugin/status.hpp"
namespace hmi_plugin {
namespace {
void forgetShown(Entry* e) {
    e->shownListenText=e->shownRedirectText=0;e->shownListen=e->shownListenEnabled=e->shownFavEnabled=-1;
    for(int i=0;i<kBoxCount;++i)e->shownBox[i]=-1;
    for(int c=0;c<kChoiceCount;++c)e->shownChoice[c]=-1;
    e->shownGain=e->shownDpi=-1;
}
void showChoices(Entry* e) {
    for(int c=0;c<kChoiceCount;++c){
        const Choice& ch=kChoices[c];
        const int v=choiceGet(ch);
        if(v==e->shownChoice[c])continue;
        for(int i=0;i<ch.n;++i)e->app->updateModel(ch.firstModel+i,i==v);
        bmw::TextID tr(ch.firstText+v);e->app->updateModel(ch.rowModel,tr);
        e->shownChoice[c]=v;
    }
}
void showGauges(Entry* e) {
    {   // "Audio gain": the gauge's value in dB and its text
        const int v=choiceGet(kGain);
        if(v!=e->shownGain){
            e->app->updateModel(kGainModel,kGainMin+v*kGainStep);
            bmw::TextID tg(kGain.firstText+v);e->app->updateModel(kGain.rowModel,tg);
            e->shownGain=v;
        }
    }
    {   // "Android Auto DPI": the gauge's value and its text
        const int v=choiceGet(dpiChoice());
        if(v!=e->shownDpi){
            e->app->updateModel(kDpiModel,kDpiMin+v*kDpiStep);
            bmw::TextID td(kDpi.firstText+v);e->app->updateModel(kDpi.rowModel,td);
            e->shownDpi=v;
        }
    }
}
}
void Entry::showModels(bool force) {
    if(force)forgetShown(this);
    const unsigned lt=g_phoneKind==2?kTxtListenCarPlay:g_phoneKind==1?kTxtListenAndroid:kTxtListenAny;
    if(lt!=shownListenText){bmw::TextID tl(lt);app->updateModel(kListenTextModel,tl);shownListenText=lt;}
    {   // "Forward to CarPlay / Android Auto: MEDIA, TEL" row: what is ticked on page 50
        const unsigned mask=(flagSet(kFlagMediaPhone)?1:0)|(flagSet(kFlagTelCp)?2:0)|(flagSet(kFlagNavPhone)?4:0);
        const unsigned rt=kTxtRedirectFirst+mask;
        if(rt!=shownRedirectText){bmw::TextID tr(rt);app->updateModel(kRedirectRowModel,tr);shownRedirectText=rt;}
    }
    showChoices(this);
    showGauges(this);
    const int favEn=flagSet(kFlagBtOn)?0:1;   // "Show Favourites before Recents": the CarPlay-only call mode only
    if(favEn!=shownFavEnabled){
        static bmw::Parcel* yes=new bmw::Parcel(true);
        static bmw::Parcel* no=new bmw::Parcel(false);
        app->setProperty(kFavFirstButton,kPropEnabled,favEn?*yes:*no);
        shownFavEnabled=favEn;
    }
    for(int i=0;i<kBoxCount;++i){
        const int v=flagSet(kBoxes[i].flag)==kBoxes[i].tickedWhenSet?1:0;
        if(v!=shownBox[i]){app->updateModel(kBoxes[i].model,v!=0);shownBox[i]=v;}
    }
    const int listen=running&&onAaSource()?1:0;
    if(listen!=shownListen){app->updateModel(kListenModel,listen!=0);shownListen=listen;}
    const int en=running?1:0;
    if(en!=shownListenEnabled){
        static bmw::Parcel* yes=new bmw::Parcel(true);
        static bmw::Parcel* no=new bmw::Parcel(false);
        app->setProperty(kListenButton,kPropEnabled,en?*yes:*no);
        shownListenEnabled=en;
    }
}
}
