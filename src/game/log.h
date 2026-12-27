#pragma once

#include <string>

namespace hunger {

// Thread-safe line logger (HungerMod.log next to the DLL). Truncated on start.
void LogOpen(const std::wstring& path);
void Log(const wchar_t* fmt, ...);

}  // namespace hunger
