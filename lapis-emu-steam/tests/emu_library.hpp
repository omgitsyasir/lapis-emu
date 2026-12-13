// Loading a built emulator library, and checking what it exports.
#pragma once

#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

#include "test_framework.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace emu {

namespace fs = std::filesystem;

inline void *load(const fs::path &library)
{
#ifdef _WIN32
    return LoadLibraryW(library.c_str());
#else
    return dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
}

inline void *address(void *library, const std::string &name)
{
#ifdef _WIN32
    const FARPROC found = GetProcAddress(static_cast<HMODULE>(library), name.c_str());
    void *out = nullptr;
    std::memcpy(&out, &found, sizeof(out));
    return out;
#else
    return dlsym(library, name.c_str());
#endif
}

template <typename Function>
void resolve(void *library, const char *name, Function &out)
{
    void *const found = address(library, name);
    REQUIRE(found != nullptr);
    std::memcpy(&out, &found, sizeof(out));
}

#ifdef _WIN32
// The names in the loaded module's export table.
inline std::set<std::string> export_table(void *library)
{
    const auto *base = static_cast<const unsigned char *>(library);
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + dos->e_lfanew);
    const auto &entry = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    const auto *table = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY *>(base + entry.VirtualAddress);
    const auto *names = reinterpret_cast<const DWORD *>(base + table->AddressOfNames);
    std::set<std::string> out;
    for (DWORD i = 0; i < table->NumberOfNames; ++i) {
        out.insert(reinterpret_cast<const char *>(base + names[i]));
    }
    return out;
}
#endif

// Everything listed is still there, and on Windows nothing else is. A Linux
// library also exports the wrappers of dll/wrap.cpp.
inline void check_exports(void *library, const fs::path &list)
{
    std::ifstream file(list);
    std::set<std::string> expected;
    for (std::string name; std::getline(file, name);) {
        if (!name.empty() && name.back() == '\r') name.pop_back();
        if (!name.empty()) expected.insert(name);
    }
    REQUIRE(expected.size() > 1000);
    for (const std::string &name : expected) {
        if (!address(library, name)) {
            std::printf("  not exported: %s\n", name.c_str());
            CHECK(!"every listed name");
        }
    }
#ifdef _WIN32
    for (const std::string &name : export_table(library)) {
        if (!expected.count(name)) {
            std::printf("  exported but not listed: %s\n", name.c_str());
            CHECK(!"no other name");
        }
    }
#endif
    std::printf("%zu listed exports checked\n", expected.size());
}

}  // namespace emu
