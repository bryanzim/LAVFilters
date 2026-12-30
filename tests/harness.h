#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

struct LavTestCase
{
    const char *suite;
    const char *name;
    void (*fn)();
};

void lav_register_test(const char *suite, const char *name, void (*fn)());
void lav_fail(const char *file, int line, const char *expr);
int lav_failure_count();
void lav_reset_failures();

struct LavTestReg
{
    explicit LavTestReg(const char *suite, const char *name, void (*fn)()) { lav_register_test(suite, name, fn); }
};

#define LAV_TEST(suite, name)                                                                                          \
    static void suite##_##name();                                                                                      \
    static const LavTestReg suite##_##name##_reg{#suite, #name, suite##_##name};                                       \
    static void suite##_##name()

#define CHECK(expr)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(expr))                                                                                                   \
        {                                                                                                              \
            lav_fail(__FILE__, __LINE__, #expr);                                                                       \
        }                                                                                                              \
    } while (0)

#define CHECK_EQ(actual, expected)                                                                                     \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!((actual) == (expected)))                                                                                 \
        {                                                                                                              \
            lav_fail(__FILE__, __LINE__, #actual " == " #expected);                                                    \
            std::printf("  actual=%lld expected=%lld\n", static_cast<long long>(actual),                               \
                        static_cast<long long>(expected));                                                             \
        }                                                                                                              \
    } while (0)

#define CHECK_BYTES(actual, expected, count)                                                                           \
    do                                                                                                                 \
    {                                                                                                                  \
        if (std::memcmp((actual), (expected), (count)) != 0)                                                           \
        {                                                                                                              \
            lav_fail(__FILE__, __LINE__, #actual " bytes == " #expected);                                              \
        }                                                                                                              \
    } while (0)
