// the car data (CDS) the plugin subscribes to: gear, parking assistant, lights, display, trip computer
#ifndef HMI_PLUGIN_CDS_HPP
#define HMI_PLUGIN_CDS_HPP
#include "apps/hmi-plugin/hidden.hpp"
#include "apps/hmi-plugin/plugin_app_abi.hpp"
#include <stddef.h>
namespace hmi_plugin {
AA_HIDDEN void cdsText(const bmw::BasicString<unsigned short>& v,char* out,size_t size);
AA_HIDDEN bool onGear(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onHeadlights(void*,const bmw::BasicString<unsigned short>& v);
extern AA_HIDDEN bool g_pdcFromAa;
extern AA_HIDDEN volatile bool g_pdcBack;
extern AA_HIDDEN long long g_pdcReturnUntil;
extern AA_HIDDEN bool g_pdcActive;
extern AA_HIDDEN long long g_powerChangeMs,g_lastWantMs,g_powerShowMs;
extern AA_HIDDEN int g_powerShows;
AA_HIDDEN bool onKeyPosition(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onHmiDisplay(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onGraphicalContext(void*,const bmw::BasicString<unsigned short>& v);
extern AA_HIDDEN long long g_aaLeftMs;
AA_HIDDEN bool onPdc(void*,const bmw::BasicString<unsigned short>& v);
AA_HIDDEN bool onCallInfo(void*,const bmw::BasicString<unsigned short>& v);
}
#endif
