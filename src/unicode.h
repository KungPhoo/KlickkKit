#pragma once

#include <string>

namespace KK {

class Unicode {
public:
    static char32_t parseNextUtf8(const char*& utf8);

    // convert UCS-16 string to utf8 string
    static std::string toUtf8String(const wchar_t* str);

    // convert utf8 string to UCS-16 string
    static std::wstring toU16String(const char* utf8String);
    static std::wstring toU16String(const std::string& utf8String) { return toU16String(utf8String.c_str()); }
};
};
