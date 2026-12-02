#pragma once

#include <cmath>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace phys3d::test {

struct TestCase {
    std::string suite;
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& currentTestFailures() {
    static int failures = 0;
    return failures;
}

struct TestRegistrar {
    TestRegistrar(const char* suite, const char* name, std::function<void()> fn) {
        registry().push_back({suite, name, std::move(fn)});
    }
};

inline void fail(const char* file, int line, const std::string& msg) {
    ++currentTestFailures();
    std::cerr << "  [FAIL] " << file << ":" << line << " - " << msg << "\n";
}

} // namespace phys3d::test

#define PHYS3D_TEST(Suite, Name)                                                               \
    static void phys3d_test_##Suite##_##Name();                                                \
    static ::phys3d::test::TestRegistrar phys3d_reg_##Suite##_##Name(                          \
        #Suite, #Name, &phys3d_test_##Suite##_##Name);                                         \
    static void phys3d_test_##Suite##_##Name()

#define EXPECT_TRUE(expr)                                                                      \
    do {                                                                                       \
        if (!(expr)) {                                                                         \
            ::phys3d::test::fail(__FILE__, __LINE__, "Expected true: " #expr);                 \
        }                                                                                      \
    } while (false)

#define EXPECT_FALSE(expr)                                                                     \
    do {                                                                                       \
        if ((expr)) {                                                                          \
            ::phys3d::test::fail(__FILE__, __LINE__, "Expected false: " #expr);                \
        }                                                                                      \
    } while (false)

#define EXPECT_EQ(a, b)                                                                        \
    do {                                                                                       \
        const auto _va = (a);                                                                  \
        const auto _vb = (b);                                                                  \
        if (!(_va == _vb)) {                                                                   \
            std::ostringstream _oss;                                                           \
            _oss << "Expected " #a " == " #b " (got " << _va << " vs " << _vb << ")";          \
            ::phys3d::test::fail(__FILE__, __LINE__, _oss.str());                              \
        }                                                                                      \
    } while (false)

#define EXPECT_NEAR(a, b, eps)                                                                 \
    do {                                                                                       \
        const double _va = static_cast<double>(a);                                             \
        const double _vb = static_cast<double>(b);                                             \
        const double _diff = std::abs(_va - _vb);                                              \
        if (!std::isfinite(_diff) || _diff > static_cast<double>(eps)) {                       \
            std::ostringstream _oss;                                                           \
            _oss << "Expected |" #a " - " #b "| <= " << (eps)                                  \
                 << " (got " << _va << " vs " << _vb << ", diff=" << _diff << ")";             \
            ::phys3d::test::fail(__FILE__, __LINE__, _oss.str());                              \
        }                                                                                      \
    } while (false)

#define EXPECT_VEC3_NEAR(a, b, eps)                                                            \
    do {                                                                                       \
        const ::phys3d::Vec3 _a = (a);                                                         \
        const ::phys3d::Vec3 _b = (b);                                                         \
        EXPECT_NEAR(_a.x, _b.x, eps);                                                          \
        EXPECT_NEAR(_a.y, _b.y, eps);                                                          \
        EXPECT_NEAR(_a.z, _b.z, eps);                                                          \
    } while (false)

