// the car data (CDS) the plugin subscribes to: gear, parking assistant, lights, display, trip computer
#ifndef HMI_PLUGIN_CDS_HPP
#define HMI_PLUGIN_CDS_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include "apps/hmi-plugin/plugin_app_abi.hpp"
#include <stddef.h>
namespace hmi_plugin {
AA_HIDDEN void cdsText(const bmw::BasicString<unsigned short>& v,char* out,size_t size);
AA_HIDDEN const unsigned short* cdsData(const bmw::BasicString<unsigned short>& v);
const char kTorqueName[] = "engine.torque";
const char kTorqueWanted[] = "/var/opt/hmi/data/rw/Plugins/BoostAndTorque/armed";
AA_HIDDEN void startTorque(bmw::PluginApp* app);
AA_HIDDEN void stopTorque();
AA_HIDDEN bool onTorque(void* app,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onGear(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onHeadlights(void*,const bmw::BasicString<unsigned short>& v);
extern AA_HIDDEN bool g_pdcFromAa;
extern AA_HIDDEN volatile bool g_pdcBack;
extern AA_HIDDEN long long g_pdcReturnUntil;
extern AA_HIDDEN bool g_pdcActive;
extern AA_HIDDEN long long g_powerChangeMs;
extern AA_HIDDEN int g_powerShows;
AA_HIDDEN bool onKeyPosition(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onHmiDisplay(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onGraphicalContext(void*,const bmw::BasicString<unsigned short>& v);
extern AA_HIDDEN long long g_aaLeftMs;
AA_HIDDEN bool onPdc(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onCallInfo(void*,const bmw::BasicString<unsigned short>& v);
// trip computer box: CDS values go to /fs/ram3/nbt-aa-trip, one line "name json" each (README.md, Trip computer box)
const char* const kTripNames[]={"driving.averageConsumption","driving.averageSpeed","sensors.fuel",
    "sensors.temperatureExterior","engine.temperature","engine.consumption","driving.speedActual",
    "sensors.battery"};
const int kTrips=sizeof(kTripNames)/sizeof(kTripNames[0]);
extern AA_HIDDEN bool (*const kTripFns[kTrips])(void*,const bmw::BasicString<unsigned short>&);
class AA_HIDDEN CdsSubscribe : public bmw::Runnable {
public:
    bmw::PluginApp* app;
    bool registered;
    bool ctxLog;   // the log-only handler for hmi.graphicalContext is registered
    bool torque;   // engine.torque is subscribed
    CdsSubscribe():app(0),registered(false),ctxLog(false),torque(false) {}
    void run();
    void unsubscribe();
};
}
#endif
