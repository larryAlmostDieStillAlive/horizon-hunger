#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

// Tiny dependency-free test harness.
namespace t {

struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& Registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& Failures() {
    static int f = 0;
    return f;
}

struct Register {
    Register(const char* name, std::function<void()> fn) { Registry().push_back({name, std::move(fn)}); }
};

inline void Fail(const char* file, int line, const std::string& msg) {
    std::printf("    FAIL %s:%d: %s\n", file, line, msg.c_str());
    ++Failures();
}

}  // namespace t

#define TEST_CAT2(a, b) a##b
#define TEST_CAT(a, b) TEST_CAT2(a, b)
#define TEST(name)                                                        \
    static void name();                                                   \
    static t::Register TEST_CAT(reg_, name)(#name, name);                 \
    static void name()

#define CHECK(cond) \
    do { if (!(cond)) t::Fail(__FILE__, __LINE__, #cond); } while (0)
#define CHECK_NEAR(a, b, eps)                                                                  \
    do {                                                                                       \
        double _a = (a), _b = (b);                                                             \
        if (std::fabs(_a - _b) > (eps))                                                        \
            t::Fail(__FILE__, __LINE__, std::string(#a " ~= " #b " (got ") + std::to_string(_a) + \
                                            " vs " + std::to_string(_b) + ")");               \
    } while (0)
