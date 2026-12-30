// Minimal test helpers shared by the test programs that cover edge cases and tools.
#pragma once

#include <cmath>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace check {

inline int checks = 0;
inline int failures = 0;

inline void report(bool passed, const char* file, int line, const std::string& text) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << file << ":" << line << ": CHECK failed: " << text << "\n";
    }
}

// An empty directory that no other test program uses.
inline std::filesystem::path fresh_dir(const std::string& name) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    return dir;
}

using Tests = std::vector<std::pair<const char*, std::function<void()>>>;

inline int run(const Tests& tests) {
    for (const auto& [name, test] : tests) {
        const int before = failures;
        try {
            test();
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << name << ": exception: " << error.what() << "\n";
        }
        std::cout << (failures == before ? "[ OK ] " : "[FAIL] ") << name << std::endl;
    }
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}

}  // namespace check

#define CHECK(condition) check::report(static_cast<bool>(condition), __FILE__, __LINE__, #condition)
#define CHECK_EQ(actual, expected)                            \
    check::report((actual) == (expected), __FILE__, __LINE__, \
                  std::string(#actual " == " #expected " (") + __func__ + ")")
#define CHECK_NEAR(actual, expected, tolerance)                                       \
    check::report(std::abs((actual) - (expected)) <= (tolerance), __FILE__, __LINE__, \
                  #actual " is near " #expected " but is " + std::to_string(actual))
