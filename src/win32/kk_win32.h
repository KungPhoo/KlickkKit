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
#ifdef KLICKKIT_ENABLE_HTML
    bool supportsHtmlView() const override;
    void navigateHtml(HtmlView*) override;
    void executeHtmlScript(HtmlView*, const std::string&) override;
#endif
    void makeGLCurrent(OpenGLView*) override;
    void destroyGL(OpenGLView*) noexcept override;
    std::optional<std::string> chooseFile(const FileDialog&, Node*) override;
    std::optional<std::string> chooseFolder(const FolderDialog&, Node*) override;
    std::optional<uint32_t> chooseColor(const ColorDialog&, Node*) override;
    void focus(Node*) override;
    void setTimer(NativeView*, unsigned) override;
    void* glProcAddress(const char*) override; // update Node properties in GUI widget
};
