#pragma once
#include <dlfcn.h>
#include <filesystem>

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
