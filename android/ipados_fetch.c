/* Android: Install iPadOS. The two OS images DroidVM's iPadOS board boots are fetched on the tablet
   from Apple's own iPadOS 27.0.1 restore image (nothing of Apple's is hosted by Henge):

   1. the zip's directory is read with ranged requests, which gives where each member's bytes are;
   2. the member (an Apple Encrypted Archive) is downloaded over several connections, resumable;
   3. its key comes the way macOS's own tools get it: the archive names a key URL on Apple's
      wkms-public.apple.com, whose P-256 key opens (HPKE) the wrapped key the archive carries;
   4. the archive is decrypted (AEA profile 1: HKDF-SHA256 key tree, AES-256-CTR, HMAC-SHA256 over every
      header and segment, LZFSE segments), checked against the expected SHA-256, and the archive deleted.

   Format as in blacktop/ipsw pkg/aea (MIT) and RFC 9180 (HPKE). */
#include "ipados_fetch.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include <mbedtls/aes.h>
#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/ecdh.h>
#include <mbedtls/ecp.h>
#include <mbedtls/entropy.h>
#include <mbedtls/gcm.h>
#include <mbedtls/hkdf.h>
#include <mbedtls/md.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

#include "fetch.h"
#include "lzfse.h"

static const char *IPSW =
    "https://updates.cdn-apple.com/2026FallFCS/6074e110-d48d-40c2-b0e8-b611520941a3/"
    "iPad17,1,iPad17,2,iPad17,3,iPad17,4_27.0.1_24A446_Restore.ipsw";
static const char *KEY_HOST = "https://wkms-public.apple.com/";

typedef struct { const char *member, *out, *label; uint64_t size; const char *sha256; } Image;
/* The larger first: at most one archive and its image are on disk at once (about 18 GB at the peak). */
static const Image images[] = {
    {"043-68950-668.dmg.aea", "os.img", "iPadOS", 9613344768ull,
     "8a12cdad43f8f0d33dadcf01a800a560222baf40c05f71374c460ba57ba3a739"},
    {"043-69086-713.dmg.aea", "systemos.img", "iPadOS system", 6016729088ull,
     "d5b4873d35c85f96eaafaa31c59602b485afe33b5067eff1af67ba31204cdb4a"},
};

static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t u64(const uint8_t *p) { return u32(p) | (uint64_t)u32(p + 4) << 32; }
static void le32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> 8 * i); }
static void le64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> 8 * i); }

/* ---- where a stored member's bytes are in the remote zip ---- */

static int zip_member(const char *url, uint64_t size, const char *name, uint64_t *off, uint64_t *len) {
    uint64_t tail = size < (128 << 10) ? size : 128 << 10;
    uint8_t *t = NULL, *cd = NULL, *lh = NULL;
    size_t n;
    int r = -1;
    if (hv_fetch(url, size - tail, tail, &t, &n) != 0) return -1;
    long e = -1;
    for (long i = (long)n - 22; i >= 0; i--)
        if (u32(t + i) == 0x06054b50) { e = i; break; }
    if (e < 0) goto out;
    uint64_t cd_size = u32(t + e + 12), cd_off = u32(t + e + 16);
    if (cd_off == 0xffffffffu || cd_size == 0xffffffffu || u16(t + e + 10) == 0xffff) {
        if (e < 20 || u32(t + e - 20) != 0x07064b50) goto out;
        uint64_t z = u64(t + e - 20 + 8);
        uint8_t *z64;
        size_t zn;
        if (hv_fetch(url, z, 56, &z64, &zn) != 0) goto out;
        int ok = u32(z64) == 0x06064b50;
        cd_size = u64(z64 + 40), cd_off = u64(z64 + 48);
        free(z64);
        if (!ok) goto out;
    }
    if (cd_size > (64u << 20) || cd_off + cd_size > size) goto out;
    if (hv_fetch(url, cd_off, cd_size, &cd, &n) != 0) goto out;
    size_t nl = strlen(name);
    for (size_t i = 0; i + 46 <= n && u32(cd + i) == 0x02014b50;) {
        uint16_t method = u16(cd + i + 10), fl = u16(cd + i + 28), xl = u16(cd + i + 30), cl = u16(cd + i + 32);
        uint64_t csize = u32(cd + i + 20), usize = u32(cd + i + 24), lho = u32(cd + i + 42);
        const uint8_t *fname = cd + i + 46, *x = fname + fl;
        if (i + 46 + fl + xl + cl > n) break;
        int match = fl >= nl && !memcmp(fname + fl - nl, name, nl) && (fl == nl || fname[fl - nl - 1] == '/');
        if (match) {
            for (const uint8_t *q = x; q + 4 <= x + xl;) { /* zip64: the fields that didn't fit, in order */
                uint16_t id = u16(q), sz = u16(q + 2);
                const uint8_t *v = q + 4;
                if (id == 1) {
                    if (usize == 0xffffffffu && v + 8 <= q + 4 + sz) usize = u64(v), v += 8;
                    if (csize == 0xffffffffu && v + 8 <= q + 4 + sz) csize = u64(v), v += 8;
                    if (lho == 0xffffffffu && v + 8 <= q + 4 + sz) lho = u64(v), v += 8;
                }
                q += 4 + sz;
            }
            if (method != 0 || csize != usize) {
                fprintf(stderr, "henge: %s is compressed in the restore image (method %u); not supported\n", name, method);
                goto out;
            }
            if (hv_fetch(url, lho, 30, &lh, &n) != 0 || u32(lh) != 0x04034b50) goto out;
            *off = lho + 30 + u16(lh + 26) + u16(lh + 28);
            *len = csize;
            r = *off + *len <= size ? 0 : -1;
            goto out;
        }
        i += 46 + fl + xl + cl;
    }
    fprintf(stderr, "henge: %s isn't in the restore image\n", name);
out:
    free(t), free(cd), free(lh);
    return r;
}

/* ---- crypto helpers ---- */

static const mbedtls_md_info_t *sha256_md(void) { return mbedtls_md_info_from_type(MBEDTLS_MD_SHA256); }

static void hmac_parts(const uint8_t *key, size_t kn, const uint8_t *const *parts, const size_t *lens, int k, uint8_t out[32]) {
    mbedtls_md_context_t c;
    mbedtls_md_init(&c);
    mbedtls_md_setup(&c, sha256_md(), 1);
    mbedtls_md_hmac_starts(&c, key, kn);
    for (int i = 0; i < k; i++) mbedtls_md_hmac_update(&c, parts[i], lens[i]);
    mbedtls_md_hmac_finish(&c, out);
    mbedtls_md_free(&c);
}

/* HMAC(key, salt || data || le64(len(salt))) */
static void mac_with_salt(const uint8_t key[32], const uint8_t *data, size_t dn, const uint8_t *salt, size_t sn, uint8_t out[32]) {
    uint8_t l[8];
    le64(l, sn);
    const uint8_t *p[3] = {salt, data, l};
    size_t n[3] = {sn, dn, 8};
    hmac_parts(key, 32, p, n, 3, out);
}

static int hkdf(const uint8_t *ikm, size_t in, const uint8_t *salt, size_t sn, const uint8_t *info, size_t fn, uint8_t *out, size_t on) {
    return mbedtls_hkdf(sha256_md(), salt, sn, ikm, in, info, fn, out, on);
}

static int same(const uint8_t *a, const uint8_t *b, size_t n) {
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
    return d == 0;
}

static void ctr(const uint8_t key[32], const uint8_t iv[16], const uint8_t *in, uint8_t *out, size_t n) {
    mbedtls_aes_context a;
    mbedtls_aes_init(&a);
    mbedtls_aes_setkey_enc(&a, key, 256);
    uint8_t nonce[16], block[16];
    size_t off = 0;
    memcpy(nonce, iv, 16);
    mbedtls_aes_crypt_ctr(&a, n, &off, nonce, block, in, out);
    mbedtls_aes_free(&a);
}

/* ---- HPKE base mode (RFC 9180): DHKEM(P-256, HKDF-SHA256), HKDF-SHA256, AES-256-GCM ---- */

static const uint8_t KEM_SUITE[] = {'K', 'E', 'M', 0x00, 0x10};
static const uint8_t HPKE_SUITE[] = {'H', 'P', 'K', 'E', 0x00, 0x10, 0x00, 0x01, 0x00, 0x02};

static void labeled_extract(const uint8_t *suite, size_t sl, const uint8_t *salt, size_t sn, const char *label,
                            const uint8_t *ikm, size_t in, uint8_t out[32]) {
    static const uint8_t zero[32];
    const uint8_t *p[4] = {(const uint8_t *)"HPKE-v1", suite, (const uint8_t *)label, ikm};
    size_t n[4] = {7, sl, strlen(label), in};
    hmac_parts(sn ? salt : zero, sn ? sn : 32, p, n, 4, out);
}

static int labeled_expand(const uint8_t *suite, size_t sl, const uint8_t prk[32], const char *label, const uint8_t *info,
                          size_t fn, uint8_t *out, size_t on) {
    uint8_t buf[256];
    size_t ll = strlen(label);
    if (2 + 7 + sl + ll + fn > sizeof buf) return -1;
    buf[0] = (uint8_t)(on >> 8), buf[1] = (uint8_t)on;
    memcpy(buf + 2, "HPKE-v1", 7);
    memcpy(buf + 9, suite, sl);
    memcpy(buf + 9 + sl, label, ll);
    memcpy(buf + 9 + sl + ll, info, fn);
    return mbedtls_hkdf_expand(sha256_md(), prk, 32, buf, 9 + sl + ll + fn, out, on);
}

static int rng(void *ctx, unsigned char *out, size_t n) { return mbedtls_ctr_drbg_random(ctx, out, n); }

static int hpke_open(const char *pem, size_t pem_len, const uint8_t *enc, size_t en, const uint8_t *ct, size_t cn, uint8_t key[32]) {
    int r = -1;
    mbedtls_pk_context pk;
    mbedtls_entropy_context ent;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_ecp_point peer, me;
    mbedtls_mpi z;
    mbedtls_pk_init(&pk), mbedtls_entropy_init(&ent), mbedtls_ctr_drbg_init(&drbg);
    mbedtls_ecp_point_init(&peer), mbedtls_ecp_point_init(&me), mbedtls_mpi_init(&z);
    uint8_t dh[32], pkrm[65], ctxbuf[130], eae[32], shared[32], psk[32], inf[32], ctx[65], secret[32], k[32], nonce[12];
    if (mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &ent, (const uint8_t *)"henge-hpke", 10) != 0) goto out;
    char *p = malloc(pem_len + 1);
    if (!p) goto out;
    memcpy(p, pem, pem_len), p[pem_len] = 0;
    int pr = mbedtls_pk_parse_key(&pk, (const uint8_t *)p, pem_len + 1, NULL, 0, rng, &drbg);
    free(p);
    if (pr != 0 || mbedtls_pk_get_type(&pk) != MBEDTLS_PK_ECKEY) goto out;
    mbedtls_ecp_keypair *kp = mbedtls_pk_ec(pk);
    if (kp->MBEDTLS_PRIVATE(grp).id != MBEDTLS_ECP_DP_SECP256R1 || en != 65 || cn < 16) goto out;
    size_t ol;
    if (mbedtls_ecp_point_read_binary(&kp->MBEDTLS_PRIVATE(grp), &peer, enc, en) != 0 ||
        mbedtls_ecp_check_pubkey(&kp->MBEDTLS_PRIVATE(grp), &peer) != 0 ||
        mbedtls_ecdh_compute_shared(&kp->MBEDTLS_PRIVATE(grp), &z, &peer, &kp->MBEDTLS_PRIVATE(d), rng, &drbg) != 0 ||
        mbedtls_mpi_write_binary(&z, dh, 32) != 0 ||
        mbedtls_ecp_mul(&kp->MBEDTLS_PRIVATE(grp), &me, &kp->MBEDTLS_PRIVATE(d), &kp->MBEDTLS_PRIVATE(grp).G, rng, &drbg) != 0 ||
        mbedtls_ecp_point_write_binary(&kp->MBEDTLS_PRIVATE(grp), &me, MBEDTLS_ECP_PF_UNCOMPRESSED, &ol, pkrm, sizeof pkrm) != 0 ||
        ol != 65)
        goto out;
    labeled_extract(KEM_SUITE, sizeof KEM_SUITE, NULL, 0, "eae_prk", dh, 32, eae);
    memcpy(ctxbuf, enc, 65), memcpy(ctxbuf + 65, pkrm, 65);
    if (labeled_expand(KEM_SUITE, sizeof KEM_SUITE, eae, "shared_secret", ctxbuf, 130, shared, 32) != 0) goto out;
    labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, NULL, 0, "psk_id_hash", NULL, 0, psk);
    labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, NULL, 0, "info_hash", NULL, 0, inf);
    ctx[0] = 0, memcpy(ctx + 1, psk, 32), memcpy(ctx + 33, inf, 32);
    labeled_extract(HPKE_SUITE, sizeof HPKE_SUITE, shared, 32, "secret", NULL, 0, secret);
    if (labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, "key", ctx, 65, k, 32) != 0 ||
        labeled_expand(HPKE_SUITE, sizeof HPKE_SUITE, secret, "base_nonce", ctx, 65, nonce, 12) != 0)
        goto out;
    if (cn - 16 != 32) goto out;
    mbedtls_gcm_context g;
    mbedtls_gcm_init(&g);
    if (mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, k, 256) == 0 &&
        mbedtls_gcm_auth_decrypt(&g, 32, nonce, 12, NULL, 0, ct + 32, 16, ct, key) == 0)
        r = 0;
    mbedtls_gcm_free(&g);
out:
    mbedtls_pk_free(&pk), mbedtls_ctr_drbg_free(&drbg), mbedtls_entropy_free(&ent);
    mbedtls_ecp_point_free(&peer), mbedtls_ecp_point_free(&me), mbedtls_mpi_free(&z);
    return r;
}

/* ---- the archive's key ---- */

/* The value of "field": "..." in a small JSON object, with \-escapes dropped; malloc'd or NULL. */
static char *json_string(const char *js, size_t n, const char *field) {
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", field);
    const char *end = js + n, *p = NULL;
    for (const char *q = js; q + strlen(pat) <= end; q++)
        if (!memcmp(q, pat, strlen(pat))) { p = q + strlen(pat); break; }
    if (!p) return NULL;
    while (p < end && (*p == ' ' || *p == ':' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    if (p >= end || *p != '"') return NULL;
    char *out = malloc((size_t)(end - p)), *o = out;
    if (!out) return NULL;
    for (p++; p < end && *p != '"'; p++) {
        if (*p == '\\' && p + 1 < end) p++;
        *o++ = *p;
    }
    *o = 0;
    return out;
}

static int b64(const char *s, uint8_t *out, size_t cap, size_t *n) {
    return mbedtls_base64_decode(out, cap, n, (const uint8_t *)s, strlen(s)) == 0 ? 0 : -1;
}

/* Reads the auth data at the start of the archive (head), fetches Apple's key, opens the wrapped key. */
static int archive_key(const uint8_t *head, size_t hn, uint8_t key[32]) {
    if (hn < 12 || memcmp(head, "AEA1", 4)) { fprintf(stderr, "henge: not an Apple Encrypted Archive\n"); return -1; }
    uint32_t size = u32(head + 8);
    if (12 + (size_t)size > hn) return -1;
    const uint8_t *raw = head + 12;
    char *url = NULL, *resp = NULL;
    size_t resp_n = 0;
    for (uint32_t at = 0; at + 4 <= size;) {
        uint32_t n = u32(raw + at);
        if (n < 4 || at + n > size) break;
        const char *k = (const char *)raw + at + 4;
        size_t kl = strnlen(k, n - 4);
        const char *v = k + kl + 1;
        size_t vl = n - 4 > kl + 1 ? n - 4 - kl - 1 : 0;
        while (vl && !v[vl - 1]) vl--;
        if (!strcmp(k, "com.apple.wkms.fcs-key-url") && !url) url = strndup(v, vl);
        if (!strcmp(k, "com.apple.wkms.fcs-response") && !resp) resp = malloc(vl + 1), memcpy(resp, v, vl), resp[vl] = 0, resp_n = vl;
        at += n;
    }
    int r = -1;
    uint8_t *pem = NULL;
    size_t pn;
    char *enc_s = NULL, *wrapped_s = NULL;
    uint8_t enc[128], wrapped[128];
    size_t en, wn;
    if (!url || !resp) { fprintf(stderr, "henge: the archive names no key\n"); goto out; }
    if (strncmp(url, KEY_HOST, strlen(KEY_HOST)) || strpbrk(url, " \t\r\n\"'\\@")) {
        fprintf(stderr, "henge: the archive's key isn't on Apple's key server; not used\n");
        goto out;
    }
    enc_s = json_string(resp, resp_n, "enc-request");
    wrapped_s = json_string(resp, resp_n, "wrapped-key");
    if (!enc_s || !wrapped_s || b64(enc_s, enc, sizeof enc, &en) || b64(wrapped_s, wrapped, sizeof wrapped, &wn)) goto out;
    fprintf(stderr, "henge: fetching the archive's key from Apple\n");
    if (hv_fetch(url, 0, 0, &pem, &pn) != 0 || pn > 8192) { fprintf(stderr, "henge: Apple's key server didn't answer\n"); goto out; }
    r = hpke_open((const char *)pem, pn, enc, en, wrapped, wn, key);
    if (r) fprintf(stderr, "henge: the archive's key didn't open\n");
out:
    free(url), free(resp), free(pem), free(enc_s), free(wrapped_s);
    return r;
}

/* ---- AEA profile 1 decrypt ---- */

static uint64_t murmur64(const uint8_t *d, size_t n) {
    const uint64_t m = 0xc6a4a7935bd1e995ull;
    uint64_t h = 0xE2236FDC26A5F6D2ull ^ (n * m);
    size_t full = n / 8 * 8;
    for (size_t i = 0; i < full; i += 8) {
        uint64_t k = u64(d + i) * m;
        k ^= k >> 47;
        k *= m;
        h = (h ^ k) * m;
    }
    for (size_t i = full; i < n; i++) h ^= (uint64_t)d[i] << (8 * (i - full));
    if (n > full) h *= m;
    h ^= h >> 47;
    h *= m;
    return h ^ (h >> 47);
}

typedef struct {
    const uint8_t *prk, *header, *mac, *in;
    uint32_t index, dsize, csize;
    uint8_t *tmp, *out;
    int checksum;
    char compression;
    int bad;
} Seg;

static void do_segment(Seg *s) {
    uint8_t info[10] = {'A', 'E', 'A', '_', 'S', 'K'}, sk[80], mac[32];
    le32(info + 6, s->index);
    if (mbedtls_hkdf_expand(sha256_md(), s->prk, 32, info, 10, sk, 80) != 0) { s->bad = 1; return; }
    mac_with_salt(sk, s->in, s->csize, NULL, 0, mac);
    if (!same(mac, s->mac, 32)) { s->bad = 1; return; }
    if (s->csize == s->dsize) ctr(sk + 32, sk + 64, s->in, s->out, s->csize);
    else {
        ctr(sk + 32, sk + 64, s->in, s->tmp, s->csize);
        if (s->compression != 'e' ||
            lzfse_decode_buffer(s->out, (size_t)s->dsize + 1, s->tmp, s->csize, NULL) != s->dsize) { s->bad = 2; return; }
    }
    if (s->checksum == 2) {
        uint8_t h[32];
        mbedtls_sha256(s->out, s->dsize, h, 0);
        if (!same(h, s->header + 8, 32)) s->bad = 3;
    } else if (s->checksum == 1 && murmur64(s->out, s->dsize) != u64(s->header + 8)) s->bad = 3;
}

typedef struct { Seg *segs; int n, stride, first; } Work;
static void *worker(void *u) {
    Work *w = u;
    for (int i = w->first; i < w->n; i += w->stride) do_segment(&w->segs[i]);
    return NULL;
}

static int full_read(int fd, uint8_t *p, size_t n, uint64_t off) {
    while (n) {
        ssize_t r = pread(fd, p, n, (off_t)off);
        if (r <= 0) return -1;
        p += r, n -= (size_t)r, off += (uint64_t)r;
    }
    return 0;
}

static int sha_hex_is(const uint8_t h[32], const char *hex) {
    char s[65];
    for (int i = 0; i < 32; i++) snprintf(s + 2 * i, 3, "%02x", h[i]);
    return !strcmp(s, hex);
}

static int aea_decrypt(const char *in, const char *out_path, const uint8_t key[32], const Image *img) {
    int fd = open(in, O_RDONLY), r = -1, ofd = -1;
    struct stat st;
    uint8_t *head = NULL, *block = NULL, *data = NULL, *bufs = NULL;
    Seg *segs = NULL;
    char part[1200];
    snprintf(part, sizeof part, "%s.part", out_path);
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts(&sha, 0);
    if (fd < 0 || fstat(fd, &st) != 0) goto out;
    uint8_t h12[12];
    if (full_read(fd, h12, 12, 0)) goto out;
    uint32_t profile = u32(h12 + 4), asz = u32(h12 + 8);
    if (memcmp(h12, "AEA1", 4) || (profile & 0xffffff) != 1 || asz > (1u << 20)) goto bad;
    head = malloc(asz + 32 + 112);
    if (!head || full_read(fd, head, asz + 32 + 112, 12)) goto out;
    const uint8_t *raw = head, *salt = head + asz, *root_mac = head + asz + 32, *root_data = root_mac + 32;
    uint8_t cluster_mac[32], main_key[32], rk[80], root[48], info[16];
    memcpy(cluster_mac, root_data + 48, 32);
    memcpy(info, "AEA_AMK", 7), le32(info + 7, profile);
    if (hkdf(key, 32, salt, 32, info, 11, main_key, 32) || hkdf(main_key, 32, NULL, 0, (const uint8_t *)"AEA_RHEK", 8, rk, 80)) goto out;
    {
        uint8_t l[8], mac[32];
        le64(l, 32 + (uint64_t)asz);
        const uint8_t *p[4] = {cluster_mac, raw, root_data, l};
        size_t n[4] = {32, asz, 48, 8};
        hmac_parts(rk, 32, p, n, 4, mac);
        if (!same(mac, root_mac, 32)) { fprintf(stderr, "henge: the archive's key is wrong\n"); goto out; }
    }
    ctr(rk + 32, rk + 64, root_data, root, 48);
    uint64_t file_size = u64(root), enc_size = u64(root + 8);
    uint32_t seg_size = u32(root + 16), per = u32(root + 20);
    char compression = (char)root[24];
    int checksum = root[25];
    if (enc_size != (uint64_t)st.st_size || file_size != img->size || checksum > 2 || !seg_size || seg_size > (64u << 20) ||
        !per || per > 65536)
        goto bad;
    size_t entry = 8 + (checksum == 2 ? 32 : checksum == 1 ? 8 : 0), headers_len = entry * per;
    size_t block_len = headers_len + 32 + 32 * (size_t)per;
    int batch = (int)((64u << 20) / seg_size);
    if (batch < 1) batch = 1;
    if (batch > (int)per) batch = (int)per;
    block = malloc(block_len);
    data = malloc((size_t)batch * seg_size);
    bufs = malloc((size_t)batch * 2 * ((size_t)seg_size + 1));
    segs = calloc((size_t)batch, sizeof *segs);
    ofd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (!block || !data || !bufs || !segs || ofd < 0) goto out;
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    int threads = ncpu > 8 ? 8 : ncpu < 1 ? 1 : (int)ncpu;
    uint64_t offset = 12 + asz + 32 + 112, written = 0;
    time_t last = 0;
    for (uint32_t cluster = 0; written < file_size; cluster++) {
        uint8_t ck[32], chek[80], prk[32], hdr_mac[32];
        memcpy(info, "AEA_CK", 6), le32(info + 6, cluster);
        if (hkdf(main_key, 32, NULL, 0, info, 10, ck, 32) || hkdf(ck, 32, NULL, 0, (const uint8_t *)"AEA_CHEK", 8, chek, 80)) goto out;
        if (offset + block_len > (uint64_t)st.st_size || full_read(fd, block, block_len, offset)) goto bad;
        uint8_t *headers = block, *macs = block + headers_len;
        mac_with_salt(chek, headers, headers_len, macs, 32 + 32 * (size_t)per, hdr_mac);
        if (!same(hdr_mac, cluster_mac, 32)) goto bad;
        memcpy(cluster_mac, macs, 32);
        ctr(chek + 32, chek + 64, headers, headers, headers_len);
        offset += block_len;
        static const uint8_t zero[32];
        const uint8_t *pk[1] = {ck};
        size_t pn[1] = {32};
        hmac_parts(zero, 32, pk, pn, 1, prk);
        for (uint32_t index = 0; index < per;) {
            int k = 0;
            uint64_t at = 0;
            while (index < per && k < batch && written < file_size) {
                const uint8_t *hd = headers + (size_t)index * entry;
                uint32_t dsize = u32(hd), csize = u32(hd + 4);
                uint64_t expected = file_size - written < seg_size ? file_size - written : seg_size;
                if (dsize != expected || csize > seg_size || offset + csize > (uint64_t)st.st_size) goto bad;
                if (full_read(fd, data + at, csize, offset)) goto out;
                segs[k] = (Seg){.prk = prk, .header = hd, .mac = macs + 32 + 32 * (size_t)index, .in = data + at,
                                .index = index, .dsize = dsize, .csize = csize, .checksum = checksum,
                                .compression = compression, .tmp = bufs + (size_t)k * 2 * (seg_size + 1),
                                .out = bufs + ((size_t)k * 2 + 1) * (seg_size + 1)};
                at += csize, offset += csize, written += dsize, index++, k++;
            }
            if (!k) {
                const uint8_t *hd = headers + (size_t)index * entry;
                if (u32(hd) != 0) goto bad; /* past the end: the rest of the cluster is empty */
                index++;
                continue;
            }
            pthread_t th[8];
            Work w[8];
            int t = threads < k ? threads : k;
            for (int i = 0; i < t; i++) {
                w[i] = (Work){segs, k, t, i};
                if (i) pthread_create(&th[i], NULL, worker, &w[i]);
            }
            worker(&w[0]);
            for (int i = 1; i < t; i++) pthread_join(th[i], NULL);
            for (int i = 0; i < k; i++) {
                if (segs[i].bad) {
                    fprintf(stderr, "\nhenge: segment %u of cluster %u is damaged (%d)\n", segs[i].index, cluster, segs[i].bad);
                    goto out;
                }
                mbedtls_sha256_update(&sha, segs[i].out, segs[i].dsize);
                for (size_t w2 = 0; w2 < segs[i].dsize;) {
                    ssize_t n = write(ofd, segs[i].out + w2, segs[i].dsize - w2);
                    if (n <= 0) { fprintf(stderr, "\nhenge: can't write %s (%s)\n", part, strerror(errno)); goto out; }
                    w2 += (size_t)n;
                }
            }
            time_t now = time(NULL);
            if (now != last) {
                last = now;
                fprintf(stderr, "\rhenge: unpacking %s %.1f / %.1f GB (%.0f%%)   ", img->label, written / 1e9, file_size / 1e9,
                        100.0 * (double)written / (double)file_size);
            }
        }
    }
    { /* the padding after the last cluster */
        uint8_t pak[80], mac[32];
        if (hkdf(main_key, 32, NULL, 0, (const uint8_t *)"AEA_PAK", 7, pak, 80)) goto out;
        mbedtls_md_context_t c;
        mbedtls_md_init(&c);
        mbedtls_md_setup(&c, sha256_md(), 1);
        mbedtls_md_hmac_starts(&c, pak, 32);
        for (uint64_t o = offset; o < (uint64_t)st.st_size;) {
            size_t n = (uint64_t)st.st_size - o < block_len ? (size_t)((uint64_t)st.st_size - o) : block_len;
            if (full_read(fd, block, n, o)) { mbedtls_md_free(&c); goto out; }
            mbedtls_md_hmac_update(&c, block, n);
            o += n;
        }
        mbedtls_md_hmac_finish(&c, mac);
        mbedtls_md_free(&c);
        if (!same(mac, cluster_mac, 32)) goto bad;
    }
    uint8_t digest[32];
    mbedtls_sha256_finish(&sha, digest);
    if (!sha_hex_is(digest, img->sha256)) {
        fprintf(stderr, "\nhenge: %s isn't the expected image; not used\n", img->out);
        goto out;
    }
    if (fsync(ofd) != 0 || close(ofd) != 0) { ofd = -1; goto out; }
    ofd = -1;
    r = rename(part, out_path);
    fprintf(stderr, "\rhenge: unpacking %s %.1f / %.1f GB (100%%)   \n", img->label, file_size / 1e9, file_size / 1e9);
    goto out;
bad:
    fprintf(stderr, "\nhenge: the archive is damaged; delete %s and run again\n", in);
out:
    if (fd >= 0) close(fd);
    if (ofd >= 0) close(ofd);
    if (r != 0) unlink(part);
    mbedtls_sha256_free(&sha);
    free(head), free(block), free(data), free(bufs), free(segs);
    return r;
}

/* ---- the whole install ---- */

static uint64_t free_bytes(const char *dir) {
    struct statvfs v;
    return statvfs(dir, &v) == 0 ? (uint64_t)v.f_bavail * v.f_frsize : 0;
}

static uint64_t file_size(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (uint64_t)st.st_size : 0;
}

int hv_ipados_fetch(const char *dir) {
    mkdir(dir, 0755);
    uint64_t size = 0;
    int nimg = (int)(sizeof images / sizeof *images);
    for (int i = 0; i < nimg; i++) {
        char out[1100], aea[1100], part[1200];
        snprintf(out, sizeof out, "%s/%s", dir, images[i].out);
        snprintf(aea, sizeof aea, "%s/%s", dir, images[i].member);
        snprintf(part, sizeof part, "%s.part", aea);
        if (file_size(out) == images[i].size) {
            fprintf(stderr, "henge: %s is already here\n", images[i].out);
            continue;
        }
        if (!size) {
            fprintf(stderr, "henge: reading Apple's iPadOS 27.0.1 restore image\n");
            size = hv_remote_size(IPSW);
            if (!size) { fprintf(stderr, "henge: Apple's restore image can't be reached\n"); return -1; }
        }
        uint64_t off, len;
        if (zip_member(IPSW, size, images[i].member, &off, &len) != 0) return -1;
        uint8_t key[32], *head = NULL;
        size_t hn;
        if (hv_fetch(IPSW, off, len < (256 << 10) ? len : 256 << 10, &head, &hn) != 0) return -1;
        int kr = archive_key(head, hn, key);
        free(head);
        if (kr) return -1;
        /* room: what's left of the archive, then the image beside it */
        uint64_t have = file_size(aea) == len ? len : file_size(part), need = len - (have < len ? have : len) + images[i].size;
        uint64_t avail = free_bytes(dir);
        if (avail < need + (512ull << 20)) {
            fprintf(stderr, "henge: not enough free space for %s: %.1f GB needed, %.1f GB free\n", images[i].out,
                    (need + (512ull << 20)) / 1e9, avail / 1e9);
            return -1;
        }
        if (hv_download_range(IPSW, off, len, aea, images[i].label) != 0) return -1;
        if (aea_decrypt(aea, out, key, &images[i]) != 0) return -1;
        unlink(aea);
        memset(key, 0, sizeof key);
    }
    fprintf(stderr, "henge: iPadOS's images are ready\n");
    return 0;
}
