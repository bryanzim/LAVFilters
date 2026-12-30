#include "harness.h"

#include <vector>

namespace
{
std::vector<LavTestCase> &tests()
{
    static std::vector<LavTestCase> cases;
    return cases;
}

int g_failures{ 0 };
}

void lav_register_test(const char *suite, const char *name, void (*fn)())
{
    tests().push_back(LavTestCase{ suite, name, fn });
}

void lav_fail(const char *file, int line, const char *expr)
{
    ++g_failures;
    std::printf("FAIL %s:%d: %s\n", file, line, expr);
}

int lav_failure_count()
{
    return g_failures;
}

void lav_reset_failures()
{
    g_failures = 0;
}

int lav_run_tests(const char *suite_filter)
{
    int ran{ 0 };
    for (const LavTestCase &test : tests())
    {
        if ((suite_filter != nullptr) && (std::strcmp(test.suite, suite_filter) != 0))
        {
            continue;
        }
        const int before{ g_failures };
        test.fn();
        ++ran;
        if (g_failures == before)
        {
            std::printf("PASS %s.%s\n", test.suite, test.name);
        }
        else
        {
            std::printf("FAIL %s.%s\n", test.suite, test.name);
        }
        std::fflush(stdout);
    }
    if (ran == 0)
    {
        std::printf("No tests matched suite '%s'\n", suite_filter ? suite_filter : "");
        return 1;
    }
    return (g_failures == 0) ? 0 : 1;
}
