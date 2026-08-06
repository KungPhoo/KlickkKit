#pragma once
#include "../klickkit_native.h"

using namespace KK;
namespace KK_WIN32 {

class KKWin32 : public KK::KlickKitNative {
public:
    static KKWin32* instance();


    KKWin32()
        : KlickKitNative() {
        KK::native = this;
    }
    virtual ~KKWin32() { KK::native = nullptr; }


    bool onInit() override;

    // overrides
    bool showDialog(Dialog* dialog) override;
    void update(Node* n, KlickKitNative::UpdateMask updateWhat) override; // update Node properties in GUI widget




    // convert UCS-16 string to utf8 string
    static std::string toUtf8String(const wchar_t* str);

    // convert utf8 string to UCS-16 string
    static std::wstring toU16String(const char* utf8String);
    static std::wstring toU16String(const std::string& utf8String) { return toU16String(utf8String.c_str()); }
};


};
