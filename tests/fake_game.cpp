// End-to-end test host, built as "HorizonForbiddenWest.exe". It owns fake
// health/meat values in its own memory, writes a HungerMod.ini that points at
// them, loads mods\HungerMod\HungerMod.dll the way LarrysModLoader does and
// checks what the mod does:
//   - its log and state files are written in its own folder
//   - hunger debuffs cap health, and an empty bar sets health to 0
//   - meat spent by the "game" is detected
//   - a save written to the save folder is recorded in HungerMod_state.ini
// It never takes keyboard focus. Exit code 0 = pass.
#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>

volatile float g_health = 500.0f;
volatile float g_maxHealth = 500.0f;
volatile int g_meat = 7;

static std::wstring Dir() {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p);
    return s.substr(0, s.find_last_of(L'\\'));
}

static unsigned long long Rva(const volatile void* p) {
    return (unsigned long long)((uintptr_t)p - (uintptr_t)GetModuleHandleW(nullptr));
}

static std::string ReadAll(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int wmain() {
    std::wstring dir = Dir();
    std::wstring saves = dir + L"\\saves";
    std::wstring modDir = dir + L"\\mods\\HungerMod";  // the mod's own folder
    CreateDirectoryW(saves.c_str(), nullptr);

    char ini[2048];
    char savesA[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, saves.c_str(), -1, savesA, sizeof(savesA), nullptr, nullptr);
    snprintf(ini, sizeof(ini),
             "[Hunger]\nHoursToEmpty=0.002\nStartDelaySeconds=0\nStartHunger=100\nDecayOnlyWhenFocused=false\nDeathHoldSeconds=2\n"
             "[Debuffs]\nLastBlockSeconds=0.3\n"  // the whole bar lasts 7 s here: slide fast
             "[Crafting]\nGameMeatUseRestorePerMeat=15\n"
             "[Game]\nHealth=HorizonForbiddenWest.exe+%llX\nMaxHealth=HorizonForbiddenWest.exe+%llX\nSaveDirectory=%s\n"
             "[Meat1]\nName=Test Meat\nCount=HorizonForbiddenWest.exe+%llX\nType=int32\n",
             Rva(&g_health), Rva(&g_maxHealth), savesA, Rva(&g_meat));
    {
        std::ofstream f(modDir + L"\\HungerMod.ini", std::ios::binary);
        f << ini;
    }

    for (auto f : {L"\\HungerMod.log", L"\\HungerMod_state.ini"}) DeleteFileW((dir + f).c_str());  // nothing may land here
    DeleteFileW((modDir + L"\\HungerMod.log").c_str());
    DeleteFileW((modDir + L"\\HungerMod_state.ini").c_str());
    HMODULE mod = LoadLibraryExW((modDir + L"\\HungerMod.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mod) { std::printf("FAIL: could not load mods\\HungerMod\\HungerMod.dll (%lu)\n", GetLastError()); return 1; }

    float minHealth = 500.0f;
    bool capped = false, dead = false, heldAtOne = false;
    for (int i = 0; i < 250; ++i) {  // 25 s
        Sleep(100);
        if (i == 20) g_meat = 5;  // the game spends 2 meat (cooking)
        if (i == 30) {            // the game writes a save
            HANDLE h = CreateFileW((saves + L"\\quicksave0.dat").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
            DWORD w;
            WriteFile(h, "save-bytes", 10, &w, nullptr);
            CloseHandle(h);
        }
        float h = g_health;
        if (h < minHealth) minHealth = h;
        if (h < 499.0f && h > 1.0f) capped = true;
        if (h > 0.0f && h <= 2.0f) heldAtOne = true;  // last block: held at 1 HP before death
        if (h <= 0.0f) { dead = true; break; }
        // Regenerate like the game would, so the cap has to keep working.
        if (h > 0.0f && h < 500.0f) g_health = h + 1.0f;
    }
    Sleep(300);

    std::string log = ReadAll(modDir + L"\\HungerMod.log");
    std::string state = ReadAll(modDir + L"\\HungerMod_state.ini");
    bool inModDir = !log.empty() && !state.empty() && GetFileAttributesW((dir + L"\\HungerMod.log").c_str()) == INVALID_FILE_ATTRIBUTES;
    bool meatSeen = log.find("Game used 2 meat") != std::string::npos;
    bool saved = state.find("quicksave0.dat") != std::string::npos;
    bool starvedLogged = log.find("Starved") != std::string::npos;
    // This host has none of the game's code: auto mode must fall back to the ini pointers.
    bool fellBack = log.find("falling back to the ini pointer paths") != std::string::npos;

    std::printf("%s unknown game build falls back to pointer mode\n", fellBack ? "PASS" : "FAIL");
    std::printf("%s health capped by hunger debuffs (min %.1f)\n", capped ? "PASS" : "FAIL", minHealth);
    std::printf("%s last block held health at 1\n", heldAtOne ? "PASS" : "FAIL");
    std::printf("%s starvation set health to 0\n", dead && starvedLogged ? "PASS" : "FAIL");
    std::printf("%s game meat use detected\n", meatSeen ? "PASS" : "FAIL");
    std::printf("%s save recorded in state file\n", saved ? "PASS" : "FAIL");
    std::printf("%s log and state written in mods\\HungerMod\\\n", inModDir ? "PASS" : "FAIL");
    bool ok = inModDir && fellBack && capped && heldAtOne && dead && starvedLogged && meatSeen && saved;
    std::fflush(stdout);
    ExitProcess(ok ? 0 : 1);  // never FreeLibrary: the mod thread is still running
}
