// the parts of the car's PluginApp ABI the plugin uses (libAppFramework, libCoreFramework)
#ifndef HMI_PLUGIN_PLUGIN_APP_ABI_HPP
#define HMI_PLUGIN_PLUGIN_APP_ABI_HPP
#include "apps/hmi-plugin/nbt_image_abi.hpp"
namespace bmw {
class IDispatcher; class Bundle; class IPluginApp;
// 0x14 bytes {data, size, capacity, allocator, position}; Parcel(bool) objects are created once and kept
class Parcel { public: Parcel(bool); bool readBool(bool&) const;
               // a gauge action's bytes; values are big-endian, without tags
               unsigned size() const; const unsigned char* getRawData() const;
               private: uint32_t storage_[5]; };
template<class R,class A1,class A2,class A3,class A4> struct Delegate {
    void* object;
    R (*stub)(void*,A1);
};
typedef Delegate<bool,const Parcel&,void,void,void> ActionDelegate;
typedef Delegate<bool,const BasicString<unsigned short>&,void,void,void> CdsDelegate;
class TextID {
public:
    explicit TextID(unsigned id);   // ID(id, 0x28), trivially destructible
private:
    uint32_t storage_[4];           // 8 bytes used
};
class PluginApp {
public:
    PluginApp(IDispatcher&,BasicString<char>,const Bundle&,const Bundle&);
    ~PluginApp();
    void post(Runnable*,unsigned);
    void triggerEvent(unsigned);
    void updateModel(unsigned,const TextID&);
    void updateModel(unsigned,int);   
    void addHandler(unsigned,unsigned,const ActionDelegate&);
    // an raAction's handler: the command map that PluginApp::invokeCommand(action id, parcel) calls
    void addHandler(unsigned,const ActionDelegate&);
    void updateModel(unsigned,bool);  // raBoolModel (checkbox)
    // an raDataModel's text, as BMW's own pages fill labels such as "BT Name:"
    void updateModel(unsigned,const char*);
    // state 0/4 to 1 and starts PluginAppHandler (it serves the post()ed runnables); the HMI calls it on first open
    bool start();
    // deactivates if active, finalizes, stops PluginAppHandler, unregisters; ~PluginApp skips stop()
    void stop();
    void cdsAddPropertyChangedEventHandler(BasicString<char>&,unsigned,const CdsDelegate&);
    void cdsRemovePropertyChangedEventHandler(BasicString<char>&);
    // component, RHMI property id (1 enabled, 2 selectable, 3 visible), value
    void setProperty(unsigned,unsigned,const Parcel&);
private:
    uint32_t opaque_[1024];
};
}
#endif
