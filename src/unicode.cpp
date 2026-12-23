#include "unicode.h"
#include <cstring>

namespace KK {

// UTF8 <-> LPCTSTR
char32_t Unicode::parseNextUtf8(const char*& utf8) {
    char32_t codepoint = 0;
    if (static_cast<unsigned char>(static_cast<unsigned char>(*utf8)) < 0x80) {
        // 1-byte sequence (ASCII)
        codepoint = static_cast<unsigned char>(*utf8);
        ++utf8;
    } else if ((static_cast<unsigned char>(*utf8) & 0xE0) == 0xC0) {
        // 2-byte sequence
        codepoint = static_cast<unsigned char>(*utf8) & 0x1F;
        ++utf8;
        if ((static_cast<unsigned char>(*utf8) & 0xC0) != 0x80) {
            return 0;
        } // Invalid UTF-8 sequence
        codepoint = (codepoint << 6) | (static_cast<unsigned char>(*utf8) & 0x3F);
        ++utf8;
    } else if ((static_cast<unsigned char>(*utf8) & 0xF0) == 0xE0) {
        // 3-byte sequence
        codepoint = static_cast<unsigned char>(*utf8) & 0x0F;
        ++utf8;
        for (int i = 0; i < 2; ++i) {
            if ((static_cast<unsigned char>(*utf8) & 0xC0) != 0x80) {
                return 0;
            } // Invalid UTF-8 sequence
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(*utf8) & 0x3F);
            ++utf8;
        }
    } else if ((static_cast<unsigned char>(*utf8) & 0xF8) == 0xF0) {
        // 4-byte sequence
        codepoint = static_cast<unsigned char>(*utf8) & 0x07;
        ++utf8;
        for (int i = 0; i < 3; ++i) {
            if ((static_cast<unsigned char>(*utf8) & 0xC0) != 0x80) {
                return 0;
            } // Invalid UTF-8 sequence
            codepoint = (codepoint << 6) | (static_cast<unsigned char>(*utf8) & 0x3F);
            ++utf8;
        }
    } else {
        if (*utf8 != '\0') {
            ++utf8;
        }
        return 0; // Invalid UTF-8 sequence
    }

    return codepoint;
}


// convert UCS-16 string to utf8 string
std::string Unicode::toUtf8String(const wchar_t* str) {
    if (!str) {
        return std::string();
    }

    std::string utf8;
    while (*str) {
        char32_t codepoint;

        // Decode UTF-16 to codepoint
        if (*str >= 0xD800 && *str <= 0xDBFF) { // High surrogate
            char16_t high = *str++;
            if (*str >= 0xDC00 && *str <= 0xDFFF) { // Low surrogate
                char16_t low = *str++;
                codepoint    = 0x10000 + ((high - 0xD800) << 10) + (low - 0xDC00);
            } else {
                return ""; // Invalid UTF-16 sequence
            }
        } else {
            codepoint = char32_t(*str++);
        }
        // Encode codepoint to UTF-8
        if (codepoint <= 0x7F) {
            utf8.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7FF) {
            utf8.push_back(0xC0 | ((codepoint >> 6) & 0x1F));
            utf8.push_back(0x80 | (codepoint & 0x3F));
        } else if (codepoint <= 0xFFFF) {
            utf8.push_back(0xE0 | ((codepoint >> 12) & 0x0F));
            utf8.push_back(0x80 | ((codepoint >> 6) & 0x3F));
            utf8.push_back(0x80 | (codepoint & 0x3F));
        } else if (codepoint <= 0x10FFFF) {
            utf8.push_back(0xF0 | ((codepoint >> 18) & 0x07));
            utf8.push_back(0x80 | ((codepoint >> 12) & 0x3F));
            utf8.push_back(0x80 | ((codepoint >> 6) & 0x3F));
            utf8.push_back(0x80 | (codepoint & 0x3F));
        }
    }
    return utf8;
}

// convert utf8 string to UCS-16 string
std::wstring Unicode::toU16String(const char* utf8String) {
    std::wstring result;
    size_t len = strlen(utf8String);
    if (result.capacity() < len) {
        result.reserve(len);
    }

    while (*utf8String != 0) {
        char32_t codepoint = Unicode::parseNextUtf8(utf8String);
        if (codepoint == 0) {
            codepoint = U'?';
        }

        if (codepoint <= 0xFFFF) {
            // Directly store BMP characters
            result.push_back(static_cast<char16_t>(codepoint));
        } else if (codepoint <= 0x10FFFF) {
            // Convert to surrogate pair
            codepoint -= 0x10000;
            result.push_back(static_cast<char16_t>((codepoint >> 10) + 0xD800)); // High surrogate
            result.push_back(static_cast<char16_t>((codepoint & 0x3FF) + 0xDC00)); // Low surrogate
        } else {
            codepoint = U'?';
        }
    }
    return result;
}



}; // namespace KK