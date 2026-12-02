#include "TestFramework.hpp"
#include <iostream>

int main() {
    const auto& tests = phys3d::test::registry();
    int passed = 0;
    int failed = 0;

    std::cout << "Running " << tests.size() << " phys3d tests...\n";
    for (const auto& tc : tests) {
        phys3d::test::currentTestFailures() = 0;
        tc.fn();
        if (phys3d::test::currentTestFailures() == 0) {
            ++passed;
            std::cout << "[PASS] " << tc.suite << "." << tc.name << "\n";
        } else {
            ++failed;
            std::cout << "[FAIL] " << tc.suite << "." << tc.name << "\n";
        }
    }

    std::cout << "\nSummary: " << passed << " passed, " << failed << " failed (" << tests.size() << " total).\n";
    return failed == 0 ? 0 : 1;
}

