#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace krkr::web {
// Only conventional single-face CFF OpenType files with the complete name
// table in the prefix qualify. All other layouts go through FreeType.
struct FontNames {
    std::u16string family;
    std::vector<std::u16string> localized;
};

inline FontNames ReadFontNames(const uint8_t *data, size_t length,
                               size_t fileSize) {
    auto u16 = [&](size_t pos) -> unsigned {
        return (unsigned(data[pos]) << 8) | data[pos + 1];
    };
    auto u32 = [&](size_t pos) -> uint32_t {
        return (uint32_t(u16(pos)) << 16) | u16(pos + 2);
    };
    if(length < 12 || fileSize < length || u32(0) != 0x4f54544f) // OTTO
        return {};
    const unsigned tables = u16(4);
    if(tables > (length - 12) / 16)
        return {};
    size_t start = 0, size = 0;
    bool cff = false;
    for(unsigned i = 0; i < tables; ++i) {
        const size_t p = 12 + 16 * i;
        const auto offset = u32(p + 8), bytes = u32(p + 12);
        if(offset > fileSize || bytes > fileSize - offset)
            return {};
        if(u32(p) == 0x43464620 && bytes) // CFF
            cff = true;
        if(u32(p) == 0x6e616d65) { // name
            start = offset;
            size = bytes;
        }
    }
    if(!cff || start < 12 + 16 * tables || start > length ||
       size > length - start || size < 6 || u16(start) != 0)
        return {};

    const unsigned records = u16(start + 2), strings = u16(start + 4);
    if(strings > size || strings < 6 + records * 12)
        return {};
    FontNames result;
    std::u16string preferred;
    for(unsigned i = 0; i < records; ++i) {
        const size_t p = start + 6 + 12 * i;
        if(u16(p) != 3 || u16(p + 2) != 1) // Windows Unicode BMP
            continue;
        const auto lang = u16(p + 4), id = u16(p + 6);
        if(id == 21) // WWS family selection depends on OS/2 flags
            return {};
        if(id != 1 && id != 16)
            continue;
        const unsigned n = u16(p + 8), off = strings + u16(p + 10);
        if(!n || n % 2 || off > size || n > size - off)
            return {};
        std::u16string value;
        for(unsigned j = 0; j < n; j += 2) {
            const auto c = u16(start + off + j);
            if(!c || (c >= 0xd800 && c <= 0xdfff))
                return {};
            value.push_back(static_cast<char16_t>(c));
        }
        if(lang == 0x0409) {
            (id == 16 ? preferred : result.family) = value;
        } else if(id == 1) {
            // Match TVPInternalEnumFonts' CJK aliases.
            switch(lang) {
                case 0x0411: case 0x0004: case 0x0404: case 0x0804:
                case 0x0c04: case 0x1004: case 0x0412: case 0x0812:
                    result.localized.push_back(value);
            }
        }
    }
    if(!preferred.empty())
        result.family = preferred;
    if(result.localized.empty() || result.family.empty())
        return {};
    return result;
}
} // namespace krkr::web
