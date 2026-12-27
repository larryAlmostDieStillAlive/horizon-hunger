#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>

namespace hunger {

// Persists the hunger value that belongs to each game save file, keyed by the
// save's file name and last-write time. The game save itself is never touched:
// if a save was rewritten without the mod, its time no longer matches and the
// record is ignored.
class SaveRegistry {
public:
    explicit SaveRegistry(std::wstring statePath) : path_(std::move(statePath)) {}

    bool Load();
    bool Store() const;

    void Record(const std::wstring& saveName, double hunger, uint64_t fileTime);
    std::optional<double> Lookup(const std::wstring& saveName, uint64_t fileTime) const;

    double ObservedMaxHealth() const;
    void UpdateObservedMaxHealth(double health);

    // Two seconds, in FILETIME units (100 ns).
    static constexpr uint64_t kTimeTolerance = 20'000'000ull;

    static std::wstring NormalizeName(const std::wstring& name);

private:
    struct Entry {
        double hunger = 0.0;
        uint64_t fileTime = 0;
    };
    std::wstring path_;
    mutable std::mutex mu_;
    std::map<std::wstring, Entry> entries_;
    double observedMaxHealth_ = 0.0;
};

}  // namespace hunger
