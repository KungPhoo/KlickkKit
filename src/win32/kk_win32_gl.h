#pragma once

// Included by the Win32 backend after Windows.h.
namespace KK { struct OpenGLView; }
void win32PaintGL(KK::OpenGLView* view, HDC paintDC) noexcept;
