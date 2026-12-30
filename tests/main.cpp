#include "harness.h"

#ifdef _WIN32
#include <Windows.h>
#include <objbase.h>
#endif

int lav_run_tests(const char *suite_filter);

int main(int argc, char **argv)
{
#ifdef _WIN32
    const HRESULT hr{ CoInitializeEx(nullptr, COINIT_MULTITHREADED) };
    if (FAILED(hr) && (hr != RPC_E_CHANGED_MODE))
    {
        std::printf("CoInitializeEx failed: 0x%08lx\n", static_cast<unsigned long>(hr));
        return 1;
    }
#endif

    const char *suite{ nullptr };
    if (argc > 1)
    {
        suite = argv[1];
    }

    const int rc{ lav_run_tests(suite) };

#ifdef _WIN32
    if (SUCCEEDED(hr))
    {
        CoUninitialize();
    }
#endif
    return rc;
}
