#include "game/log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace hunger {
namespace {
std::mutex g_mu;
FILE* g_file = nullptr;
}  // namespace

void LogOpen(const std::wstring& path) {
    std::lock_guard<std::mutex> lock(g_mu);
    if (g_file) fclose(g_file);
    g_file = _wfsopen(path.c_str(), L"w, ccs=UTF-8", _SH_DENYWR);
}

void Log(const wchar_t* fmt, ...) {
    wchar_t msg[2048];
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(msg, _TRUNCATE, fmt, args);
    va_end(args);
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::lock_guard<std::mutex> lock(g_mu);
    if (!g_file) return;
    fwprintf(g_file, L"[%02d:%02d:%02d.%03d] %s\n", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, msg);
    fflush(g_file);
}

}  // namespace hunger
