#include "game/memory.h"

#include <windows.h>

#include <cmath>
#include <cstring>

namespace hunger {
namespace {

// Kept free of C++ objects so __try can be used.
bool GuardedCopy(void* dst, const void* src, size_t size) {
    __try {
        memcpy(dst, src, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool PlausibleUserAddress(uintptr_t a) { return a >= 0x10000 && a < 0x00007FFFFFFF0000ull; }

size_t SizeOf(ValueType t) {
    switch (t) {
        case ValueType::Float: return 4;
        case ValueType::Double: return 8;
        case ValueType::Int32: return 4;
        case ValueType::Int16: return 2;
    }
    return 4;
}

}  // namespace

bool SafeRead(uintptr_t address, void* out, size_t size) {
    if (!PlausibleUserAddress(address)) return false;
    return GuardedCopy(out, reinterpret_cast<const void*>(address), size);
}

bool SafeWrite(uintptr_t address, const void* in, size_t size) {
    if (!PlausibleUserAddress(address)) return false;
    return GuardedCopy(reinterpret_cast<void*>(address), in, size);
}

uintptr_t ResolveChain(const PointerChain& chain) {
    if (!chain.configured) return 0;
    uintptr_t addr = 0;
    if (chain.module.empty()) {
        addr = (uintptr_t)chain.base;
    } else {
        HMODULE mod = GetModuleHandleW(chain.module.c_str());
        if (!mod) return 0;
        addr = (uintptr_t)mod + (uintptr_t)chain.base;
    }
    for (int64_t off : chain.offsets) {
        uintptr_t next = 0;
        if (!SafeRead(addr, &next, sizeof(next))) return 0;
        addr = next + (uintptr_t)off;
    }
    return PlausibleUserAddress(addr) ? addr : 0;
}

std::optional<double> ReadValue(const PointerChain& chain, ValueType type) {
    uintptr_t a = ResolveChain(chain);
    if (!a) return std::nullopt;
    unsigned char buf[8] = {};
    if (!SafeRead(a, buf, SizeOf(type))) return std::nullopt;
    double v = 0;
    switch (type) {
        case ValueType::Float: { float f; memcpy(&f, buf, 4); v = f; break; }
        case ValueType::Double: { memcpy(&v, buf, 8); break; }
        case ValueType::Int32: { int32_t i; memcpy(&i, buf, 4); v = i; break; }
        case ValueType::Int16: { int16_t i; memcpy(&i, buf, 2); v = i; break; }
    }
    if (!std::isfinite(v)) return std::nullopt;
    return v;
}

bool WriteValue(const PointerChain& chain, ValueType type, double value) {
    uintptr_t a = ResolveChain(chain);
    if (!a) return false;
    unsigned char buf[8] = {};
    switch (type) {
        case ValueType::Float: { float f = (float)value; memcpy(buf, &f, 4); break; }
        case ValueType::Double: { memcpy(buf, &value, 8); break; }
        case ValueType::Int32: { int32_t i = (int32_t)std::lround(value); memcpy(buf, &i, 4); break; }
        case ValueType::Int16: { int16_t i = (int16_t)std::lround(value); memcpy(buf, &i, 2); break; }
    }
    return SafeWrite(a, buf, SizeOf(type));
}

}  // namespace hunger
