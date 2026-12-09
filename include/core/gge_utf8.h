#pragma once
#include <string>
#include <vector>
#include <cstdint>

inline void UTF8SplitInto(const std::string& s, std::vector<std::string>& out) {
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char lead = (unsigned char)s[i];
        int len;
        if      ((lead & 0x80) == 0x00) len = 1;
        else if ((lead & 0xE0) == 0xC0) len = 2;
        else if ((lead & 0xF0) == 0xE0) len = 3;
        else if ((lead & 0xF8) == 0xF0) len = 4;
        else { ++i; continue; }

        if (i + len > n) break;
        out.emplace_back(s.substr(i, len));
        i += len;
    }
}