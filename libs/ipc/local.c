#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

uint32_t bc_ipc_uid(void) { return (uint32_t)geteuid(); }

// Give IPC peers room for full snapshot batches so nonblocking send/recv do not
// ping-pong through 8 KiB kernel buffers and the 10 ms poll loops.
int32_t bc_ipc_buffer(int32_t fd, int32_t bytes) {
    int size = bytes;
    int ok = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof(size)) != 0) ok = 0;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size)) != 0) ok = 0;
    return ok;
}

// Reject symlinks and directories owned by anyone else, including when
// using the short fallback path on machines with long home directories.
int32_t bc_ipc_directory(const char *bytes, size_t len) {
    char path[4096];
    if (!len || len >= sizeof(path) || memchr(bytes, 0, len)) return 0;
    memcpy(path, bytes, len);
    path[len] = 0;
    if (mkdir(path, 0700) && errno != EEXIST) return 0;
    struct stat st;
    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode) &&
           st.st_uid == geteuid() && (st.st_mode & 0777) == 0700;
}

// Only reap the child we detached. Never wait for a live daemon.
int32_t bc_ipc_reap(uint32_t pid) {
    int status;
    pid_t got = waitpid((pid_t)pid, &status, WNOHANG);
    return got > 0 || (got < 0 && errno == ECHILD);
}