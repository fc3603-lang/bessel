#pragma once

#include <cmath>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace bessel::test {
struct TestCase { const char* name; const char* group; void (*run)(); };
inline std::vector<TestCase>& cases() { static std::vector<TestCase> all; return all; }
struct Register {
    Register(const char* name, const char* group, void (*run)()) { cases().push_back({name, group, run}); }
};
inline void check(bool result, const char* expression, const char* file, int line) {
    if (!result) {
        std::ostringstream message;
        message << file << ':' << line << ": " << expression;
        throw std::runtime_error(message.str());
    }
}
inline void near(double actual, double expected, double epsilon, const char* file, int line) {
    if (!std::isfinite(actual) || !std::isfinite(expected) || std::abs(actual - expected) > epsilon) {
        std::ostringstream message;
        message << file << ':' << line << ": expected " << expected << ", actual " << actual
                << ", tolerance " << epsilon;
        throw std::runtime_error(message.str());
    }
}
} // namespace bessel::test

#define BESSEL_TEST(name, group) \
    static void name(); \
    static ::bessel::test::Register reg_##name(#name, group, &name); \
    static void name()
#define CHECK(...) ::bessel::test::check(static_cast<bool>((__VA_ARGS__)), #__VA_ARGS__, __FILE__, __LINE__)
#define CHECK_NEAR(actual, expected, epsilon) ::bessel::test::near((actual), (expected), (epsilon), __FILE__, __LINE__)
