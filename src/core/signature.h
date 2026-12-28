#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hunger {

// Parses a byte pattern such as "48 8B 0D ? ? ? ? 48 85 C9" ("?" or "??" is a
// wildcard, stored as -1). Returns false on malformed input or an all-wildcard pattern.
bool ParsePattern(const std::string& text, std::vector<int>* out);

// Offsets of every match (at most maxHits) inside data[0, size).
std::vector<size_t> FindPattern(const uint8_t* data, size_t size, const std::vector<int>& pattern,
                                size_t maxHits = 8);

// Target of a RIP-relative operand: the int32 at insn+dispOffset is relative to
// the end of the instruction (insn + insnLength).
inline const uint8_t* RipTarget(const uint8_t* insn, int dispOffset, int insnLength) {
    int32_t rel;
    const uint8_t* p = insn + dispOffset;
    rel = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
    return insn + insnLength + rel;
}

}  // namespace hunger
