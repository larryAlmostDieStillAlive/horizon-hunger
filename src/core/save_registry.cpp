#include "core/save_registry.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <sstream>

#include "core/config.h"

namespace hunger {

std::wstring SaveRegistry::NormalizeName(const std::wstring& name) {
    size_t slash = name.find_last_of(L"\\/");
    std::wstring n = slash == std::wstring::npos ? name : name.substr(slash + 1);
    std::transform(n.begin(), n.end(), n.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
    return n;
}

bool SaveRegistry::Load() {
    bool ok = false;
    std::wstring text = ReadTextFileUtf8(path_, &ok);
    if (!ok) return false;
    std::lock_guard<std::mutex> lock(mu_);
    entries_.clear();
    std::wistringstream in(text);
    std::wstring line;
    std::wstring current;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == L';') continue;
        if (line.front() == L'[' && line.back() == L']') {
            current = line.substr(1, line.size() - 2);
            continue;
        }
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = line.substr(0, eq);
        std::wstring value = line.substr(eq + 1);
        if (current == L"Global") {
            if (key == L"ObservedMaxHealth") observedMaxHealth_ = _wtof(value.c_str());
        } else if (current.rfind(L"save:", 0) == 0) {
            Entry& e = entries_[NormalizeName(current.substr(5))];
            if (key == L"Hunger") e.state.hunger = _wtof(value.c_str());
            else if (key == L"Sickness") e.state.sickness = _wtof(value.c_str());
            else if (key == L"Disease") e.state.disease = value;
            else if (key == L"FileTime") e.fileTime = _wcstoui64(value.c_str(), nullptr, 10);
        }
    }
    return true;
}

bool SaveRegistry::Store() const {
    std::wostringstream out;
    {
        std::lock_guard<std::mutex> lock(mu_);
        out << L"; HungerMod state. Hunger per game save file. Safe to delete (resets hunger).\n";
        out << L"[Global]\nObservedMaxHealth=" << observedMaxHealth_ << L"\n";
        for (const auto& [name, e] : entries_) {
            out << L"\n[save:" << name << L"]\nHunger=" << e.state.hunger << L"\nFileTime=" << e.fileTime << L"\n";
            if (!e.state.disease.empty())
                out << L"Sickness=" << e.state.sickness << L"\nDisease=" << e.state.disease << L"\n";
        }
    }
    std::wstring w = out.str();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string bytes(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), bytes.data(), n, nullptr, nullptr);

    // Write to a temp file and swap, so a crash never leaves a half-written state.
    std::wstring tmp = path_ + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(h, bytes.data(), (DWORD)bytes.size(), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != bytes.size()) return false;
    return MoveFileExW(tmp.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

void SaveRegistry::Record(const std::wstring& saveName, double hunger, uint64_t fileTime) {
    std::lock_guard<std::mutex> lock(mu_);
    entries_[NormalizeName(saveName)] = Entry{State{std::clamp(hunger, 0.0, 100.0), 0.0, L""}, fileTime};
}

void SaveRegistry::Record(const std::wstring& saveName, const State& s, uint64_t fileTime) {
    std::lock_guard<std::mutex> lock(mu_);
    State clean{std::clamp(s.hunger, 0.0, 100.0), std::clamp(s.sickness, 0.0, 100.0), s.disease};
    if (clean.sickness <= 0.0) clean.disease.clear();
    entries_[NormalizeName(saveName)] = Entry{clean, fileTime};
}

std::optional<double> SaveRegistry::Lookup(const std::wstring& saveName, uint64_t fileTime) const {
    auto s = LookupState(saveName, fileTime);
    if (!s) return std::nullopt;
    return s->hunger;
}

std::optional<SaveRegistry::State> SaveRegistry::LookupState(const std::wstring& saveName, uint64_t fileTime) const {
    std::lock_guard<std::mutex> lock(mu_);
    auto it = entries_.find(NormalizeName(saveName));
    if (it == entries_.end()) return std::nullopt;
    uint64_t a = it->second.fileTime, b = fileTime;
    uint64_t diff = a > b ? a - b : b - a;
    if (diff > kTimeTolerance) return std::nullopt;
    return it->second.state;
}

double SaveRegistry::ObservedMaxHealth() const {
    std::lock_guard<std::mutex> lock(mu_);
    return observedMaxHealth_;
}

void SaveRegistry::UpdateObservedMaxHealth(double health) {
    std::lock_guard<std::mutex> lock(mu_);
    if (health > observedMaxHealth_) observedMaxHealth_ = health;
}

}  // namespace hunger
