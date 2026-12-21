/*
 * Layer 2 control-channel cryptography (see wire_crypto.h).
 * Uses TweetNaCl (src/core/tweetnacl.c) for X25519/XSalsa20-Poly1305/Ed25519/SHA-512.
 */
#include "wire_crypto.h"
#include "tweetnacl.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#define WIRE_SEND_FLAGS 0
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#ifdef MSG_NOSIGNAL
#define WIRE_SEND_FLAGS MSG_NOSIGNAL
#else
#define WIRE_SEND_FLAGS 0
#endif
#endif

/* Filled in by tools/wire_keygen.c. Must match Server/Server/wire_server_key.h. */
const unsigned char g_wire_server_public_key[WIRE_PUBKEY_BYTES] = {
    0x59,0x9F,0xDD,0x35,0x10,0x82,0xAA,0xAF,0x8B,0x02,0x0F,0xDF,0x9A,0xE5,0xF0,0x70,
    0x84,0xBD,0xF0,0x9F,0xE1,0x5C,0xF5,0xD3,0x33,0x10,0x91,0x0C,0x25,0x46,0x71,0x38
};

/* ==================== CSPRNG for TweetNaCl ==================== */
#ifdef _WIN32
typedef BOOLEAN (WINAPI *RtlGenRandomFn)(PVOID, ULONG);
typedef LONG (WINAPI *BCryptGenRandomFn)(PVOID, PUCHAR, ULONG, ULONG);

void randombytes(unsigned char* x, unsigned long long n)
{
    static RtlGenRandomFn rtlFn = NULL;
    static BCryptGenRandomFn bcryptFn = NULL;
    static int probed = 0;

    if (!x || n == 0)
        return;

    if (!probed)
    {
        HMODULE hAdv = LoadLibraryA("advapi32.dll");
        if (hAdv)
            rtlFn = (RtlGenRandomFn)GetProcAddress(hAdv, "SystemFunction036");
        HMODULE hBc = LoadLibraryA("bcrypt.dll");
        if (hBc)
            bcryptFn = (BCryptGenRandomFn)GetProcAddress(hBc, "BCryptGenRandom");
        probed = 1;
    }

    while (n > 0)
    {
        ULONG chunk = (n > 0x1000000ULL) ? 0x1000000UL : (ULONG)n;
        BOOL ok = FALSE;
        if (rtlFn)
            ok = rtlFn(x, chunk) ? TRUE : FALSE;
        else if (bcryptFn)
            ok = (bcryptFn(NULL, x, chunk, 0x00000002UL) == 0) ? TRUE : FALSE;
        if (!ok)
        {
            /* Never silently return predictable bytes for key material. */
            abort();
        }
        x += chunk;
        n -= chunk;
    }
}
#else
void randombytes(unsigned char* x, unsigned long long n)
{
    int fd;
    if (!x || n == 0)
        return;

    /* Android / iOS both expose the kernel CSPRNG through /dev/urandom. */
    fd = open("/dev/urandom", O_RDONLY);
    if (fd < 0)
        abort();

    while (n > 0)
    {
        size_t chunk = (n > 1048576ULL) ? 1048576u : (size_t)n;
        ssize_t ret = read(fd, x, chunk);
        if (ret > 0)
        {
            x += ret;
            n -= (unsigned long long)ret;
            continue;
        }
        if (ret < 0 && errno == EINTR)
            continue;
        close(fd);
        abort();
    }
    close(fd);
}
#endif

/* ==================== helpers ==================== */
static void wire_set_err(char* err, size_t cap, const char* msg)
{
    if (!err || cap == 0)
        return;
    strncpy(err, msg ? msg : "unknown", cap - 1);
    err[cap - 1] = 0;
}

static int is_all_zero(const unsigned char* p, size_t n)
{
    size_t i;
    for (i = 0; i < n; ++i)
        if (p[i] != 0)
            return 0;
    return 1;
}

static void put_be64(unsigned char* p, unsigned long long v)
{
    int i;
    for (i = 7; i >= 0; --i)
    {
        p[i] = (unsigned char)(v & 0xFF);
        v >>= 8;
    }
}

static void wipe(void* p, size_t n)
{
    volatile unsigned char* v = (volatile unsigned char*)p;
    while (n--)
        *v++ = 0;
}

static int wire_sock_send_all(SOCKET s, const unsigned char* buf, int len)
{
    int total = 0;
    while (total < len)
    {
#ifdef _WIN32
        int ret = send(s, (const char*)buf + total, len - total, 0);
#else
        ssize_t ret = send(s, (const void*)(buf + total), (size_t)(len - total), WIRE_SEND_FLAGS);
#endif
        if (ret <= 0)
            return 0;
        total += (int)ret;
    }
    return 1;
}

static int wire_sock_recv_all_timeout(SOCKET s, unsigned char* buf, int len, int timeout_ms)
{
#ifdef _WIN32
    DWORD oldTimeout = 0;
    int oldLen = sizeof(oldTimeout);
    DWORD newTimeout = (DWORD)timeout_ms;
    int total = 0;
    int ok = 0;

    getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&oldTimeout, &oldLen);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&newTimeout, sizeof(newTimeout));

    while (total < len)
    {
        int ret = recv(s, (char*)buf + total, len - total, 0);
        if (ret > 0)
        {
            total += ret;
            continue;
        }
        if (ret < 0 && WSAGetLastError() == WSAEINTR)
            continue;
        break;
    }
    if (total == len)
        ok = 1;

    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (char*)&oldTimeout, oldLen);
    return ok;
#else
    struct timeval oldTimeout;
    socklen_t oldLen = sizeof(oldTimeout);
    struct timeval newTimeout;
    int total = 0;
    int ok = 0;

    memset(&oldTimeout, 0, sizeof(oldTimeout));
    newTimeout.tv_sec = timeout_ms / 1000;
    newTimeout.tv_usec = (timeout_ms % 1000) * 1000;
    getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (void*)&oldTimeout, &oldLen);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const void*)&newTimeout, sizeof(newTimeout));

    while (total < len)
    {
        ssize_t ret = recv(s, buf + total, (size_t)(len - total), 0);
        if (ret > 0)
        {
            total += (int)ret;
            continue;
        }
        if (ret < 0 && errno == EINTR)
            continue;
        break;
    }
    if (total == len)
        ok = 1;

    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const void*)&oldTimeout, oldLen);
    return ok;
#endif
}

/* signature input = "GDXY2-HS-V1|" || hello(60) || serverPub(32) || serverNonce(16) */
static void build_sign_hash(const unsigned char hello[WIRE_HELLO_BYTES],
                            const unsigned char spub[WIRE_PUBKEY_BYTES],
                            const unsigned char snonce[WIRE_NONCE16_BYTES],
                            unsigned char hashOut[64])
{
    static const char label[] = "GDXY2-HS-V1|";
    unsigned char buf[(sizeof(label) - 1) + WIRE_HELLO_BYTES + WIRE_PUBKEY_BYTES + WIRE_NONCE16_BYTES];
    unsigned int off = 0;
    memcpy(buf + off, label, sizeof(label) - 1); off += (unsigned int)(sizeof(label) - 1);
    memcpy(buf + off, hello, WIRE_HELLO_BYTES); off += WIRE_HELLO_BYTES;
    memcpy(buf + off, spub, WIRE_PUBKEY_BYTES); off += WIRE_PUBKEY_BYTES;
    memcpy(buf + off, snonce, WIRE_NONCE16_BYTES); off += WIRE_NONCE16_BYTES;
    crypto_hash(hashOut, buf, off);
    wipe(buf, sizeof(buf));
}

/* KDF input = "GDXY2-KDF-V1|" || shared(32) || hello(60) || spub(32) || snonce(16); SHA-512 -> 64 bytes */
static void derive_direction_keys(const unsigned char shared[WIRE_KEY_BYTES],
                                  const unsigned char hello[WIRE_HELLO_BYTES],
                                  const unsigned char spub[WIRE_PUBKEY_BYTES],
                                  const unsigned char snonce[WIRE_NONCE16_BYTES],
                                  unsigned char keyC2S[WIRE_KEY_BYTES],
                                  unsigned char keyS2C[WIRE_KEY_BYTES])
{
    static const char label[] = "GDXY2-KDF-V1|";
    unsigned char buf[(sizeof(label) - 1) + WIRE_KEY_BYTES + WIRE_HELLO_BYTES + WIRE_PUBKEY_BYTES + WIRE_NONCE16_BYTES];
    unsigned char h[64];
    unsigned int off = 0;
    memcpy(buf + off, label, sizeof(label) - 1); off += (unsigned int)(sizeof(label) - 1);
    memcpy(buf + off, shared, WIRE_KEY_BYTES); off += WIRE_KEY_BYTES;
    memcpy(buf + off, hello, WIRE_HELLO_BYTES); off += WIRE_HELLO_BYTES;
    memcpy(buf + off, spub, WIRE_PUBKEY_BYTES); off += WIRE_PUBKEY_BYTES;
    memcpy(buf + off, snonce, WIRE_NONCE16_BYTES); off += WIRE_NONCE16_BYTES;
    crypto_hash(h, buf, off);
    memcpy(keyC2S, h, WIRE_KEY_BYTES);
    memcpy(keyS2C, h + WIRE_KEY_BYTES, WIRE_KEY_BYTES);
    wipe(buf, sizeof(buf));
    wipe(h, sizeof(h));
}

/* ==================== handshake ==================== */
int wire_client_handshake(SOCKET sock, const unsigned char* server_pk,
                          WireSession* out, char* err, size_t errcap)
{
    unsigned char cpub[WIRE_PUBKEY_BYTES];
    unsigned char cpriv[WIRE_PUBKEY_BYTES];
    unsigned char hello[WIRE_HELLO_BYTES];
    unsigned char reply[WIRE_REPLY_BYTES];
    unsigned char spub[WIRE_PUBKEY_BYTES];
    unsigned char snonce[WIRE_NONCE16_BYTES];
    unsigned char sig[WIRE_SIG_BYTES];
    unsigned char hash[64];
    unsigned char sm[WIRE_SIG_BYTES + 64];
    unsigned char opened[WIRE_SIG_BYTES + 64];
    unsigned long long mlen = 0;
    unsigned char shared[WIRE_KEY_BYTES];
    unsigned char keyC2S[WIRE_KEY_BYTES];
    unsigned char keyS2C[WIRE_KEY_BYTES];
    int ok = 0;

    if (!out)
        return 0;
    memset(out, 0, sizeof(*out));
    if (err && errcap)
        err[0] = 0;
    if (!server_pk || is_all_zero(server_pk, WIRE_PUBKEY_BYTES))
    {
        wire_set_err(err, errcap, "pinned server public key missing");
        return 0;
    }

    crypto_box_keypair(cpub, cpriv);

    memset(hello, 0, sizeof(hello));
    memcpy(hello, "GDXY2EC1", 8);
    hello[8] = (unsigned char)WIRE_PROTO_VERSION;
    memcpy(hello + 12, cpub, WIRE_PUBKEY_BYTES);
    randombytes(hello + 44, WIRE_NONCE16_BYTES);

    if (!wire_sock_send_all(sock, hello, WIRE_HELLO_BYTES))
    {
        wire_set_err(err, errcap, "send hello failed");
        goto cleanup;
    }
    if (!wire_sock_recv_all_timeout(sock, reply, WIRE_REPLY_BYTES, WIRE_HANDSHAKE_TIMEOUT_MS))
    {
        wire_set_err(err, errcap, "recv hello reply failed/timeout");
        goto cleanup;
    }
    if (memcmp(reply, "GDXY2ER1", 8) != 0 || reply[8] != (unsigned char)WIRE_PROTO_VERSION)
    {
        wire_set_err(err, errcap, "server reply magic/version mismatch");
        goto cleanup;
    }

    memcpy(spub, reply + 12, WIRE_PUBKEY_BYTES);
    memcpy(snonce, reply + 44, WIRE_NONCE16_BYTES);
    memcpy(sig, reply + 60, WIRE_SIG_BYTES);
    if (is_all_zero(spub, WIRE_PUBKEY_BYTES))
    {
        wire_set_err(err, errcap, "server ephemeral key invalid");
        goto cleanup;
    }

    build_sign_hash(hello, spub, snonce, hash);
    memcpy(sm, sig, WIRE_SIG_BYTES);
    memcpy(sm + WIRE_SIG_BYTES, hash, 64);
    if (crypto_sign_open(opened, &mlen, sm, sizeof(sm), server_pk) != 0 ||
        mlen != 64 || memcmp(opened, hash, 64) != 0)
    {
        wire_set_err(err, errcap, "server signature verify failed (fake server?)");
        goto cleanup;
    }

    if (crypto_box_beforenm(shared, spub, cpriv) != 0 || is_all_zero(shared, WIRE_KEY_BYTES))
    {
        wire_set_err(err, errcap, "key agreement failed");
        goto cleanup;
    }

    derive_direction_keys(shared, hello, spub, snonce, keyC2S, keyS2C);
    memcpy(out->keySend, keyC2S, WIRE_KEY_BYTES);
    memcpy(out->keyRecv, keyS2C, WIRE_KEY_BYTES);
    out->seqSend = 0;
    out->seqRecv = 0;
    out->initialized = 1;
    ok = 1;

cleanup:
    wipe(cpriv, sizeof(cpriv));
    wipe(shared, sizeof(shared));
    wipe(keyC2S, sizeof(keyC2S));
    wipe(keyS2C, sizeof(keyS2C));
    wipe(hash, sizeof(hash));
    return ok;
}

int wire_server_handshake(SOCKET sock, const unsigned char* server_sk,
                          WireSession* out, char* err, size_t errcap)
{
    unsigned char hello[WIRE_HELLO_BYTES];
    unsigned char reply[WIRE_REPLY_BYTES];
    unsigned char cpub[WIRE_PUBKEY_BYTES];
    unsigned char spub[WIRE_PUBKEY_BYTES];
    unsigned char spriv[WIRE_PUBKEY_BYTES];
    unsigned char snonce[WIRE_NONCE16_BYTES];
    unsigned char hash[64];
    unsigned char sm[WIRE_SIG_BYTES + 64];
    unsigned long long smlen = 0;
    unsigned char shared[WIRE_KEY_BYTES];
    unsigned char keyC2S[WIRE_KEY_BYTES];
    unsigned char keyS2C[WIRE_KEY_BYTES];
    int ok = 0;

    if (!out)
        return 0;
    memset(out, 0, sizeof(*out));
    if (err && errcap)
        err[0] = 0;
    if (!server_sk)
    {
        wire_set_err(err, errcap, "server signing key missing");
        return 0;
    }

    if (!wire_sock_recv_all_timeout(sock, hello, WIRE_HELLO_BYTES, WIRE_HANDSHAKE_TIMEOUT_MS))
    {
        wire_set_err(err, errcap, "recv hello failed/timeout (old client?)");
        goto cleanup;
    }
    if (memcmp(hello, "GDXY2EC1", 8) != 0 || hello[8] != (unsigned char)WIRE_PROTO_VERSION)
    {
        wire_set_err(err, errcap, "bad hello magic/version (old client or attack)");
        goto cleanup;
    }
    memcpy(cpub, hello + 12, WIRE_PUBKEY_BYTES);
    if (is_all_zero(cpub, WIRE_PUBKEY_BYTES))
    {
        wire_set_err(err, errcap, "client ephemeral key invalid");
        goto cleanup;
    }

    crypto_box_keypair(spub, spriv);
    randombytes(snonce, WIRE_NONCE16_BYTES);

    memset(reply, 0, sizeof(reply));
    memcpy(reply, "GDXY2ER1", 8);
    reply[8] = (unsigned char)WIRE_PROTO_VERSION;
    memcpy(reply + 12, spub, WIRE_PUBKEY_BYTES);
    memcpy(reply + 44, snonce, WIRE_NONCE16_BYTES);

    build_sign_hash(hello, spub, snonce, hash);
    if (crypto_sign(sm, &smlen, hash, 64, server_sk) != 0 || smlen != WIRE_SIG_BYTES + 64)
    {
        wire_set_err(err, errcap, "server sign failed");
        goto cleanup;
    }
    memcpy(reply + 60, sm, WIRE_SIG_BYTES);

    if (!wire_sock_send_all(sock, reply, WIRE_REPLY_BYTES))
    {
        wire_set_err(err, errcap, "send hello reply failed");
        goto cleanup;
    }

    if (crypto_box_beforenm(shared, cpub, spriv) != 0 || is_all_zero(shared, WIRE_KEY_BYTES))
    {
        wire_set_err(err, errcap, "key agreement failed");
        goto cleanup;
    }

    derive_direction_keys(shared, hello, spub, snonce, keyC2S, keyS2C);
    memcpy(out->keySend, keyS2C, WIRE_KEY_BYTES);
    memcpy(out->keyRecv, keyC2S, WIRE_KEY_BYTES);
    out->seqSend = 0;
    out->seqRecv = 0;
    out->initialized = 1;
    ok = 1;

cleanup:
    wipe(spriv, sizeof(spriv));
    wipe(shared, sizeof(shared));
    wipe(keyC2S, sizeof(keyC2S));
    wipe(keyS2C, sizeof(keyS2C));
    wipe(hash, sizeof(hash));
    return ok;
}

/* ==================== record protection ==================== */
unsigned int wire_sealed_len(unsigned int plain_len)
{
    return plain_len + WIRE_TAG_BYTES;
}

int wire_seal_packet(WireSession* s, const unsigned char* plain, unsigned int plain_len,
                     unsigned char* out, unsigned int out_cap)
{
    unsigned char nonce[24];
    unsigned char* work = NULL;
    unsigned int d;
    int rc = -1;

    if (!s || !s->initialized || !out || (plain_len > 0 && !plain))
        return -1;
    if (out_cap < plain_len + WIRE_TAG_BYTES)
        return -1;

    memset(nonce, 0, sizeof(nonce));
    put_be64(nonce + 16, s->seqSend);

    d = 32 + plain_len;
    work = (unsigned char*)malloc(d);
    if (!work)
        return -1;
    memset(work, 0, 32);
    if (plain_len > 0)
        memcpy(work + 32, plain, plain_len);

    if (crypto_secretbox(work, work, d, nonce, s->keySend) == 0)
    {
        /* work[0..15] = 0, work[16..31] = 16-byte tag, work[32..] = ciphertext */
        memcpy(out, work + 16, plain_len + WIRE_TAG_BYTES);
        s->seqSend++;
        rc = 0;
    }
    wipe(work, d);
    free(work);
    return rc;
}

int wire_open_packet(WireSession* s, const unsigned char* sealed, unsigned int sealed_len,
                     unsigned char* out, unsigned int out_cap)
{
    unsigned char nonce[24];
    unsigned char* work = NULL;
    unsigned int plain_len;
    unsigned int d;
    int rc = -1;

    if (!s || !s->initialized || !sealed || sealed_len < WIRE_TAG_BYTES)
        return -1;
    plain_len = sealed_len - WIRE_TAG_BYTES;
    if (out_cap < plain_len || (plain_len > 0 && !out))
        return -1;

    memset(nonce, 0, sizeof(nonce));
    put_be64(nonce + 16, s->seqRecv);

    d = sealed_len + 16;
    work = (unsigned char*)malloc(d);
    if (!work)
        return -1;
    memset(work, 0, 16);
    memcpy(work + 16, sealed, sealed_len);

    if (crypto_secretbox_open(work, work, d, nonce, s->keyRecv) == 0)
    {
        if (plain_len > 0)
            memcpy(out, work + 32, plain_len);
        s->seqRecv++;
        rc = 0;
    }
    wipe(work, d);
    free(work);
    return rc;
}

void wire_session_clear(WireSession* s)
{
    if (s)
        wipe(s, sizeof(*s));
}