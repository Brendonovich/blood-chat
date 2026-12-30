#ifndef _WIN32
#error "dll_loader_win.cpp is Windows-only"
#endif
#include "dock.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <filesystem>

namespace {
using DockCreateFn = uint64_t (*)();
using DockDestroyFn = void (*)(uint64_t);
using DockEventFn = int32_t (*)(uint64_t, uint32_t, uint32_t, int32_t, int32_t);
using DockFrameFn = int32_t (*)(uint64_t, uint32_t, uint32_t, uint32_t, uint8_t *, size_t);
using DockResourcesFn = int32_t (*)(uint64_t, const uint8_t *, size_t);
using DockUserFn = int32_t (*)(uint64_t);
using DockUserEventFn = int32_t (*)(uint64_t, uint32_t, uint32_t, int32_t, int32_t);
using DockUserFrameFn = int32_t (*)(uint64_t, uint32_t, uint32_t, uint32_t, uint8_t *, size_t);
using ThreadEnterFn = int32_t (*)();
using ThreadLeaveFn = void (*)();
using TrapCodeFn = int32_t (*)();
using TrapMsgFn = const char *(*)();

struct BloodApi {
    HMODULE module = nullptr;
    DockCreateFn create = nullptr;
    DockDestroyFn destroy = nullptr;
    DockEventFn event = nullptr;
    DockFrameFn frame = nullptr;
    DockResourcesFn resources = nullptr;
    DockUserFn user_open = nullptr;
    DockUserFn user_close = nullptr;
    DockUserEventFn user_event = nullptr;
    DockUserFrameFn user_frame = nullptr;
    ThreadEnterFn thread_enter = nullptr;
    ThreadLeaveFn thread_leave = nullptr;
    TrapCodeFn trap_code = nullptr;
    TrapMsgFn trap_msg = nullptr;
    bool ready = false;
};

BloodApi &blood()
{
    static BloodApi api;
    return api;
}

template <typename T>
T resolve(HMODULE mod, const char *name)
{
    if (!mod)
        return nullptr;
    return reinterpret_cast<T>(reinterpret_cast<void *>(GetProcAddress(mod, name)));
}

HMODULE ownModule(const void *address)
{
    HMODULE mod = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(address), &mod);
    return mod;
}

bool ensureBlood()
{
    BloodApi &api = blood();
    if (api.ready)
        return api.module != nullptr;
    HMODULE self = ownModule(reinterpret_cast<const void *>(&ensureBlood));
    if (!self)
        return false;
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return false;
    auto dll = std::filesystem::path(path).parent_path() / L"libdock.dll";
    api.module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!api.module)
        return false;
    api.create = resolve<DockCreateFn>(api.module, "dock_create");
    api.destroy = resolve<DockDestroyFn>(api.module, "dock_destroy");
    api.event = resolve<DockEventFn>(api.module, "dock_event");
    api.frame = resolve<DockFrameFn>(api.module, "dock_frame");
    api.resources = resolve<DockResourcesFn>(api.module, "dock_resources");
    api.user_open = resolve<DockUserFn>(api.module, "dock_user_open");
    api.user_close = resolve<DockUserFn>(api.module, "dock_user_close");
    api.user_event = resolve<DockUserEventFn>(api.module, "dock_user_event");
    api.user_frame = resolve<DockUserFrameFn>(api.module, "dock_user_frame");
    api.thread_enter = resolve<ThreadEnterFn>(api.module, "blood_thread_enter");
    api.thread_leave = resolve<ThreadLeaveFn>(api.module, "blood_thread_leave");
    api.trap_code = resolve<TrapCodeFn>(api.module, "blood_last_trap_code");
    api.trap_msg = resolve<TrapMsgFn>(api.module, "blood_last_trap_msg");
    api.ready = true;
    return true;
}

using FrontendAddDockFn = bool (*)(const char *, const char *, void *);
using FrontendRemoveDockFn = void (*)(const char *);
using FrontendAddCustomFn = bool (*)(const char *, void *);
using FrontendMainWindowFn = void *(*)();
using BlogFn = void (*)(int, const char *, ...);

HMODULE frontendModule()
{
    static HMODULE mod = [] {
        HMODULE m = GetModuleHandleW(L"obs-frontend-api.dll");
        if (!m)
            m = LoadLibraryW(L"obs-frontend-api.dll");
        return m;
    }();
    return mod;
}

HMODULE obsModule()
{
    static HMODULE mod = GetModuleHandleW(L"obs.dll");
    return mod;
}
} // namespace

extern "C" {

uint64_t dock_create(void)
{
    if (!ensureBlood() || !blood().create)
        return 0;
    return blood().create();
}

void dock_destroy(uint64_t id)
{
    if (ensureBlood() && blood().destroy)
        blood().destroy(id);
}

int32_t dock_event(uint64_t id, uint32_t kind, uint32_t mods, int32_t a, int32_t b)
{
    if (!ensureBlood() || !blood().event)
        return -1;
    return blood().event(id, kind, mods, a, b);
}

int32_t dock_frame(uint64_t id, uint32_t w, uint32_t h, uint32_t scale, uint8_t *dst_ptr, size_t dst_len)
{
    if (!ensureBlood() || !blood().frame)
        return -1;
    return blood().frame(id, w, h, scale, dst_ptr, dst_len);
}

int32_t dock_resources(uint64_t id, const uint8_t *path_ptr, size_t path_len)
{
    if (!ensureBlood() || !blood().resources)
        return -1;
    return blood().resources(id, path_ptr, path_len);
}

int32_t dock_user_open(uint64_t id)
{
    if (!ensureBlood() || !blood().user_open)
        return 0;
    return blood().user_open(id);
}

int32_t dock_user_close(uint64_t id)
{
    if (!ensureBlood() || !blood().user_close)
        return 0;
    return blood().user_close(id);
}

int32_t dock_user_event(uint64_t id, uint32_t kind, uint32_t mods, int32_t a, int32_t b)
{
    if (!ensureBlood() || !blood().user_event)
        return -1;
    return blood().user_event(id, kind, mods, a, b);
}

int32_t dock_user_frame(uint64_t id, uint32_t w, uint32_t h, uint32_t scale, uint8_t *dst_ptr, size_t dst_len)
{
    if (!ensureBlood() || !blood().user_frame)
        return -1;
    return blood().user_frame(id, w, h, scale, dst_ptr, dst_len);
}

int32_t blood_thread_enter(void)
{
    if (!ensureBlood() || !blood().thread_enter)
        return -1;
    return blood().thread_enter();
}

void blood_thread_leave(void)
{
    if (ensureBlood() && blood().thread_leave)
        blood().thread_leave();
}

int32_t blood_last_trap_code(void)
{
    if (!ensureBlood() || !blood().trap_code)
        return 0;
    return blood().trap_code();
}

const char *blood_last_trap_msg(void)
{
    if (!ensureBlood() || !blood().trap_msg)
        return "";
    return blood().trap_msg();
}

int32_t blood_cdylib_last_trap(void)
{
    return blood_last_trap_code();
}

bool obs_frontend_add_dock_by_id(const char *id, const char *title, void *widget)
{
    FrontendAddDockFn fn = resolve<FrontendAddDockFn>(frontendModule(), "obs_frontend_add_dock_by_id");
    return fn ? fn(id, title, widget) : false;
}

void obs_frontend_remove_dock(const char *id)
{
    FrontendRemoveDockFn fn = resolve<FrontendRemoveDockFn>(frontendModule(), "obs_frontend_remove_dock");
    if (fn)
        fn(id);
}

bool obs_frontend_add_custom_qdock(const char *id, void *widget)
{
    FrontendAddCustomFn fn = resolve<FrontendAddCustomFn>(frontendModule(), "obs_frontend_add_custom_qdock");
    return fn ? fn(id, widget) : false;
}

void *obs_frontend_get_main_window(void)
{
    FrontendMainWindowFn fn = resolve<FrontendMainWindowFn>(frontendModule(), "obs_frontend_get_main_window");
    return fn ? fn() : nullptr;
}

void blog(int level, const char *format, ...)
{
    char text[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    static BlogFn fn = resolve<BlogFn>(obsModule(), "blog");
    if (fn)
        fn(level, "%s", text);
}

} // extern "C"
