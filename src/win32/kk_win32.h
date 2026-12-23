#pragma once
#include "../klickkit_native.h"

using namespace KK;

class KKWin32 : public KK::KlickKitNative {
public:
    static KKWin32* instance();


    KKWin32()
        : KlickKitNative() {
        KK::native = this;
    }
    virtual ~KKWin32() { KK::native = nullptr; }


    // overrides
    bool init() override;

    Vec fontSize() override;
    bool createNode(Node* n) override;
    bool destroyNode(Node* n) override;
    Node* showDialog(Dialog* dialog, bool waitForClose) override;
    void closeDialog(Dialog* dialog) override;
    void update(Node* n, KlickKitNative::UpdateMask updateWhat) override;
    void invalidate(NativeView*) override;
    void captureMouse(NativeView*) override;
    void releaseMouse(NativeView*) override;
    void focus(NativeView*) override; // update Node properties in GUI widget
};
