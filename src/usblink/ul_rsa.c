/* ul_rsa: Montgomery modular exponentiation for one PKCS#1 v1.5 signature. See ul_rsa.h. */
#include "ul_rsa.h"

#include <string.h>

typedef unsigned int u32;
typedef unsigned long long u64;

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int ul_rsa_set_hex(u32* out, unsigned words, const char* hex)
{
    size_t len = 0, i;
    unsigned bit = 0;
    while (hex[len] && hex[len] != '\n' && hex[len] != '\r' && hex[len] != ' ') ++len;
    if (!len || len > words * 8) return -1;
    memset(out, 0, words * sizeof(u32));
    for (i = 0; i < len; ++i) {
        int v = hexval((unsigned char)hex[len - 1 - i]);
        if (v < 0) return -1;
        out[bit / 32] |= (u32)v << (bit % 32);
        bit += 4;
    }
    return 0;
}

static const char* line_value(const char* text, const char* name)
{
    size_t n = strlen(name);
    const char* p = text;
    while (p && *p) {
        if (!strncmp(p, name, n) && p[n] == ' ') return p + n + 1;
        p = strchr(p, '\n');
        if (p) ++p;
    }
    return NULL;
}

int ul_rsa_load(const char* text, ul_rsa_key* key, char* pub, size_t pub_size)
{
    const char *n = line_value(text, "n"), *d = line_value(text, "d"), *p = line_value(text, "pub");
    size_t len = 0, nlen = 0;
    if (!n || !d || !p || pub_size < 2 || strncmp(text, "USBLINK-KEY 1\n", sizeof("USBLINK-KEY 1\n") - 1)) return -1;
    while (n[nlen] && n[nlen] != '\n' && n[nlen] != '\r') ++nlen;
    if (nlen < 128 || nlen > UL_RSA_MAX_WORDS * 8 || nlen % 8) return -1;
    memset(key, 0, sizeof(*key));
    key->words = (unsigned)(nlen / 8);
    if (ul_rsa_set_hex(key->n, key->words, n) || ul_rsa_set_hex(key->d, key->words, d)) return -1;
    if (!(key->n[0] & 1) || !(key->n[key->words - 1] >> 31)) return -1; /* odd, full size */
    while (p[len] && p[len] != '\n' && p[len] != '\r') ++len;
    if (!len || len >= pub_size) return -1;
    memcpy(pub, p, len);
    pub[len] = 0;
    return 0;
}

/* ---- arithmetic modulo n ---------------------------------------------------------------------------------------- */

static int geq(const u32* a, const u32* b, unsigned k)
{
    while (k--) {
        if (a[k] != b[k]) return a[k] > b[k];
    }
    return 1;
}

static void sub(u32* a, const u32* b, unsigned k)
{
    u64 borrow = 0;
    unsigned i;
    for (i = 0; i < k; ++i) {
        u64 t = (u64)a[i] - b[i] - borrow;
        a[i] = (u32)t;
        borrow = (t >> 32) & 1;
    }
}

/* r = a * b * R^-1 mod n (CIOS). r must not alias a or b. */
static void mont_mul(u32* r, const u32* a, const u32* b, const u32* n, u32 n0inv, unsigned k)
{
    u32 t[UL_RSA_MAX_WORDS + 2];
    unsigned i, j;
    memset(t, 0, sizeof(u32) * (k + 2));
    for (i = 0; i < k; ++i) {
        u64 c = 0;
        u32 m;
        for (j = 0; j < k; ++j) {
            u64 s = (u64)a[j] * b[i] + t[j] + c;
            t[j] = (u32)s;
            c = s >> 32;
        }
        {
            u64 s = (u64)t[k] + c;
            t[k] = (u32)s;
            t[k + 1] = (u32)(s >> 32);
        }
        m = t[0] * n0inv;
        {
            u64 s = (u64)m * n[0] + t[0];
            c = s >> 32;
        }
        for (j = 1; j < k; ++j) {
            u64 s = (u64)m * n[j] + t[j] + c;
            t[j - 1] = (u32)s;
            c = s >> 32;
        }
        {
            u64 s = (u64)t[k] + c;
            t[k - 1] = (u32)s;
            t[k] = t[k + 1] + (u32)(s >> 32);
        }
    }
    if (t[k] || geq(t, n, k)) sub(t, n, k);
    memcpy(r, t, sizeof(u32) * k);
}

static u32 neg_inverse(u32 n0)
{
    u32 x = 1;
    int i;
    for (i = 0; i < 5; ++i) x *= 2 - n0 * x; /* Newton: x = n0^-1 mod 2^32 */
    return (u32)0 - x;
}

/* rr = R^2 mod n, R = 2^(32k): double 1 modulo n 2*32k times. */
static void r_squared(u32* rr, const u32* n, unsigned k)
{
    unsigned i, j;
    memset(rr, 0, sizeof(u32) * k);
    rr[0] = 1;
    for (i = 0; i < 64 * k; ++i) {
        u32 carry = 0;
        for (j = 0; j < k; ++j) {
            u32 next = rr[j] >> 31;
            rr[j] = (rr[j] << 1) | carry;
            carry = next;
        }
        if (carry || geq(rr, n, k)) sub(rr, n, k);
    }
}

/* out = base^exp mod n (base < n), all little-endian words. */
static void mod_exp(u32* out, const u32* base, const u32* exp, unsigned exp_words, const u32* n, unsigned k)
{
    u32 rr[UL_RSA_MAX_WORDS], x[UL_RSA_MAX_WORDS], acc[UL_RSA_MAX_WORDS], tmp[UL_RSA_MAX_WORDS], one[UL_RSA_MAX_WORDS];
    u32 n0inv = neg_inverse(n[0]);
    int i, started = 0;
    r_squared(rr, n, k);
    mont_mul(x, base, rr, n, n0inv, k);          /* x = base * R */
    memset(one, 0, sizeof(u32) * k);
    one[0] = 1;
    mont_mul(acc, one, rr, n, n0inv, k);         /* acc = R (Montgomery 1) */
    for (i = (int)exp_words * 32 - 1; i >= 0; --i) {
        int bit = (exp[i / 32] >> (i % 32)) & 1;
        if (started) {
            mont_mul(tmp, acc, acc, n, n0inv, k);
            memcpy(acc, tmp, sizeof(u32) * k);
        }
        if (bit) {
            mont_mul(tmp, acc, x, n, n0inv, k);
            memcpy(acc, tmp, sizeof(u32) * k);
            started = 1;
        }
    }
    mont_mul(out, acc, one, n, n0inv, k);        /* leave Montgomery form */
}

static void from_bytes(u32* out, const unsigned char* be, unsigned k)
{
    unsigned i;
    for (i = 0; i < k; ++i) {
        const unsigned char* p = be + (k - 1 - i) * 4;
        out[i] = ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
    }
}

static void to_bytes(unsigned char* be, const u32* in, unsigned k)
{
    unsigned i;
    for (i = 0; i < k; ++i) {
        unsigned char* p = be + (k - 1 - i) * 4;
        p[0] = (unsigned char)(in[i] >> 24);
        p[1] = (unsigned char)(in[i] >> 16);
        p[2] = (unsigned char)(in[i] >> 8);
        p[3] = (unsigned char)in[i];
    }
}

int ul_rsa_sign_token(const ul_rsa_key* key, const unsigned char token[20], unsigned char* sig)
{
    static const unsigned char digest_info[] = {0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2b, 0x0e, 0x03,
                                                0x02, 0x1a, 0x05, 0x00, 0x04, 0x14};
    unsigned char em[UL_RSA_MAX_WORDS * 4];
    u32 m[UL_RSA_MAX_WORDS], s[UL_RSA_MAX_WORDS];
    unsigned k = key->words, len = k * 4, pad;
    if (k < 16 || k > UL_RSA_MAX_WORDS) return -1;
    pad = len - 3 - sizeof(digest_info) - 20;
    em[0] = 0;
    em[1] = 1;
    memset(em + 2, 0xff, pad);
    em[2 + pad] = 0;
    memcpy(em + 3 + pad, digest_info, sizeof(digest_info));
    memcpy(em + 3 + pad + sizeof(digest_info), token, 20);
    from_bytes(m, em, k);
    mod_exp(s, m, key->d, k, key->n, k);
    to_bytes(sig, s, k);
    return 0;
}

int ul_rsa_public(const ul_rsa_key* key, const unsigned char* sig, unsigned char* out)
{
    u32 m[UL_RSA_MAX_WORDS], s[UL_RSA_MAX_WORDS], e[1] = {65537};
    unsigned k = key->words;
    from_bytes(s, sig, k);
    if (geq(s, key->n, k)) return -1;
    mod_exp(m, s, e, 1, key->n, k);
    to_bytes(out, m, k);
    return 0;
}
