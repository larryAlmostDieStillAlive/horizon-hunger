// Integration test: real file APIs through the installed hooks, in a temp folder.
#include <windows.h>

#include <string>
#include <thread>
#include <vector>

#include "game/log.h"
#include "game/save_monitor.h"
#include "test_main.h"

using namespace hunger;

namespace {

std::wstring MakeTempSaveDir() {
    wchar_t buf[MAX_PATH];
    GetTempPathW(MAX_PATH, buf);
    std::wstring dir = std::wstring(buf) + L"hungermod_savemon_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

void WriteBytes(const std::wstring& path, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    std::vector<char> data(size, 'x');
    DWORD w;
    WriteFile(h, data.data(), (DWORD)data.size(), &w, nullptr);
    CloseHandle(h);
}

void ReadBytes(const std::wstring& path, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    std::vector<char> data(size);
    DWORD r;
    ReadFile(h, data.data(), (DWORD)data.size(), &r, nullptr);
    CloseHandle(h);
}

// One open, seek, read, close: how game version 1.5 loads a save, in pieces.
void ReadChunk(const std::wstring& path, long offset, size_t size) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    SetFilePointer(h, offset, nullptr, FILE_BEGIN);
    std::vector<char> data(size);
    DWORD r;
    ReadFile(h, data.data(), (DWORD)data.size(), &r, nullptr);
    CloseHandle(h);
}

std::vector<SaveEvent> DrainFor(SaveMonitor& m, int ms) {
    std::vector<SaveEvent> all;
    for (int t = 0; t < ms; t += 100) {
        auto ev = m.Drain();
        all.insert(all.end(), ev.begin(), ev.end());
        Sleep(100);
    }
    return all;
}

int Count(const std::vector<SaveEvent>& evs, SaveEvent::Kind k, const wchar_t* name) {
    int n = 0;
    for (auto& e : evs) n += (e.kind == k && e.name == name) ? 1 : 0;
    return n;
}

}  // namespace

TEST(save_written_and_full_load_are_reported) {
    std::wstring dir = MakeTempSaveDir();
    SaveMonitor mon;
    std::wstring err;
    CHECK(mon.Start(dir, true, &err));

    WriteBytes(dir + L"\\QuickSave0.dat", 200000);
    WriteBytes(dir + L"\\profile.dat", 1000);
    auto evs = DrainFor(mon, 2500);
    CHECK(Count(evs, SaveEvent::Kind::Written, L"quicksave0.dat") == 1);
    CHECK(Count(evs, SaveEvent::Kind::Written, L"profile.dat") == 0);
    for (auto& e : evs)
        if (e.name == L"quicksave0.dat") CHECK(e.fileTime == FileLastWriteTime(dir + L"\\quicksave0.dat"));

    ReadBytes(dir + L"\\quicksave0.dat", 300);  // save list header read
    evs = DrainFor(mon, 300);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"quicksave0.dat") == 0);

    ReadBytes(dir + L"\\quicksave0.dat", 200000);  // real load
    evs = DrainFor(mon, 300);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"quicksave0.dat") == 1);
    CHECK(Count(evs, SaveEvent::Kind::Written, L"quicksave0.dat") == 0);  // reading is not saving

    ReadBytes(dir + L"\\profile.dat", 1000);
    evs = DrainFor(mon, 300);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"profile.dat") == 0);

    mon.Stop();
    DeleteFileW((dir + L"\\quicksave0.dat").c_str());
    DeleteFileW((dir + L"\\profile.dat").c_str());
    RemoveDirectoryW(dir.c_str());
}

TEST(load_read_in_pieces_across_opens_is_reported_once) {
    std::wstring dir = MakeTempSaveDir();
    SaveMonitor mon;
    std::wstring err;
    CHECK(mon.Start(dir, true, &err));
    WriteBytes(dir + L"\\courtesysave0.dat", 600000);
    WriteBytes(dir + L"\\autosave0.dat", 300000);
    DrainFor(mon, 1500);

    // Save list: 3 x 32 KB from every save, never a load (even the smallest one).
    for (int i = 0; i < 3; ++i) {
        ReadChunk(dir + L"\\courtesysave0.dat", i * 32768, 32768);
        ReadChunk(dir + L"\\autosave0.dat", i * 32768, 32768);
    }
    auto evs = DrainFor(mon, 300);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"courtesysave0.dat") == 0);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"autosave0.dat") == 0);

    // Real load: the whole file in 256 KB pieces, one open each.
    for (long off = 0; off < 600000; off += 262144) ReadChunk(dir + L"\\courtesysave0.dat", off, 262144);
    evs = DrainFor(mon, 300);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"courtesysave0.dat") == 1);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"autosave0.dat") == 0);

    // Pieces far apart in time do not add up.
    Sleep(2500);
    ReadChunk(dir + L"\\autosave0.dat", 0, 100000);
    Sleep(2500);
    ReadChunk(dir + L"\\autosave0.dat", 100000, 100000);
    evs = DrainFor(mon, 300);
    CHECK(Count(evs, SaveEvent::Kind::Loaded, L"autosave0.dat") == 0);

    mon.Stop();
    DeleteFileW((dir + L"\\courtesysave0.dat").c_str());
    DeleteFileW((dir + L"\\autosave0.dat").c_str());
    RemoveDirectoryW(dir.c_str());
}

int main() {
    int failedCases = 0;
    for (auto& c : t::Registry()) {
        int before = t::Failures();
        c.fn();
        bool ok = t::Failures() == before;
        if (!ok) ++failedCases;
        std::printf("%s %s\n", ok ? "[ OK ]" : "[FAIL]", c.name);
    }
    std::printf("\n%zu tests, %d failed\n", t::Registry().size(), failedCases);
    return failedCases == 0 ? 0 : 1;
}
