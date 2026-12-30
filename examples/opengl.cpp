#include "klickkit.h"
#ifdef _WIN32
    #include <Windows.h>
    #include <GL/gl.h>
#elif defined(__APPLE__)
    #include <OpenGL/gl3.h>
#elif defined(KLICKKIT_GTK)
    #include <epoxy/gl.h>
#endif

using namespace KK;

KKEXTEND(Dialog, GLDemo)
KKLABEL(status, "OpenGL context pending")
KKOPENGLVIEW(canvas)

void doesInit() override {
    setText("KlickKit OpenGL");
    setLayoutGrid(1);
    setSize({ 640, 420 });
    canvas.setGrow(true, true);
    canvas.majorVersion = 3;
    canvas.minorVersion = 3;
    canvas.samples      = 4;
#if defined(_WIN32) || defined(__APPLE__) || defined(KLICKKIT_GTK)
    canvas.onGLInit = [this](OpenGLView* view) {
        const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        status.setText(std::string("OpenGL ") + (version ? version : "?") + " | MSAA: " + std::to_string(view->actualSamples()));
    };
    // Clear/scissor are valid on a core context, without a GL loader.
    canvas.onGLPaint = [](OpenGLView* view) {
        glClearColor(0.10f, 0.13f, 0.19f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const auto size = view->size();
        glEnable(GL_SCISSOR_TEST);
        glScissor(size.x / 8, size.y / 4, size.x / 3, size.y / 2);
        glClearColor(0.24f, 0.59f, 0.86f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(size.x / 2, size.y / 4, size.x / 3, size.y / 2);
        glClearColor(0.91f, 0.53f, 0.22f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
    };
    canvas.onGLDestroy = [](OpenGLView*) {
        // Delete application GL resources here, with the context current.
    };
#endif
}
KKEND()

int main() {
    GLDemo demo;
    demo.showModal();
}
