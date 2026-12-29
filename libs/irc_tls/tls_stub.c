#include <stdint.h>
#include <stddef.h>

int64_t bc_tls_open(const char *host, size_t host_len, uint16_t port, uint32_t timeout_ms) {
    (void)host; (void)host_len; (void)port; (void)timeout_ms;
    return -1;
}
int64_t bc_tls_read(int64_t handle, void *buf, size_t cap) { (void)handle; (void)buf; (void)cap; return -1; }
int64_t bc_tls_write(int64_t handle, const void *buf, size_t len) { (void)handle; (void)buf; (void)len; return -1; }
void bc_tls_close(int64_t handle) { (void)handle; }