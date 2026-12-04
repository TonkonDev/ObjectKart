#pragma once

#include "Core/Types.h"

#include <cmath>
#include <cstdio>

namespace ok {
namespace test {

struct Context {
    int checks = 0;
    int failures = 0;
    const char* suite = "general";

    void setSuite(const char* name) { suite = name; }

    void check(bool condition, const char* expression, const char* file, int line)
    {
        ++checks;
        if (!condition) {
            ++failures;
            std::printf("[FAIL] %s:%d  (%s)  %s\n", file, line, suite, expression);
        }
    }

    void checkNear(f32 actual, f32 expected, f32 tolerance, const char* expression,
                   const char* file, int line)
    {
        ++checks;
        if (!(std::fabs(actual - expected) <= tolerance)) {
            ++failures;
            std::printf("[FAIL] %s:%d  (%s)  %s  got %.5f expected %.5f +- %.5f\n", file, line,
                        suite, expression, static_cast<double>(actual),
                        static_cast<double>(expected), static_cast<double>(tolerance));
        }
    }
};

} // namespace test
} // namespace ok

#define OK_CHECK(ctx, condition) (ctx).check((condition), #condition, __FILE__, __LINE__)
#define OK_CHECK_NEAR(ctx, actual, expected, tolerance) \
    (ctx).checkNear((actual), (expected), (tolerance), #actual " ~= " #expected, __FILE__, __LINE__)
