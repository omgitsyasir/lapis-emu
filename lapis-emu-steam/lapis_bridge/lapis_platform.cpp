#include "lapis_platform.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace lapis_bridge::platform {
namespace {

// Any address inside this module.
const char anchor = 0;

}

#ifdef _WIN32

void pin_module() noexcept
{
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
        reinterpret_cast<LPCWSTR>(&anchor), &module);
}

bool process_is_exiting() noexcept
{
    // Exported by every ntdll, but in no import library of the SDK's headers.
    using Query = BOOLEAN(NTAPI *)();
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return false;
    const auto query = reinterpret_cast<Query>(GetProcAddress(ntdll, "RtlDllShutdownInProgress"));
    return query && query();
}

#else

void pin_module() noexcept
{
    Dl_info info{};
    if (!dladdr(&anchor, &info) || !info.dli_fname) return;
    // NODELETE stays in force after the handle is closed again.
    if (void *handle = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE)) {
        dlclose(handle);
    }
}

// Threads are still running when exit handlers are, so there is nothing to tell apart.
bool process_is_exiting() noexcept
{
    return false;
}

#endif

}
