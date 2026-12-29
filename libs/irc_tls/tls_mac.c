// Minimal blocking TLS 1.2 client for Twitch IRC on macOS (SecureTransport).
// Blood's pure-Blood TLS stack is TLS 1.3 only; Twitch's chat endpoints still require TLS 1.2.
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#include <Security/SecureTransport.h>
#include <Security/Security.h>
#include <CoreFoundation/CoreFoundation.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

typedef struct {
    int fd;
    SSLContextRef ssl;
} BcConn;

static uint64_t bc_now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000u + (uint64_t)(tv.tv_usec / 1000);
}

static OSStatus bc_io_read(SSLConnectionRef ref, void *data, size_t *len) {
    BcConn *c = (BcConn *)ref;
    size_t want = *len;
    ssize_t n = recv(c->fd, data, want, 0);
    if (n > 0) {
        *len = (size_t)n;
        return ((size_t)n < want) ? errSSLWouldBlock : noErr;
    }
    if (n == 0) {
        *len = 0;
        return errSSLClosedGraceful;
    }
    *len = 0;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return errSSLWouldBlock;
    if (errno == ECONNRESET) return errSSLClosedAbort;
    return errSSLInternal;
}

static OSStatus bc_io_write(SSLConnectionRef ref, const void *data, size_t *len) {
    BcConn *c = (BcConn *)ref;
    size_t want = *len;
    ssize_t n = send(c->fd, data, want, 0);
    if (n > 0) {
        *len = (size_t)n;
        return ((size_t)n < want) ? errSSLWouldBlock : noErr;
    }
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
        *len = 0;
        return errSSLWouldBlock;
    }
    *len = 0;
    return errSSLInternal;
}

static int bc_dial(const char *host, uint16_t port, uint32_t timeout_ms) {
    char portstr[16];
    snprintf(portstr, sizeof(portstr), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, portstr, &hints, &res) != 0) return -1;
    int fd = -1;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        int s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s < 0) continue;
        int flags = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
        int rc = connect(s, ai->ai_addr, ai->ai_addrlen);
        if (rc != 0 && errno != EINPROGRESS) {
            close(s);
            continue;
        }
        if (rc != 0) {
            struct pollfd pfd;
            pfd.fd = s;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            int pr = poll(&pfd, 1, (int)timeout_ms);
            if (pr <= 0) {
                close(s);
                continue;
            }
            int soerr = 0;
            socklen_t slen = sizeof(soerr);
            if (getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &slen) != 0 || soerr != 0) {
                close(s);
                continue;
            }
        }
        fcntl(s, F_SETFL, flags & ~O_NONBLOCK);
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
        struct timeval rtv;
        rtv.tv_sec = 0;
        rtv.tv_usec = 150000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof(rtv));
        struct timeval stv;
        stv.tv_sec = 4;
        stv.tv_usec = 0;
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof(stv));
        fd = s;
        break;
    }
    freeaddrinfo(res);
    return fd;
}

int64_t bc_tls_open(const char *host, size_t host_len, uint16_t port, uint32_t timeout_ms) {
    if (host == NULL || host_len == 0 || host_len >= 255) return -1;
    char name[256];
    memcpy(name, host, host_len);
    name[host_len] = '\0';
    int fd = bc_dial(name, port, timeout_ms);
    if (fd < 0) return -2;
    BcConn *c = (BcConn *)calloc(1, sizeof(BcConn));
    if (c == NULL) {
        close(fd);
        return -1;
    }
    c->fd = fd;
    c->ssl = SSLCreateContext(kCFAllocatorDefault, kSSLClientSide, kSSLStreamType);
    if (c->ssl == NULL) {
        close(fd);
        free(c);
        return -3;
    }
    SSLSetIOFuncs(c->ssl, bc_io_read, bc_io_write);
    SSLSetConnection(c->ssl, (SSLConnectionRef)c);
    SSLSetPeerDomainName(c->ssl, name, strlen(name));
    SSLSetSessionOption(c->ssl, kSSLSessionOptionBreakOnServerAuth, true);
    uint64_t deadline = bc_now_ms() + (uint64_t)timeout_ms;
    int result = 0;
    for (;;) {
        OSStatus st = SSLHandshake(c->ssl);
        if (st == errSecSuccess) break;
        if (st == errSSLServerAuthCompleted) {
            SecTrustRef trust = NULL;
            if (SSLCopyPeerTrust(c->ssl, &trust) != errSecSuccess || trust == NULL) {
                result = -4;
                break;
            }
            CFErrorRef err = NULL;
            bool ok = SecTrustEvaluateWithError(trust, &err);
            if (err != NULL) CFRelease(err);
            CFRelease(trust);
            if (!ok) {
                result = -4;
                break;
            }
            continue;
        }
        if (st == errSSLWouldBlock) {
            if (bc_now_ms() >= deadline) {
                result = -5;
                break;
            }
            continue;
        }
        result = -3;
        break;
    }
    if (result != 0) {
        SSLClose(c->ssl);
        CFRelease(c->ssl);
        close(c->fd);
        free(c);
        return result;
    }
    return (int64_t)(intptr_t)c;
}

int64_t bc_tls_read(int64_t handle, void *buf, size_t cap) {
    BcConn *c = (BcConn *)(intptr_t)handle;
    if (c == NULL || c->ssl == NULL || buf == NULL || cap == 0) return -1;
    size_t got = 0;
    OSStatus st = SSLRead(c->ssl, buf, cap, &got);
    if (got > 0) return (int64_t)got;
    if (st == errSSLWouldBlock) return -2;
    if (st == errSSLClosedGraceful || st == errSSLClosedNoNotify) return 0;
    if (st == errSecSuccess) return -2;
    return -1;
}

int64_t bc_tls_write(int64_t handle, const void *buf, size_t len) {
    BcConn *c = (BcConn *)(intptr_t)handle;
    if (c == NULL || c->ssl == NULL) return -1;
    size_t total = 0;
    int spins = 0;
    while (total < len) {
        size_t wrote = 0;
        OSStatus st = SSLWrite(c->ssl, (const char *)buf + total, len - total, &wrote);
        total += wrote;
        if (st == errSecSuccess && wrote > 0) {
            spins = 0;
            continue;
        }
        if (st == errSSLWouldBlock) {
            if (wrote == 0) {
                spins++;
                if (spins > 200) return total > 0 ? (int64_t)total : -1;
                usleep(5000);
            }
            continue;
        }
        return total > 0 ? (int64_t)total : -1;
    }
    return (int64_t)total;
}

void bc_tls_close(int64_t handle) {
    BcConn *c = (BcConn *)(intptr_t)handle;
    if (c == NULL) return;
    if (c->ssl != NULL) {
        SSLClose(c->ssl);
        CFRelease(c->ssl);
    }
    if (c->fd >= 0) close(c->fd);
    free(c);
}