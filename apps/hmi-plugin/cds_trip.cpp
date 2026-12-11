// the trip computer's car data (RAM file for nbt_decoder's box), and the handlers' removal
#include "apps/hmi-plugin/cds.hpp"
#include "apps/hmi-plugin/log.hpp"
#include "core/contract/ram3_car.h"
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
namespace hmi_plugin {
namespace {
char g_trip[kTrips][160];
bool g_tripLogged[kTrips];
template<int I> bool onTrip(void*,const bmw::BasicString<unsigned short>& v){
    cdsText(v,g_trip[I],sizeof(g_trip[I]));
    if(!g_tripLogged[I]){
        g_tripLogged[I]=true;
        char line[220];snprintf(line,sizeof(line),"CDS %s = '%s' (first value)",kTripNames[I],g_trip[I]);
        plog(line,0);
    }
    char buf[kTrips*200];size_t n=0;
    for(int i=0;i<kTrips;++i)
        if(g_trip[i][0])n+=snprintf(buf+n,sizeof(buf)-n,"%s %s\n",kTripNames[i],g_trip[i]);
    int fd=open(RAM3_TRIP ".new",O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){write(fd,buf,n);close(fd);rename(RAM3_TRIP ".new",RAM3_TRIP);}
    return true;
}
}
bool (*const kTripFns[kTrips])(void*,const bmw::BasicString<unsigned short>&)={&onTrip<0>,&onTrip<1>,&onTrip<2>,
    &onTrip<3>,&onTrip<4>,&onTrip<5>,&onTrip<6>,&onTrip<7>};
void CdsSubscribe::unsubscribe() {
    stopTorque();
    if(!app||!registered)return;
    registered=false;
    bmw::BasicString<char> g("driving.gear"),p("sensors.PDCStatus"),d("controls.headlights"),
                           c("communication.currentCallInfo");
    bmw::BasicString<char> kp("driving.keyPosition"),hd("hmi.display");
    app->cdsRemovePropertyChangedEventHandler(g);
    app->cdsRemovePropertyChangedEventHandler(p);
    app->cdsRemovePropertyChangedEventHandler(d);
    app->cdsRemovePropertyChangedEventHandler(c);
    app->cdsRemovePropertyChangedEventHandler(kp);
    app->cdsRemovePropertyChangedEventHandler(hd);
    for(int i=0;i<kTrips;++i){
        bmw::BasicString<char> t(kTripNames[i]);
        app->cdsRemovePropertyChangedEventHandler(t);
    }
    if(torque){
        torque=false;
        bmw::BasicString<char> name(kTorqueName);
        app->cdsRemovePropertyChangedEventHandler(name);
    }
    if(ctxLog){   // ours, as the others
        ctxLog=false;
        bmw::BasicString<char> gc("hmi.graphicalContext");
        app->cdsRemovePropertyChangedEventHandler(gc);
    }
}
}
