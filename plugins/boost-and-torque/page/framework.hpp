// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// classic NBT binary interfaces used by the page
#ifndef PLUGINS_BOOST_AND_TORQUE_PAGE_FRAMEWORK_HPP
#define PLUGINS_BOOST_AND_TORQUE_PAGE_FRAMEWORK_HPP
namespace bmw {
class IDispatcher;
class Bundle;
template<class T> class BasicString {
public:
    BasicString(const T*);
    ~BasicString();
    const T* data() const { return data_; }
private:
    T* data_;
};
class Parcel {
public:
    bool readBool(bool&) const;
};
template<class R, class A, class B, class C, class D> struct Delegate {
    void* object;
    R (*call)(void*, A);
};
typedef Delegate<bool, const Parcel&, void, void, void> FocusHandler;
class ImageID {
public:
    explicit ImageID(unsigned);
private:
    unsigned words_[2];
};
class Runnable {
public:
    virtual ~Runnable() {}
    virtual void run() = 0;
};
class PluginApp {
public:
    PluginApp(IDispatcher&, BasicString<char>, const Bundle&, const Bundle&);
    ~PluginApp();
    void addHandler(unsigned, unsigned, const FocusHandler&);
    void post(Runnable*, unsigned);
    bool updateModel(unsigned, const ImageID&);
    bool updateModel(unsigned, const char*);
    bool start();
    void stop();
private:
    // reserved storage for the Classic x86 framework base
    unsigned storage_[1024];
};
}
#endif
