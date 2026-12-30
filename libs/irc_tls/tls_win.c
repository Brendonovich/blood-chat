// Minimal blocking TLS 1.2 client for Twitch IRC on Windows (Schannel).
// Blood's pure-Blood TLS stack is TLS 1.3 only; Twitch's chat endpoints still require TLS 1.2.
#define SECURITY_WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#include <schannel.h>
#include <security.h>
#include <sspi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef UNISP_NAME_A
#define UNISP_NAME_A "Microsoft Unified Security Protocol Provider"
#endif
#ifndef SCHANNEL_CRED_VERSION
#define SCHANNEL_CRED_VERSION 0x00000004
#endif

typedef struct {
    SOCKET sock;
    CredHandle cred;
    CtxtHandle ctxt;
    int have_cred;
    int have_ctxt;
    SecPkgContext_StreamSizes sizes;
    unsigned char *outbuf;
    unsigned char raw[65536];
    size_t raw_len;
    unsigned char plain[65536];
    size_t plain_pos;
    size_t plain_len;
} BcConn;

static volatile LONG g_wsa_init = 0;

static int bc_wsa_init(void) {
    if (InterlockedCompareExchange(&g_wsa_init, 1, 0) == 0) {
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            InterlockedExchange(&g_wsa_init, 0);
            return 0;
        }
    }
    return 1;
}

static SOCKET bc_dial(const char *host, uint16_t port, uint32_t timeout_ms) {
    char portstr[16];
    snprintf(portstr, sizeof(portstr), "%u", (unsigned)port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    struct addrinfo *res = NULL;
    if (getaddrinfo(host, portstr, &hints, &res) != 0) return INVALID_SOCKET;
    SOCKET found = INVALID_SOCKET;
    for (struct addrinfo *ai = res; ai != NULL; ai = ai->ai_next) {
        SOCKET s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nonblocking = 1;
        ioctlsocket(s, FIONBIO, &nonblocking);
        int rc = connect(s, ai->ai_addr, (int)ai->ai_addrlen);
        if (rc == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK) {
                closesocket(s);
                continue;
            }
            fd_set wfds;
            FD_ZERO(&wfds);
            FD_SET(s, &wfds);
            struct timeval tv;
            uint32_t wait_ms = timeout_ms ? timeout_ms : 10000u;
            tv.tv_sec = (long)(wait_ms / 1000u);
            tv.tv_usec = (long)((wait_ms % 1000u) * 1000u);
            int pr = select(0, NULL, &wfds, NULL, &tv);
            if (pr <= 0) {
                closesocket(s);
                continue;
            }
            int soerr = 0;
            int slen = sizeof(soerr);
            if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&soerr, &slen) != 0 || soerr != 0) {
                closesocket(s);
                continue;
            }
        }
        nonblocking = 0;
        ioctlsocket(s, FIONBIO, &nonblocking);
        DWORD rtv = timeout_ms ? (DWORD)timeout_ms : 10000u;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rtv, sizeof(rtv));
        DWORD stv = 4000u;
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&stv, sizeof(stv));
        found = s;
        break;
    }
    freeaddrinfo(res);
    return found;
}

static int bc_send_all(SOCKET s, const void *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        int n = send(s, (const char *)data + sent, (int)(len - sent), 0);
        if (n == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err == WSAEINTR) continue;
            return 0;
        }
        if (n <= 0) return 0;
        sent += (size_t)n;
    }
    return 1;
}

static int bc_recv_wait(SOCKET s, unsigned char *buf, size_t cap, ULONGLONG deadline) {
    for (;;) {
        if (GetTickCount64() >= deadline) return -2;
        int n = recv(s, (char *)buf, (int)cap, 0);
        if (n > 0) return n;
        if (n == 0) return -3;
        int err = WSAGetLastError();
        if (err == WSAEINTR) continue;
        if (err == WSAETIMEDOUT) {
            if (GetTickCount64() >= deadline) return -2;
            continue;
        }
        return -3;
    }
}

static int bc_check_cert(BcConn *c, const char *host) {
    PCCERT_CONTEXT cert = NULL;
    if (QueryContextAttributesA(&c->ctxt, SECPKG_ATTR_REMOTE_CERT_CONTEXT, (PVOID)&cert) != SEC_E_OK || cert == NULL)
        return 0;
    int valid = 0;
    CERT_CHAIN_PARA chain_params;
    memset(&chain_params, 0, sizeof(chain_params));
    chain_params.cbSize = sizeof(chain_params);
    PCCERT_CHAIN_CONTEXT chain = NULL;
    if (CertGetCertificateChain(NULL, cert, NULL, cert->hCertStore, &chain_params, 0, NULL, &chain) && chain != NULL) {
        wchar_t wname[256];
        int wlen = MultiByteToWideChar(CP_UTF8, 0, host, -1, wname, (int)(sizeof(wname) / sizeof(wname[0])));
        if (wlen > 0) {
            SSL_EXTRA_CERT_CHAIN_POLICY_PARA extra;
            memset(&extra, 0, sizeof(extra));
            extra.cbStruct = sizeof(extra);
            extra.dwAuthType = AUTHTYPE_SERVER;
            extra.fdwChecks = 0;
            extra.pwszServerName = wname;
            CERT_CHAIN_POLICY_PARA policy;
            memset(&policy, 0, sizeof(policy));
            policy.cbSize = sizeof(policy);
            policy.dwFlags = CERT_CHAIN_POLICY_IGNORE_END_REV_UNKNOWN_FLAG |
                             CERT_CHAIN_POLICY_IGNORE_ROOT_REV_UNKNOWN_FLAG;
            policy.pvExtraPolicyPara = &extra;
            CERT_CHAIN_POLICY_STATUS status;
            memset(&status, 0, sizeof(status));
            status.cbSize = sizeof(status);
            if (CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain, &policy, &status) &&
                status.dwError == 0) {
                valid = 1;
            }
        }
        CertFreeCertificateChain(chain);
    }
    CertFreeCertificateContext(cert);
    return valid;
}

static int bc_handshake(BcConn *c, const char *name, uint32_t timeout_ms) {
    ULONGLONG deadline = GetTickCount64() + (timeout_ms ? timeout_ms : 10000u);
    DWORD rcv_ms = timeout_ms ? (DWORD)timeout_ms : 10000u;
    setsockopt(c->sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rcv_ms, sizeof(rcv_ms));
    SCHANNEL_CRED sc;
    memset(&sc, 0, sizeof(sc));
    sc.dwVersion = SCHANNEL_CRED_VERSION;
    sc.grbitEnabledProtocols = SP_PROT_TLS1_2_CLIENT;
    sc.dwFlags = SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS;
    if (AcquireCredentialsHandleA(NULL, UNISP_NAME_A, SECPKG_CRED_OUTBOUND, NULL, &sc, NULL, NULL,
                                  &c->cred, NULL) != SEC_E_OK)
        return -3;
    c->have_cred = 1;
    unsigned char inbuf[32768];
    size_t inlen = 0;
    int first = 1;
    unsigned long req = ISC_REQ_MANUAL_CRED_VALIDATION | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
                        ISC_REQ_CONFIDENTIALITY | ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY |
                        ISC_REQ_STREAM;
    for (;;) {
        if (GetTickCount64() >= deadline) return -5;
        SecBuffer inb[2];
        SecBufferDesc indesc;
        SecBufferDesc *pindesc = NULL;
        if (!first) {
            if (inlen == 0) {
                int n = bc_recv_wait(c->sock, inbuf, sizeof(inbuf), deadline);
                if (n <= 0) return n == -2 ? -5 : -3;
                inlen = (size_t)n;
            }
            inb[0].BufferType = SECBUFFER_TOKEN;
            inb[0].pvBuffer = inbuf;
            inb[0].cbBuffer = (unsigned long)inlen;
            inb[1].BufferType = SECBUFFER_EMPTY;
            inb[1].pvBuffer = NULL;
            inb[1].cbBuffer = 0;
            indesc.ulVersion = SECBUFFER_VERSION;
            indesc.cBuffers = 2;
            indesc.pBuffers = inb;
            pindesc = &indesc;
        }
        SecBuffer outb;
        outb.BufferType = SECBUFFER_TOKEN;
        outb.pvBuffer = NULL;
        outb.cbBuffer = 0;
        SecBufferDesc outdesc;
        outdesc.ulVersion = SECBUFFER_VERSION;
        outdesc.cBuffers = 1;
        outdesc.pBuffers = &outb;
        unsigned long attrs = 0;
        SECURITY_STATUS ss = InitializeSecurityContextA(&c->cred, first ? NULL : &c->ctxt, (SEC_CHAR *)name,
                                                         req, 0, SECURITY_NATIVE_DREP, pindesc, 0, &c->ctxt,
                                                         &outdesc, &attrs, NULL);
        if (outb.pvBuffer != NULL) {
            int ok = 1;
            if (outb.cbBuffer > 0) ok = bc_send_all(c->sock, outb.pvBuffer, outb.cbBuffer);
            FreeContextBuffer(outb.pvBuffer);
            if (!ok) return -3;
        }
        if (ss == SEC_E_OK) {
            c->have_ctxt = 1;
            return 0;
        }
        if (ss == SEC_I_CONTINUE_NEEDED) {
            size_t extra = 0;
            if (!first && inb[1].BufferType == SECBUFFER_EXTRA) extra = (size_t)inb[1].cbBuffer;
            if (extra > 0 && extra <= inlen) {
                memmove(inbuf, inbuf + inlen - extra, extra);
                inlen = extra;
            } else {
                inlen = 0;
            }
            first = 0;
            continue;
        }
        if (ss == SEC_E_INCOMPLETE_MESSAGE) {
            first = 0;
            if (inlen >= sizeof(inbuf)) return -5;
            int n = bc_recv_wait(c->sock, inbuf + inlen, sizeof(inbuf) - inlen, deadline);
            if (n <= 0) return n == -2 ? -5 : -3;
            inlen += (size_t)n;
            continue;
        }
        return -3;
    }
}

static void bc_free_conn(BcConn *c) {
    if (c == NULL) return;
    if (c->have_ctxt) {
        DeleteSecurityContext(&c->ctxt);
        c->have_ctxt = 0;
    }
    if (c->have_cred) {
        FreeCredentialsHandle(&c->cred);
        c->have_cred = 0;
    }
    if (c->sock != INVALID_SOCKET) {
        closesocket(c->sock);
        c->sock = INVALID_SOCKET;
    }
    free(c->outbuf);
    c->outbuf = NULL;
    free(c);
}

int64_t bc_tls_open(const char *host, size_t host_len, uint16_t port, uint32_t timeout_ms) {
    if (host == NULL || host_len == 0 || host_len >= 255) return -1;
    if (!bc_wsa_init()) return -1;
    char name[256];
    memcpy(name, host, host_len);
    name[host_len] = '\0';
    SOCKET s = bc_dial(name, port, timeout_ms);
    if (s == INVALID_SOCKET) return -2;
    BcConn *c = (BcConn *)calloc(1, sizeof(BcConn));
    if (c == NULL) {
        closesocket(s);
        return -1;
    }
    c->sock = s;
    int result = bc_handshake(c, name, timeout_ms);
    if (result == 0) {
        if (!bc_check_cert(c, name)) {
            result = -4;
        } else if (QueryContextAttributesA(&c->ctxt, SECPKG_ATTR_STREAM_SIZES, &c->sizes) != SEC_E_OK) {
            result = -3;
        } else {
            size_t need = (size_t)c->sizes.cbHeader + (size_t)c->sizes.cbMaximumMessage +
                          (size_t)c->sizes.cbTrailer;
            c->outbuf = (unsigned char *)malloc(need);
            if (c->outbuf == NULL) {
                result = -1;
            } else {
                DWORD rtv = 150u;
                setsockopt(c->sock, SOL_SOCKET, SO_RCVTIMEO, (const char *)&rtv, sizeof(rtv));
                DWORD stv = 4000u;
                setsockopt(c->sock, SOL_SOCKET, SO_SNDTIMEO, (const char *)&stv, sizeof(stv));
            }
        }
    }
    if (result != 0) {
        bc_free_conn(c);
        return result;
    }
    return (int64_t)(intptr_t)c;
}

int64_t bc_tls_read(int64_t handle, void *buf, size_t cap) {
    BcConn *c = (BcConn *)(intptr_t)handle;
    if (c == NULL || !c->have_ctxt || buf == NULL || cap == 0) return -1;
    for (;;) {
        if (c->plain_pos < c->plain_len) {
            size_t avail = c->plain_len - c->plain_pos;
            size_t n = cap < avail ? cap : avail;
            memcpy(buf, c->plain + c->plain_pos, n);
            c->plain_pos += n;
            if (c->plain_pos == c->plain_len) {
                c->plain_pos = 0;
                c->plain_len = 0;
            }
            return (int64_t)n;
        }
        if (c->raw_len > 0) {
            SecBuffer buffers[4];
            buffers[0].BufferType = SECBUFFER_DATA;
            buffers[0].pvBuffer = c->raw;
            buffers[0].cbBuffer = (unsigned long)c->raw_len;
            for (int i = 1; i < 4; i++) {
                buffers[i].BufferType = SECBUFFER_EMPTY;
                buffers[i].pvBuffer = NULL;
                buffers[i].cbBuffer = 0;
            }
            SecBufferDesc desc;
            desc.ulVersion = SECBUFFER_VERSION;
            desc.cBuffers = 4;
            desc.pBuffers = buffers;
            SECURITY_STATUS ss = DecryptMessage(&c->ctxt, &desc, 0, NULL);
            if (ss == SEC_E_OK) {
                size_t extra_len = 0;
                for (int i = 0; i < 4; i++) {
                    if (buffers[i].BufferType == SECBUFFER_DATA && buffers[i].pvBuffer != NULL &&
                        buffers[i].cbBuffer > 0) {
                        if (c->plain_len + buffers[i].cbBuffer > sizeof(c->plain)) return -1;
                        memcpy(c->plain + c->plain_len, buffers[i].pvBuffer, buffers[i].cbBuffer);
                        c->plain_len += buffers[i].cbBuffer;
                    } else if (buffers[i].BufferType == SECBUFFER_EXTRA && buffers[i].pvBuffer != NULL) {
                        extra_len = (size_t)buffers[i].cbBuffer;
                        if (extra_len > 0 && extra_len <= c->raw_len) {
                            memmove(c->raw, buffers[i].pvBuffer, extra_len);
                        }
                    }
                }
                c->raw_len = extra_len;
                continue;
            }
            if (ss == SEC_E_INCOMPLETE_MESSAGE) {
                // Receive more bytes below.
            } else if (ss == SEC_I_CONTEXT_EXPIRED) {
                return 0;
            } else {
                return -1;
            }
        }
        if (c->raw_len >= sizeof(c->raw)) return -1;
        int n = recv(c->sock, (char *)c->raw + c->raw_len, (int)(sizeof(c->raw) - c->raw_len), 0);
        if (n == 0) return 0;
        if (n < 0) {
            int err = WSAGetLastError();
            if (err == WSAEINTR) continue;
            if (err == WSAETIMEDOUT) return -2;
            if (err == WSAECONNRESET || err == WSAECONNABORTED) return 0;
            return -1;
        }
        c->raw_len += (size_t)n;
    }
}

int64_t bc_tls_write(int64_t handle, const void *buf, size_t len) {
    BcConn *c = (BcConn *)(intptr_t)handle;
    if (c == NULL || !c->have_ctxt || c->outbuf == NULL || (buf == NULL && len > 0)) return -1;
    const unsigned char *src = (const unsigned char *)buf;
    size_t total = 0;
    while (total < len) {
        size_t chunk = len - total;
        if (chunk > (size_t)c->sizes.cbMaximumMessage) chunk = (size_t)c->sizes.cbMaximumMessage;
        unsigned long header = c->sizes.cbHeader;
        unsigned long trailer = c->sizes.cbTrailer;
        unsigned char *b = c->outbuf;
        memcpy(b + header, src + total, chunk);
        SecBuffer buffers[3];
        buffers[0].BufferType = SECBUFFER_STREAM_HEADER;
        buffers[0].pvBuffer = b;
        buffers[0].cbBuffer = header;
        buffers[1].BufferType = SECBUFFER_DATA;
        buffers[1].pvBuffer = b + header;
        buffers[1].cbBuffer = (unsigned long)chunk;
        buffers[2].BufferType = SECBUFFER_STREAM_TRAILER;
        buffers[2].pvBuffer = b + header + chunk;
        buffers[2].cbBuffer = trailer;
        SecBufferDesc desc;
        desc.ulVersion = SECBUFFER_VERSION;
        desc.cBuffers = 3;
        desc.pBuffers = buffers;
        if (EncryptMessage(&c->ctxt, 0, &desc, 0) != SEC_E_OK)
            return total > 0 ? (int64_t)total : -1;
        unsigned long total_len = buffers[0].cbBuffer + buffers[1].cbBuffer + buffers[2].cbBuffer;
        if (!bc_send_all(c->sock, b, total_len)) return total > 0 ? (int64_t)total : -1;
        total += chunk;
    }
    return (int64_t)total;
}

void bc_tls_close(int64_t handle) {
    BcConn *c = (BcConn *)(intptr_t)handle;
    if (c == NULL) return;
    bc_free_conn(c);
}
