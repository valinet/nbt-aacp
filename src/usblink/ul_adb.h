/* ul_adb: the host side of Android's ADB protocol, just enough for the USB link.
 *
 * The head unit is the USB host. With USB debugging on, a phone in Android Open Accessory mode (18d1:2d01) shows a
 * second interface next to Android Auto's: ADB (class ff/42/01). Over it the head unit asks the phone's adbd to open
 * "tcp:<port>", which adbd connects to 127.0.0.1:<port> on the phone, where the phone tool listens. Each such stream starts
 * idle with a greeting line; when the listener writes "SSH\n" the head unit connects the stream to its own sshd
 * (127.0.0.1:22) and answers "OK\n". From then on the stream carries the SSH client's ordinary session.
 *
 * Nothing here knows about USB: the transport is two blocking functions, so the host tests run the same code over
 * TCP against a fake adbd. Only the main thread writes; a reader thread reads.
 */
#ifndef UL_ADB_H
#define UL_ADB_H

#include "ul_rsa.h"

#define UL_GREETING "USBLINK1"
#define UL_PHONE_PORT 47622
#define UL_MAX_DATA 65536u
#define UL_MAX_STREAMS 4

typedef struct ul_transport {
    void* ctx;
    /* One bulk OUT transfer of len bytes (len may be 0 only if the transport sends zero-length packets). */
    int (*write)(void* ctx, const unsigned char* buf, unsigned len);
    /* One bulk IN transfer of at most len bytes; *got receives the count (0 is allowed). Blocks. */
    int (*read)(void* ctx, unsigned char* buf, unsigned len, unsigned* got);
    /* Makes a blocked read return with an error (called from the main thread when stopping). */
    void (*abort)(void* ctx);
} ul_transport;

typedef struct ul_config {
    const ul_rsa_key* key;
    const char* public_key;   /* Android's "<base64> <name>" line, sent once if the signature is not yet accepted */
    unsigned short phone_port;
    unsigned short ssh_port;
    const char* version;
    unsigned approve_ms;      /* how long to wait for "Allow USB debugging?" on the phone */
    unsigned open_retry_ms;   /* pause after the phone refused a stream (phone listener absent) */
    int (*keep_running)(void* ctx);   /* polled about every 250 ms; 0 ends the session */
    void* keep_ctx;
    void (*status)(void* ctx, const char* state, unsigned streams);  /* may be NULL */
    void (*log)(void* ctx, const char* line);                         /* may be NULL */
    void* status_ctx;
} ul_config;

enum ul_result {
    UL_STOPPED = 0,       /* keep_running said stop */
    UL_LINK_LOST = 1,     /* transport read or write failed (unplugged, reset, aborted) */
    UL_PROTOCOL = 2,      /* the phone sent something that is not ADB */
    UL_NOT_APPROVED = 3,  /* the public key was offered and the phone did not accept it in time */
    UL_NO_ANSWER = 4,     /* no CNXN or AUTH after connecting */
    UL_INTERNAL = 5
};

int ul_adb_run(const ul_transport* t, const ul_config* c);

/* Exposed for the tests. */
unsigned ul_adb_checksum(const unsigned char* data, unsigned len);

#endif
