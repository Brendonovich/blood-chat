#pragma once
#include <filesystem>
#ifdef _WIN32
#include <windows.h>

// Resolve the plugin DLL containing this translation unit, never OBS itself.
// Support both the legacy ProgramData layout (blood-chat/bin/64bit + blood-chat/data)
// and the newer layout (blood-chat.dll beside data/).
static int32_t deliverResources(uint64_t id)
{
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&deliverResources), &mod) || !mod)
        return -1;
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(mod, path, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return -1;
    std::error_code ec;
    auto binary = std::filesystem::path(path);
    auto dir = binary.parent_path();
    std::filesystem::path candidates[] = {
        dir.parent_path().parent_path() / "data",
        dir / "data",
        dir,
    };
    for (auto &resources : candidates) {
        if (!std::filesystem::is_directory(resources / "fonts", ec))
            continue;
        auto text = resources.string();
        return dock_resources(id, reinterpret_cast<const uint8_t *>(text.data()), text.size());
    }
    return -1;
}
#else
#include <dlfcn.h>

// Resolve the image containing this translation unit, never the OBS main bundle.
// The callback must copy the UTF-8 bytes if it needs them after returning.
static int32_t deliverResources(uint64_t id)
{
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void *>(&deliverResources), &info) || !info.dli_fname)
        return -1;
    std::error_code ec;
    auto binary = std::filesystem::canonical(info.dli_fname, ec);
    if (ec)
        return -1;
    auto resources = binary.parent_path().parent_path() / "Resources";
    if (!std::filesystem::is_directory(resources, ec))
        return -1;
    auto dir = resources.string();
    return dock_resources(id, reinterpret_cast<const uint8_t *>(dir.data()), dir.size());
}
#endif
