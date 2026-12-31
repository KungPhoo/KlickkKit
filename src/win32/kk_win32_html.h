#pragma once
#ifdef KLICKKIT_ENABLE_HTML
#include <Windows.h>
void win32HtmlHostMessage(HWND hwnd, UINT message);
bool win32IsHtmlWindow(HWND hwnd);
#endif
