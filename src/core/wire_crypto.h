#ifndef GDXY2_WIRE_CRYPTO_H
#define GDXY2_WIRE_CRYPTO_H

/*
 * Layer 2 control-channel protection (TCP):
 *   - handshake: ephemeral X25519 + Ed25519 server signature pinned in client
 *   - transport: XSalsa20-Poly1305 (NaCl secretbox), per-direction keys and counters
 * All symbols are plain C so the same object can be linked into ggulua.dll and
 * openh_Server.exe.
 */

#include <stddef.h>
#ifdef _WIN32
#include <winsock2.h>
#else
typedef int SOCKET;
#endif

#define WIRE_PROTO_VERSION        1
#define WIRE_HELLO_BYTES          60
#define WIRE_REPLY_BYTES          124
#define WIRE_PUBKEY_BYTES         32
#define WIRE_NONCE16_BYTES        16
#define WIRE_SIG_BYTES            64
#define WIRE_KEY_BYTES            32
#define WIRE_TAG_BYTES            16
#define WIRE_HANDSHAKE_TIMEOUT_MS 8000

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WireSession {
    unsigned char keySend[WIRE_KEY_BYTES];
    unsigned char keyRecv[WIRE_KEY_BYTES];
    unsigned long long seqSend;
    unsigned long long seqRecv;
    int initialized;
} WireSession;

/* Pinned Ed25519 public key of the real control server (see tools/wire_keygen.c). */
extern const unsigned char g_wire_server_public_key[WIRE_PUBKEY_BYTES];

/* Perform handshake on an already connected TCP socket. Returns 1 on success, 0 on failure. */
int wire_client_handshake(SOCKET sock, const unsigned char* server_pk,
                          WireSession* out, char* err, size_t errcap);
int wire_server_handshake(SOCKET sock, const unsigned char* server_sk,
                          WireSession* out, char* err, size_t errcap);

/* Seal/open one control packet. plain = [cmd_be16][payload].
 * Return 0 on success, -1 on failure. Caller must serialize calls on the same session. */
unsigned int wire_sealed_len(unsigned int plain_len);
int wire_seal_packet(WireSession* s, const unsigned char* plain, unsigned int plain_len,
                     unsigned char* out, unsigned int out_cap);
int wire_open_packet(WireSession* s, const unsigned char* sealed, unsigned int sealed_len,
                     unsigned char* out, unsigned int out_cap);

void wire_session_clear(WireSession* s);

#ifdef __cplusplus
}
#endif

#endif /* GDXY2_WIRE_CRYPTO_H */