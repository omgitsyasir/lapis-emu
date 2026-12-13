// Just enough of a test framework. assert() would be compiled out of Release.
#ifndef LAPIS_RPC_TEST_FRAMEWORK_HPP
#define LAPIS_RPC_TEST_FRAMEWORK_HPP

#include <atomic>
#include <cstdio>
#include <exception>
#include <vector>

namespace testing {

struct Case {
    const char* name;
    void (*run)();
};

inline std::vector<Case>& cases() {
    static std::vector<Case> all;
    return all;
}

inline std::atomic<int>& failures() {
    static std::atomic<int> count{0};
    return count;
}

struct Register {
    Register(const char* name, void (*run)()) { cases().push_back({name, run}); }
};

// Ends a test case that can't go on.
struct Abort {};

inline bool check(bool passed, const char* what, const char* file, int line) {
    if (!passed) {
        ++failures();
        std::printf("  FAILED %s:%d: %s\n", file, line, what);
    }
    return passed;
}

inline int run_all() {
    for (const Case& test : cases()) {
        std::printf("%s\n", test.name);
        std::fflush(stdout);
        try {
            test.run();
        } catch (const Abort&) {
        } catch (const std::exception& error) {
            ++failures();
            std::printf("  FAILED %s threw: %s\n", test.name, error.what());
        }
    }
    std::printf("%zu cases, %d failures\n", cases().size(), failures().load());
    return failures() == 0 ? 0 : 1;
}

}  // namespace testing

#define TEST_CASE(name)                                                      \
    static void name();                                                      \
    static const ::testing::Register register_##name(#name, name);           \
    static void name()

#define CHECK(condition) \
    ::testing::check(static_cast<bool>(condition), #condition, __FILE__, __LINE__)

#define REQUIRE(condition)            \
    do {                              \
        if (!CHECK(condition)) {      \
            throw ::testing::Abort{}; \
        }                             \
    } while (false)

#define TEST_MAIN() \
    int main() { return ::testing::run_all(); }

#endif
