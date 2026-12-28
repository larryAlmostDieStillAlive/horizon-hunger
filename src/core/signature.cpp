#include "core/signature.h"

#include <cstring>
#include <sstream>

namespace hunger {

bool ParsePattern(const std::string& text, std::vector<int>* out) {
    std::vector<int> bytes;
    std::istringstream in(text);
    std::string tok;
    bool any = false;
    while (in >> tok) {
        if (tok == "?" || tok == "??") {
            bytes.push_back(-1);
            continue;
        }
        if (tok.size() != 2) return false;
        char* end = nullptr;
        long v = std::strtol(tok.c_str(), &end, 16);
        if (*end != '\0') return false;
        bytes.push_back((int)v);
        any = true;
    }
    if (!any) return false;
    *out = std::move(bytes);
    return true;
}

std::vector<size_t> FindPattern(const uint8_t* data, size_t size, const std::vector<int>& pattern, size_t maxHits) {
    std::vector<size_t> hits;
    if (!data || pattern.empty() || pattern.size() > size) return hits;
    // Anchor on the first concrete byte so memchr does the heavy lifting.
    size_t anchor = 0;
    while (anchor < pattern.size() && pattern[anchor] < 0) ++anchor;
    if (anchor == pattern.size()) return hits;
    const uint8_t first = (uint8_t)pattern[anchor];
    const size_t last = size - pattern.size();  // last valid start
    size_t pos = 0;
    while (pos <= last) {
        const void* found = std::memchr(data + pos + anchor, first, last - pos + 1);
        if (!found) break;
        size_t start = (size_t)((const uint8_t*)found - data) - anchor;
        bool ok = true;
        for (size_t k = 0; k < pattern.size(); ++k) {
            if (pattern[k] >= 0 && data[start + k] != (uint8_t)pattern[k]) { ok = false; break; }
        }
        if (ok) {
            hits.push_back(start);
            if (hits.size() >= maxHits) break;
        }
        pos = start + 1;
    }
    return hits;
}

}  // namespace hunger
