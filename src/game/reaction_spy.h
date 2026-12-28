#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hunger {

// Diagnostic only ([Debug] SpyReactions): watches the game's own hit reaction,
// stagger and contextual speech calls and records their arguments, so the
// resources Aloy uses when she is really hurt can be found. It changes nothing:
// every hook calls the original function with the same arguments.
// Hooks only functions whose first bytes match game 1.5.80.0.
bool InstallReactionSpy(const uint8_t* imageBase, void* (*getLocalPlayer)(int), std::wstring* report);
// Formatted records since the last call (called from the mod thread).
std::vector<std::wstring> DrainReactionSpy();

}  // namespace hunger
