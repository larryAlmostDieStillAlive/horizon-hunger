#pragma once

#include <cstdint>
#include <optional>

#include "core/config.h"

namespace hunger {

// Reads/writes that never crash the game on a bad address (SEH guarded).
bool SafeRead(uintptr_t address, void* out, size_t size);
bool SafeWrite(uintptr_t address, const void* in, size_t size);

// Follows a Cheat Engine pointer path. Returns 0 when any step is unreadable.
uintptr_t ResolveChain(const PointerChain& chain);

std::optional<double> ReadValue(const PointerChain& chain, ValueType type);
bool WriteValue(const PointerChain& chain, ValueType type, double value);

}  // namespace hunger
