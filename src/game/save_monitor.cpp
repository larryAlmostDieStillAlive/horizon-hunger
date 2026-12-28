#include "game/save_monitor.h"

#include <windows.h>
#include <shlobj.h>

#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cwctype>
#include <map>
#include <mutex>
#include <thread>

#include "game/log.h"

namespace hunger {
namespace {

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
    return s;
}

std::wstring StripSlash(std::wstring s) {
    while (!s.empty() && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}

// ---- shared state ----
std::wstring g_saveDir;  // lower-case, no trailing slash
std::mutex g_eventsMu;
std::vector<SaveEvent> g_events;
std::map<std::wstring, std::chrono::steady_clock::time_point> g_dirtyWrites;  // guarded by g_eventsMu

// Bytes read from one save over several opens in a row (see UntrackOnClose).
struct Pieces {
    uint64_t requested = 0;
    std::chrono::steady_clock::time_point last{};
};
constexpr auto kPieceGap = std::chrono::seconds(2);
std::map<std::wstring, Pieces> g_pieces;  // guarded by g_eventsMu

void PushEvent(SaveEvent ev) {
    std::lock_guard<std::mutex> lock(g_eventsMu);
    g_events.push_back(std::move(ev));
}

// ---- tracked read handles ----
struct Tracked {
    HANDLE handle = nullptr;
    wchar_t name[64] = {};
    uint64_t size = 0;
    uint64_t requested = 0;
    bool mapped = false;
};
constexpr int kMaxTracked = 32;
Tracked g_tracked[kMaxTracked];
SRWLOCK g_trackLock = SRWLOCK_INIT;
std::atomic<int> g_trackedCount{0};

void TrackHandle(HANDLE h, const std::wstring& name) {
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size)) return;
    AcquireSRWLockExclusive(&g_trackLock);
    for (auto& t : g_tracked) {
        if (t.handle) continue;
        t.handle = h;
        wcsncpy_s(t.name, name.c_str(), _TRUNCATE);
        t.size = (uint64_t)size.QuadPart;
        t.requested = 0;
        t.mapped = false;
        g_trackedCount.fetch_add(1);
        break;
    }
    ReleaseSRWLockExclusive(&g_trackLock);
}

void AddRequested(HANDLE h, uint64_t bytes, bool mapped) {
    if (g_trackedCount.load(std::memory_order_relaxed) == 0) return;
    AcquireSRWLockExclusive(&g_trackLock);
    for (auto& t : g_tracked) {
        if (t.handle != h) continue;
        t.requested += bytes;
        t.mapped = t.mapped || mapped;
        break;
    }
    ReleaseSRWLockExclusive(&g_trackLock);
}

void UntrackOnClose(HANDLE h) {
    if (g_trackedCount.load(std::memory_order_relaxed) == 0) return;
    Tracked found{};
    bool hit = false;
    AcquireSRWLockExclusive(&g_trackLock);
    for (auto& t : g_tracked) {
        if (t.handle != h) continue;
        found = t;
        t = Tracked{};
        g_trackedCount.fetch_sub(1);
        hit = true;
        break;
    }
    ReleaseSRWLockExclusive(&g_trackLock);
    if (!hit) return;
    bool fullRead = found.mapped || (found.size > 0 && found.requested * 2 >= found.size);
    // Game 1.5 loads a save in 256 KB pieces, one open each: add up the pieces
    // of opens that follow each other. The save list reads ~96 KB per file.
    uint64_t pieces = 0;
    if (!fullRead && found.size > 0) {
        auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(g_eventsMu);
        Pieces& p = g_pieces[found.name];
        if (now - p.last > kPieceGap) p.requested = 0;
        p.requested += found.requested;
        p.last = now;
        pieces = p.requested;
        if (pieces * 10 >= found.size * 9) {
            fullRead = true;
            g_pieces.erase(found.name);
        }
    } else if (fullRead) {
        std::lock_guard<std::mutex> lock(g_eventsMu);
        g_pieces.erase(found.name);
    }
    Log(L"Save read closed: %s (%llu of %llu bytes requested%s, %llu in pieces) -> %s", found.name, found.requested,
        found.size, found.mapped ? L", mapped" : L"", pieces, fullRead ? L"LOAD" : L"ignored (partial read)");
    if (fullRead) {
        std::wstring path = g_saveDir + L"\\" + found.name;
        PushEvent({SaveEvent::Kind::Loaded, found.name, FileLastWriteTime(path)});
    }
}

// Returns the lower-case file name when `path` is a save in the save folder.
bool MatchSavePath(LPCWSTR path, std::wstring* nameOut) {
    if (!path || g_saveDir.empty()) return false;
    size_t len = wcslen(path);
    if (len < 4 || _wcsicmp(path + len - 4, L".dat") != 0) return false;  // cheap filter first
    wchar_t full[MAX_PATH * 2];
    wchar_t* filePart = nullptr;
    DWORD n = GetFullPathNameW(path, (DWORD)std::size(full), full, &filePart);
    if (n == 0 || n >= std::size(full) || !filePart) return false;
    std::wstring name = Lower(filePart);
    std::wstring dir = Lower(StripSlash(std::wstring(full, filePart - full)));
    if (dir.rfind(L"\\\\?\\", 0) == 0) dir = dir.substr(4);
    if (dir != g_saveDir || !SaveMonitor::IsSaveFileName(name)) return false;
    *nameOut = name;
    return true;
}

bool IsReadOnlyAccess(DWORD access) {
    bool read = (access & (GENERIC_READ | FILE_READ_DATA | GENERIC_ALL)) != 0;
    bool write = (access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA | GENERIC_ALL)) != 0;
    return read && !write;
}

// ---- hooks ----
using CreateFileW_t = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
using CreateFile2_t = HANDLE(WINAPI*)(LPCWSTR, DWORD, DWORD, DWORD, LPCREATEFILE2_EXTENDED_PARAMETERS);
using ReadFile_t = BOOL(WINAPI*)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
using ReadFileEx_t = BOOL(WINAPI*)(HANDLE, LPVOID, DWORD, LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE);
using CloseHandle_t = BOOL(WINAPI*)(HANDLE);
using CreateFileMappingW_t = HANDLE(WINAPI*)(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR);

CreateFileW_t o_CreateFileW = nullptr;
CreateFile2_t o_CreateFile2 = nullptr;
ReadFile_t o_ReadFile = nullptr;
ReadFileEx_t o_ReadFileEx = nullptr;
CloseHandle_t o_CloseHandle = nullptr;
CreateFileMappingW_t o_CreateFileMappingW = nullptr;
bool g_hooksInstalled = false;

void MaybeTrack(HANDLE h, LPCWSTR path, DWORD access) {
    if (h == INVALID_HANDLE_VALUE || !IsReadOnlyAccess(access)) return;
    DWORD err = GetLastError();  // keep the caller's last-error intact
    std::wstring name;
    if (MatchSavePath(path, &name)) {
        TrackHandle(h, name);
        Log(L"Save opened for read: %s", name.c_str());
    }
    SetLastError(err);
}

HANDLE WINAPI Hook_CreateFileW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                               DWORD flags, HANDLE tmpl) {
    HANDLE h = o_CreateFileW(path, access, share, sa, disp, flags, tmpl);
    MaybeTrack(h, path, access);
    return h;
}

HANDLE WINAPI Hook_CreateFile2(LPCWSTR path, DWORD access, DWORD share, DWORD disp,
                               LPCREATEFILE2_EXTENDED_PARAMETERS params) {
    HANDLE h = o_CreateFile2(path, access, share, disp, params);
    MaybeTrack(h, path, access);
    return h;
}

BOOL WINAPI Hook_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD read, LPOVERLAPPED ov) {
    AddRequested(h, n, false);
    return o_ReadFile(h, buf, n, read, ov);
}

BOOL WINAPI Hook_ReadFileEx(HANDLE h, LPVOID buf, DWORD n, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE cb) {
    AddRequested(h, n, false);
    return o_ReadFileEx(h, buf, n, ov, cb);
}

HANDLE WINAPI Hook_CreateFileMappingW(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect, DWORD hi, DWORD lo,
                                      LPCWSTR name) {
    AddRequested(file, 0, true);
    return o_CreateFileMappingW(file, sa, protect, hi, lo, name);
}

BOOL WINAPI Hook_CloseHandle(HANDLE h) {
    if (g_trackedCount.load(std::memory_order_relaxed) != 0) {
        DWORD err = GetLastError();
        UntrackOnClose(h);
        SetLastError(err);
    }
    return o_CloseHandle(h);
}

template <typename T>
bool HookApi(const wchar_t* module, const char* proc, void* detour, T* original) {
    MH_STATUS s = MH_CreateHookApi(module, proc, detour, reinterpret_cast<LPVOID*>(original));
    if (s != MH_OK) {
        Log(L"Hook %s!%S failed: %S", module, proc, MH_StatusToString(s));
        return false;
    }
    return true;
}

// ---- directory watcher ----
// Heap-allocated: a joinable global std::thread would std::terminate at game exit.
std::thread* g_watcher = nullptr;
HANDLE g_stopEvent = nullptr;

void WatcherThread(std::wstring dir) {
    HANDLE hDir = CreateFileW(dir.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
    if (hDir == INVALID_HANDLE_VALUE) {
        Log(L"Save folder watcher failed to open %s (error %lu)", dir.c_str(), GetLastError());
        return;
    }
    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    alignas(DWORD) BYTE buffer[16384];
    for (;;) {
        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        ResetEvent(ioEvent);
        if (!ReadDirectoryChangesW(hDir, buffer, sizeof(buffer), FALSE,
                                   FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE,
                                   nullptr, &ov, nullptr)) {
            Log(L"ReadDirectoryChangesW failed (error %lu)", GetLastError());
            break;
        }
        HANDLE waits[2] = {ioEvent, g_stopEvent};
        DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (w != WAIT_OBJECT_0) {
            CancelIoEx(hDir, &ov);
            DWORD dummy;
            GetOverlappedResult(hDir, &ov, &dummy, TRUE);
            break;
        }
        DWORD bytes = 0;
        if (!GetOverlappedResult(hDir, &ov, &bytes, FALSE) || bytes == 0) continue;
        auto now = std::chrono::steady_clock::now();
        BYTE* p = buffer;
        for (;;) {
            auto* info = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(p);
            std::wstring name = Lower(std::wstring(info->FileName, info->FileNameLength / sizeof(wchar_t)));
            bool written = info->Action == FILE_ACTION_ADDED || info->Action == FILE_ACTION_MODIFIED ||
                           info->Action == FILE_ACTION_RENAMED_NEW_NAME;
            if (written && SaveMonitor::IsSaveFileName(name)) {
                std::lock_guard<std::mutex> lock(g_eventsMu);
                g_dirtyWrites[name] = now;
            }
            if (!info->NextEntryOffset) break;
            p += info->NextEntryOffset;
        }
    }
    CloseHandle(ioEvent);
    CloseHandle(hDir);
}

}  // namespace

bool SaveMonitor::IsSaveFileName(const std::wstring& n) {
    if (n.size() < 5 || n.compare(n.size() - 4, 4, L".dat") != 0) return false;
    if (n == L"profile.dat") return false;
    return n.find(L'\\') == std::wstring::npos && n.find(L'/') == std::wstring::npos;
}

uint64_t FileLastWriteTime(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return 0;
    return ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
}

std::wstring DetectSaveDirectory() {
    PWSTR docs = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs))) return {};
    std::wstring base = std::wstring(docs) + L"\\Horizon Forbidden West Complete Edition";
    CoTaskMemFree(docs);
    std::wstring best;
    uint64_t bestTime = 0;
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((base + L"\\*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return {};
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        std::wstring dir = base + L"\\" + fd.cFileName;
        uint64_t t = FileLastWriteTime(dir + L"\\profile.dat");
        if (t > bestTime) { bestTime = t; best = dir; }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    return best;
}

bool SaveMonitor::Start(const std::wstring& saveDir, bool installHooks, std::wstring* error) {
    g_saveDir = Lower(StripSlash(saveDir));
    if (g_saveDir.empty()) { if (error) *error = L"save directory is empty"; return false; }

    g_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_watcher = new std::thread(WatcherThread, saveDir);

    if (installHooks) {
        MH_STATUS s = MH_Initialize();
        if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) {
            if (error) *error = L"MinHook init failed";
            return false;
        }
        bool ok = HookApi(L"kernelbase.dll", "CreateFileW", (void*)&Hook_CreateFileW, &o_CreateFileW) &&
                  HookApi(L"kernelbase.dll", "CreateFile2", (void*)&Hook_CreateFile2, &o_CreateFile2) &&
                  HookApi(L"kernelbase.dll", "ReadFile", (void*)&Hook_ReadFile, &o_ReadFile) &&
                  HookApi(L"kernelbase.dll", "ReadFileEx", (void*)&Hook_ReadFileEx, &o_ReadFileEx) &&
                  HookApi(L"kernelbase.dll", "CreateFileMappingW", (void*)&Hook_CreateFileMappingW, &o_CreateFileMappingW) &&
                  HookApi(L"kernelbase.dll", "CloseHandle", (void*)&Hook_CloseHandle, &o_CloseHandle);
        if (!ok || MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
            MH_Uninitialize();
            if (error) *error = L"could not hook file APIs (save loads will not be detected)";
            return false;
        }
        g_hooksInstalled = true;
    }
    return true;
}

void SaveMonitor::Stop() {
    if (g_hooksInstalled) {
        MH_DisableHook(MH_ALL_HOOKS);
        MH_Uninitialize();  // removes every hook (MH_RemoveHook takes one target only)
        g_hooksInstalled = false;
    }
    if (g_stopEvent) SetEvent(g_stopEvent);
    if (g_watcher && g_watcher->joinable()) g_watcher->join();
    delete g_watcher;
    g_watcher = nullptr;
    if (g_stopEvent) { CloseHandle(g_stopEvent); g_stopEvent = nullptr; }
}

std::vector<SaveEvent> SaveMonitor::Drain() {
    // A save is reported once its file has been quiet for a moment.
    constexpr auto kQuiet = std::chrono::milliseconds(1500);
    auto now = std::chrono::steady_clock::now();
    std::vector<SaveEvent> out;
    std::lock_guard<std::mutex> lock(g_eventsMu);
    for (auto it = g_dirtyWrites.begin(); it != g_dirtyWrites.end();) {
        if (now - it->second < kQuiet) { ++it; continue; }
        uint64_t t = FileLastWriteTime(g_saveDir + L"\\" + it->first);
        if (t) out.push_back({SaveEvent::Kind::Written, it->first, t});
        it = g_dirtyWrites.erase(it);
    }
    out.insert(out.end(), g_events.begin(), g_events.end());
    g_events.clear();
    return out;
}

}  // namespace hunger
