// c++ -std=c++17 tests/web/font_names_test.cpp -o font_names_test
#include "../../cpp/core/environ/web/FontNames.h"
#include <cassert>

int main() {
    using krkr::web::ReadFontNames;
    // OTTO directory and a format-0 name table with English family,
    // preferred family and Japanese localized family.
    std::vector<uint8_t> bytes{
        'O','T','T','O', 0,2, 0,0,0,0,0,0,
        'C','F','F',' ', 0,0,0,0, 0,0,1,0, 0,0,1,0,
        'n','a','m','e', 0,0,0,0, 0,0,0,44, 0,0,0,48,
        0,0, 0,3, 0,42,
        0,3, 0,1, 4,9,  0,1,  0,2, 0,0,
        0,3, 0,1, 4,9,  0,16, 0,2, 0,2,
        0,3, 0,1, 4,17, 0,1,  0,2, 0,4,
        0,'A', 0,'B', 0x65,0xe5
    };
    const auto parse = [&]() {
        return ReadFontNames(bytes.data(), bytes.size(), 512);
    };
    const auto names = parse();
    assert(names.family == u"B" && names.localized.size() == 1);
    assert(names.localized.front() == u"日");
    for(size_t n = 0; n < bytes.size(); ++n)
        assert(ReadFontNames(bytes.data(), n, 512).family.empty());
    assert(ReadFontNames(bytes.data(), bytes.size(), 40).family.empty());
    for(const auto index : { 46, 48, 58, 82 }) {
        // Corrupt record count, string base or string length.
        const auto previous = bytes[index];
        bytes[index] = 255;
        assert(parse().family.empty());
        bytes[index] = previous;
    }
    bytes[67] = 2; // no preferred family
    assert(parse().family == u"A");
    bytes[85] = 5; // name extends beyond the table
    assert(parse().family.empty());
    bytes[85] = 4;
    bytes[36] = 255; // out-of-bounds table offset
    assert(parse().family.empty());
    bytes[36] = 0;
    bytes[0] = 't'; // not an OpenType CFF file
    assert(parse().family.empty());
}
