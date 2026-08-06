#pragma once

#include "klickkit.h"

namespace KK {
struct Node;

// Your own backend? Derive from this and add a friend class in Node's declaration.

class KlickKitNative {
public:
    enum UpdateMask {
        UM_Layout = 1,
        UM_Size,
        UM_Text,
        UM_Visible,
        UM_Enabled,


        UM_zzz

    };

    KlickKitNative() = default;
    virtual ~KlickKitNative() {
        KK::native = nullptr;
    }
    virtual bool onInit() { return true; } // override this for GUI framework initialization
    virtual bool showDialog(Dialog* dialog)                = 0; // show and run dialog main loop.
    virtual void update(Node* node, UpdateMask updateWhat) = 0; // update Node properties in GUI widget


    // setters for the node members, that bypass the native setters
    void setNativeInsets(Node* node, const Insets& insets) { node->m_insets = insets; }
    void setOrigin(Dialog* node, Vec pos) { node->m_rect.origin = pos; }
    void setSize(Node* node, Vec size) { node->m_rect.size = size; }
    void setText(Node* node, const std::string& text) { node->m_text = text; }
};




}; // namespace KK


#if 0
    #error GPT
#endif
