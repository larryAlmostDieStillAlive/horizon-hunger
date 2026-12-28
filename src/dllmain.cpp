// HungerMod.dll: LarrysModLoader loads it from mods\HungerMod\. Loading it starts
// the mod thread; the mod's files (ini, log, state) live next to this DLL.
#include <windows.h>

#include "mod.h"

namespace {

bool IsGameProcess() {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n) return false;
    const wchar_t* name = wcsrchr(path, L'\\');
    name = name ? name + 1 : path;
    return _wcsicmp(name, L"HorizonForbiddenWest.exe") == 0;
}

DWORD WINAPI ModThread(LPVOID self) {
    hunger::RunMod(static_cast<HMODULE>(self));
    return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        if (!IsGameProcess()) return TRUE;  // only ever runs inside the game
        // Never do real work under the loader lock: start a thread instead.
        HANDLE t = CreateThread(nullptr, 0, ModThread, module, 0, nullptr);
        if (t) CloseHandle(t);
    } else if (reason == DLL_PROCESS_DETACH && reserved == nullptr) {
        hunger::RequestStop();
    }
    return TRUE;
}
