#pragma once

#include <cstdio>

// Shared by the tests that ctest runs.
inline int g_failures = 0;

inline void Expect(bool condition, const char* text, const char* file, int line)
{
    if (condition)
        return;
    ++g_failures;
    std::printf("FAILED %s line %d: %s\n", file, line, text);
}
#define EXPECT(condition) Expect((condition), #condition, __FILE__, __LINE__)
