#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hunger {

struct SaveEvent {
    enum class Kind { Written, Loaded };
    Kind kind;
    std::wstring name;    // lower-case file name, e.g. "quicksave0.dat"
    uint64_t fileTime;    // last write time (FILETIME as integer)
};

// Watches the game's save folder.
//  - Written: a *.dat was created/modified (directory watcher, debounced).
//  - Loaded: the game read most of a *.dat (file API hooks). Reads of a small
//    part (save list thumbnails/headers) are ignored.
// profile.dat is never reported.
class SaveMonitor {
public:
    bool Start(const std::wstring& saveDir, bool installHooks, std::wstring* error);
    void Stop();

    // Returns events in order; call regularly from one thread.
    std::vector<SaveEvent> Drain();

    static bool IsSaveFileName(const std::wstring& lowerName);
};

// Finds Documents\Horizon Forbidden West Complete Edition\<id> (the folder that
// holds profile.dat and was used most recently).
std::wstring DetectSaveDirectory();

uint64_t FileLastWriteTime(const std::wstring& path);

}  // namespace hunger
