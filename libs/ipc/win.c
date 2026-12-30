#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdint.h>
#include <string.h>

uint32_t bc_ipc_uid(void) { return 0u; }

int32_t bc_ipc_buffer(int32_t fd, int32_t bytes) {
    (void)fd;
    (void)bytes;
    return 1;
}

int32_t bc_ipc_directory(const char *bytes, size_t len) {
    char path[4096];
    if (!len || len >= sizeof(path) || memchr(bytes, 0, len)) return 0;
    memcpy(path, bytes, len);
    path[len] = 0;
    if (!CreateDirectoryA(path, NULL)) {
        DWORD err = GetLastError();
        if (err != ERROR_ALREADY_EXISTS) return 0;
    }
    DWORD attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return 0;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) return 0;
    if (attr & FILE_ATTRIBUTE_REPARSE_POINT) return 0;
    return 1;
}

int32_t bc_ipc_reap(uint32_t pid) {
    HANDLE h = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD)pid);
    if (!h) return 1;
    DWORD wait = WaitForSingleObject(h, 0);
    CloseHandle(h);
    return wait == WAIT_OBJECT_0 ? 1 : 0;
}
