/* Android: the iPadOS Data disk, made on the tablet.

   DroidVM's iPadOS board boots with a Data volume seeded from the factory /private/var. The board made it on a Mac
   (newfs_apfs, hdiutil, a copy of the OS mount's /private/var, plist edits, DarwinBoot's packed_ramdisk). This makes
   the same content without macOS, from os.img alone:

   1. os.img's APFS volume is read (any of its records by object id; compressed files are expanded, as the Mac's copy
      did), and /private/var is taken, without staged_system_apps, with its owners, modes and times;
   2. the runtime folders (keybags, mobile/tmp, tmp, run) are added, Setup is marked done for the build, the
      preferences the board sets are written, and SystemConfiguration gets an Ethernet service on en0 set to DHCP;
   3. a new APFS container is written in one pass (one case-sensitive volume "OwnerData" with a fixed UUID, the
      layout apfsprogs' mkapfs makes, its file-system, extent-reference and object-map trees built bottom-up);
   4. it is packed as DarwinBoot's DBRDISK1 (only its nonzero pages), the format the board's data ramdisk takes.

   The volume has expanded records (incompatible feature 0x200, newfs_apfs -x), as an iPadOS 27 device's Data has:
   without them APFS will not mark a compressed file purgeable, and SplashBoard drops the app snapshots it cannot mark.
   On a new volume the feature is the flag alone: iPadOS 27's apfs_newfs sets it and creates nothing else; the
   records it allows (key type 15, an expanded type after the header) are written later by APFS itself.

   On-disk format: Apple's "Apple File System Reference"; layout and spaceman values as in apfsprogs' mkapfs (GPL-2.0). */
#include "ipados_data.h"

#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#include "lzfse.h"

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

/* ---------------------------------------------------------------------------------------------------------------- */
/* Errors and little helpers                                                                                         */

static jmp_buf fail_jump;
static char fail_text[512];

static void fail(const char *fmt, ...) __attribute__((noreturn, format(printf, 1, 2)));
static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(fail_text, sizeof fail_text, fmt, ap);
    va_end(ap);
    longjmp(fail_jump, 1);
}

static void *xmalloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p)
        fail("out of memory (%zu bytes)", n);
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    p = realloc(p, n ? n : 1);
    if (!p)
        fail("out of memory (%zu bytes)", n);
    return p;
}

static char *xstrdup(const char *s)
{
    char *d = xmalloc(strlen(s) + 1);
    strcpy(d, s);
    return d;
}

static u16 g16(const u8 *p) { return (u16)(p[0] | p[1] << 8); }
static u32 g32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static u64 g64(const u8 *p) { return g32(p) | (u64)g32(p + 4) << 32; }
static void p16(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void p32(u8 *p, u32 v) { p16(p, (u16)v); p16(p + 2, (u16)(v >> 16)); }
static void p64(u8 *p, u64 v) { p32(p, (u32)v); p32(p + 4, (u32)(v >> 32)); }

static u64 fletcher64(const u8 *p, size_t n)
{
    u64 s1 = 0, s2 = 0;
    for (size_t i = 0; i + 4 <= n; i += 4) {
        s1 = (s1 + g32(p + i)) % 0xffffffffULL;
        s2 = (s2 + s1) % 0xffffffffULL;
    }
    u64 c1 = 0xffffffffULL - (s1 + s2) % 0xffffffffULL;
    u64 c2 = 0xffffffffULL - (s1 + c1) % 0xffffffffULL;
    return c2 << 32 | c1;
}

static u32 crc32c_table[256];

static u32 crc32c(u32 crc, const u8 *p, size_t n)
{
    if (!crc32c_table[1])
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? c >> 1 ^ 0x82F63B78u : c >> 1;
            crc32c_table[i] = c;
        }
    while (n--)
        crc = crc32c_table[(crc ^ *p++) & 0xff] ^ crc >> 8;
    return crc;
}

static u64 now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return (u64)t.tv_sec * 1000000000ULL + (u64)t.tv_nsec;
}

static void random_bytes(u8 *p, size_t n)
{
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0 || read(fd, p, n) != (ssize_t)n)
        fail("no random bytes: %s", strerror(errno));
    close(fd);
}

/* APFS constants used here. */
enum {
    OBJ_VIRTUAL = 0, OBJ_EPHEMERAL = (int)0x80000000u, OBJ_PHYSICAL = 0x40000000,
    T_NX = 1, T_BTREE = 2, T_BTREE_NODE = 3, T_SPACEMAN = 5, T_CIB = 7, T_FREE_QUEUE = 9, T_OMAP = 0xb,
    T_CHECKPOINT_MAP = 0xc, T_FS = 0xd, T_FSTREE = 0xe, T_BLOCKREFTREE = 0xf, T_SNAPMETATREE = 0x10, T_REAPER = 0x11,
    BTN_ROOT = 1, BTN_LEAF = 2, BTN_FIXED = 4,
    BT_ALLOW_GHOSTS = 4, BT_EPHEMERAL = 8, BT_PHYSICAL = 0x10, BT_KV_NONALIGNED = 0x40,
    R_SNAP = 1, R_EXTENT = 2, R_INODE = 3, R_XATTR = 4, R_DSTREAM_ID = 6, R_FILE_EXTENT = 8, R_DIR_REC = 9,
    XATTR_STREAM = 1, XATTR_EMBEDDED = 2, XATTR_FS_OWNED = 4,
    INO_NAME = 4, INO_DSTREAM = 8, XF_DO_NOT_COPY = 2, XF_SYSTEM = 0x20,
    INODE_NO_RSRC_FORK = 0x8000, UF_COMPRESSED = 0x20,
};
#define OBJ_ID_MASK 0x0fffffffffffffffULL
#define MAX_FILE (256u << 20)

/* ---------------------------------------------------------------------------------------------------------------- */
/* Reading os.img                                                                                                    */

typedef struct {
    int fd;
    u32 bs;
    u64 nx_omap_tree;   /* container object map's tree, physical */
    u64 omap_tree;      /* the volume's object map tree, physical */
    u64 root;           /* its file-system tree root: an oid (virtual) or a block (physical) */
    int root_virtual;
    int hashed;         /* directory records carry a name hash (normalization-insensitive volume) */
    u8 *buf[24];        /* one block per tree level */
} Src;

static void src_read(Src *s, u64 paddr, u8 *b)
{
    off_t off = (off_t)(paddr * s->bs);
    size_t got = 0;
    while (got < s->bs) {
        ssize_t n = pread(s->fd, b + got, s->bs - got, off + (off_t)got);
        if (n <= 0)
            fail("os.img: cannot read block %llu", (unsigned long long)paddr);
        got += (size_t)n;
    }
}

typedef struct {
    const u8 *b;
    u32 bs, n, toc, keys, vend, ks, vs;
    u16 flags, level;
} Node;

static void node_open(Node *n, const u8 *b, u32 bs, u32 ks, u32 vs)
{
    n->b = b;
    n->bs = bs;
    n->flags = g16(b + 32);
    n->level = g16(b + 34);
    n->n = g32(b + 36);
    n->toc = 56 + g16(b + 40);
    n->keys = n->toc + g16(b + 42);
    n->vend = bs - (n->flags & BTN_ROOT ? 40 : 0);
    n->ks = ks;
    n->vs = vs;
    if (n->keys > n->vend || n->n > bs / 4)
        fail("os.img: a B-tree node is damaged");
}

static void node_kv(const Node *n, u32 i, const u8 **k, u32 *kl, const u8 **v, u32 *vl)
{
    u32 ko, vo;
    if (n->flags & BTN_FIXED) {
        ko = g16(n->b + n->toc + 4 * i);
        vo = g16(n->b + n->toc + 4 * i + 2);
        *kl = n->ks;
        *vl = n->flags & BTN_LEAF ? n->vs : 8;
    } else {
        ko = g16(n->b + n->toc + 8 * i);
        *kl = g16(n->b + n->toc + 8 * i + 2);
        vo = g16(n->b + n->toc + 8 * i + 4);
        *vl = g16(n->b + n->toc + 8 * i + 6);
    }
    u32 esz = n->flags & BTN_FIXED ? 4 : 8;
    if (n->toc + esz * (i + 1) > n->keys || n->keys + ko + *kl > n->vend ||
        (vo != 0xffff && (vo > n->vend - n->keys || *vl > vo)))
        fail("os.img: a B-tree record is out of its node");
    *k = n->b + n->keys + ko;
    *v = vo == 0xffff ? NULL : n->b + n->vend - vo;
    if (!*v)
        *vl = 0;
}

/* The newest physical address of a virtual object. */
static u64 omap_get(Src *s, u64 tree, u64 oid)
{
    u64 at = tree;
    for (int depth = 0; depth < 16; depth++) {
        u8 *b = s->buf[depth];
        src_read(s, at, b);
        Node n;
        node_open(&n, b, s->bs, 16, 16);
        long best = -1;
        for (u32 i = 0; i < n.n; i++) {
            const u8 *k, *v;
            u32 kl, vl;
            node_kv(&n, i, &k, &kl, &v, &vl);
            if (g64(k) > oid)
                break;
            best = i;
        }
        if (best < 0)
            break;
        const u8 *k, *v;
        u32 kl, vl;
        node_kv(&n, (u32)best, &k, &kl, &v, &vl);
        if (!v)
            break;
        if (n.flags & BTN_LEAF)
            return g64(k) == oid ? g64(v + 8) : 0;
        at = g64(v);
    }
    fail("os.img: object %llu is not in its object map", (unsigned long long)oid);
}

typedef void (*RecFn)(void *ctx, const u8 *k, u32 kl, const u8 *v, u32 vl);

/* Every file-system record of one object id, in key order. */
static void fs_each_at(Src *s, u64 node, int depth, u64 id, RecFn fn, void *ctx)
{
    if (depth >= 16)
        fail("os.img: the file-system tree is too deep");
    u8 *b = s->buf[8 + depth];
    src_read(s, s->root_virtual ? omap_get(s, s->omap_tree, node) : node, b);
    Node n;
    node_open(&n, b, s->bs, 0, 0);
    for (u32 i = 0; i < n.n; i++) {
        const u8 *k, *v;
        u32 kl, vl;
        node_kv(&n, i, &k, &kl, &v, &vl);
        u64 kid = g64(k) & OBJ_ID_MASK;
        if (kid > id)
            break;
        if (n.flags & BTN_LEAF) {
            if (kid == id)
                fn(ctx, k, kl, v, vl);
            continue;
        }
        if (i + 1 < n.n) {
            const u8 *k2, *v2;
            u32 kl2, vl2;
            node_kv(&n, i + 1, &k2, &kl2, &v2, &vl2);
            if ((g64(k2) & OBJ_ID_MASK) < id)
                continue;
        }
        if (!v || vl < 8)
            fail("os.img: a file-system index record has no child");
        u64 child = g64(v);
        fs_each_at(s, child, depth + 1, id, fn, ctx);
        /* The node's buffer was reused below this level only, so its records are still here. */
    }
}

static void fs_each(Src *s, u64 id, RecFn fn, void *ctx) { fs_each_at(s, s->root, 0, id, fn, ctx); }

/* What one inode is made of. */
typedef struct {
    u8 inode[512];
    u32 inode_len;
    int have_inode;
    struct { char name[256]; u16 flags; u8 *data; u32 len; } xa[16];
    int nxa;
    struct { char *name; u64 id; u16 type; } *dr;
    int ndr, cap;
} Recs;

static void recs_fn(void *ctx, const u8 *k, u32 kl, const u8 *v, u32 vl)
{
    Recs *r = ctx;
    u32 type = (u32)(g64(k) >> 60);
    if (type == R_INODE) {
        if (vl < 92 || vl > sizeof r->inode)
            fail("os.img: an inode record has a bad size");
        memcpy(r->inode, v, vl);
        r->inode_len = vl;
        r->have_inode = 1;
    } else if (type == R_XATTR && kl >= 11) {
        if (r->nxa == 16)
            fail("os.img: too many extended attributes on one file");
        u32 nl = g16(k + 8);
        if (nl > 255 || 10 + nl > kl || vl < 4)
            fail("os.img: an extended attribute record is damaged");
        memcpy(r->xa[r->nxa].name, k + 10, nl);
        r->xa[r->nxa].name[nl] = 0;
        r->xa[r->nxa].flags = g16(v);
        r->xa[r->nxa].len = vl - 4;
        r->xa[r->nxa].data = xmalloc(vl - 4);
        memcpy(r->xa[r->nxa].data, v + 4, vl - 4);
        r->nxa++;
    } else if (type == R_DIR_REC) {
        const u8 *name;
        u32 nl;
        if (kl >= 12 && kl == 12 + (g32(k + 8) & 0x3ff)) {  /* hashed */
            name = k + 12;
            nl = g32(k + 8) & 0x3ff;
        } else if (kl >= 10 && kl == 10u + g16(k + 8)) {
            name = k + 10;
            nl = g16(k + 8);
        } else
            fail("os.img: a directory record is damaged");
        if (vl < 18 || !nl || name[nl - 1])
            fail("os.img: a directory record is damaged");
        if (r->ndr == r->cap) {
            r->cap = r->cap ? 2 * r->cap : 32;
            r->dr = xrealloc(r->dr, sizeof *r->dr * (size_t)r->cap);
        }
        r->dr[r->ndr].name = xstrdup((const char *)name);
        r->dr[r->ndr].id = g64(v);
        r->dr[r->ndr].type = g16(v + 16) & 0xf;
        r->ndr++;
    }
}

static void recs_load(Src *s, u64 id, Recs *r)
{
    memset(r, 0, sizeof *r);
    fs_each(s, id, recs_fn, r);
    if (!r->have_inode)
        fail("os.img: object %llu has no inode", (unsigned long long)id);
}

static void recs_free(Recs *r)
{
    for (int i = 0; i < r->nxa; i++)
        free(r->xa[i].data);
    for (int i = 0; i < r->ndr; i++)
        free(r->dr[i].name);
    free(r->dr);
}

typedef struct { u8 *out; u64 size; } Stream;

/* A data stream's bytes (holes read as zeros). */
typedef struct { Stream st; Src *s; } StreamCtx;

static void streamctx_fn(void *ctx, const u8 *k, u32 kl, const u8 *v, u32 vl)
{
    StreamCtx *c = ctx;
    if ((g64(k) >> 60) != R_FILE_EXTENT || kl < 16 || vl < 24)
        return;
    u64 logical = g64(k + 8), len = g64(v) & 0x00ffffffffffffffULL, phys = g64(v + 8);
    if (!phys || logical >= c->st.size)
        return;
    if (len > c->st.size - logical)
        len = c->st.size - logical;
    u8 *b = c->s->buf[23];
    for (u64 done = 0; done < len; done += c->s->bs) {
        src_read(c->s, phys + done / c->s->bs, b);
        u64 take = len - done < c->s->bs ? len - done : c->s->bs;
        memcpy(c->st.out + logical + done, b, take);
    }
}

static u8 *stream_read(Src *s, u64 id, u64 size)
{
    if (size > MAX_FILE)
        fail("a file in /private/var is larger than %u MB", MAX_FILE >> 20);
    StreamCtx c = { { xmalloc(size), size }, s };
    fs_each(s, id, streamctx_fn, &c);
    return c.st.out;
}

static u8 *xattr_bytes(Src *s, const Recs *r, const char *name, u32 *len)
{
    for (int i = 0; i < r->nxa; i++) {
        if (strcmp(r->xa[i].name, name))
            continue;
        if (r->xa[i].flags & XATTR_EMBEDDED) {
            u8 *d = xmalloc(r->xa[i].len);
            memcpy(d, r->xa[i].data, r->xa[i].len);
            *len = r->xa[i].len;
            return d;
        }
        if (r->xa[i].len < 16)
            fail("os.img: an extended attribute stream is damaged");
        u64 id = g64(r->xa[i].data), size = g64(r->xa[i].data + 8);
        *len = (u32)size;
        return stream_read(s, id, size);
    }
    return NULL;
}

static void inflate_exact(const u8 *src, size_t n, u8 *dst, size_t want)
{
    uLongf got = (uLongf)want;
    if (uncompress(dst, &got, src, (uLong)n) != Z_OK || got != want)
        fail("a compressed file in /private/var does not expand (zlib)");
}

static void lz_exact(const u8 *src, size_t n, u8 *dst, size_t want, int lzvn)
{
    u8 *in = (u8 *)src, *wrapped = NULL;
    if (lzvn) {  /* a bare LZVN stream: give it the block header LZFSE's decoder knows */
        wrapped = xmalloc(n + 16);
        memcpy(wrapped, "bvxn", 4);
        p32(wrapped + 4, (u32)want);
        p32(wrapped + 8, (u32)n);
        memcpy(wrapped + 12, src, n);
        memcpy(wrapped + 12 + n, "bvx$", 4);
        in = wrapped;
        n += 16;
    }
    u8 *tmp = xmalloc(want + 64);
    size_t got = lzfse_decode_buffer(tmp, want + 64, in, n, NULL);
    if (got != want)
        fail("a compressed file in /private/var does not expand (%s)", lzvn ? "LZVN" : "LZFSE");
    memcpy(dst, tmp, want);
    free(tmp);
    free(wrapped);
}

/* A compressed file's contents (decmpfs), as reading it on macOS gives. */
static u8 *decmpfs_read(Src *s, const Recs *r, u64 *size)
{
    u32 hl, fl = 0;
    u8 *h = xattr_bytes(s, r, "com.apple.decmpfs", &hl);
    if (!h || hl < 16 || memcmp(h, "fpmc", 4))
        fail("os.img: a compressed file has no valid compression header");
    u32 type = g32(h + 4);
    u64 usize = g64(h + 8);
    if (usize > MAX_FILE)
        fail("a file in /private/var is larger than %u MB", MAX_FILE >> 20);
    u8 *out = xmalloc(usize), *body = h + 16;
    u32 blen = hl - 16;
    *size = usize;
    switch (type) {
    case 1: case 9:   /* stored in the attribute */
        if (blen == usize + 1)
            memcpy(out, body + 1, usize);
        else if (blen == usize)
            memcpy(out, body, usize);
        else
            fail("os.img: an uncompressed attribute file has the wrong length");
        break;
    case 3:           /* zlib in the attribute */
        if (blen && (body[0] & 0x0f) == 0x0f) {
            if (blen - 1 != usize) fail("os.img: a stored file has the wrong length");
            memcpy(out, body + 1, usize);
        } else
            inflate_exact(body, blen, out, usize);
        break;
    case 7:           /* LZVN in the attribute */
        if (blen && body[0] == 0x06) {
            if (blen - 1 != usize) fail("os.img: a stored file has the wrong length");
            memcpy(out, body + 1, usize);
        } else
            lz_exact(body, blen, out, usize, 1);
        break;
    case 11:          /* LZFSE in the attribute */
        if (blen && body[0] == 0xff) {
            if (blen - 1 != usize) fail("os.img: a stored file has the wrong length");
            memcpy(out, body + 1, usize);
        } else
            lz_exact(body, blen, out, usize, 0);
        break;
    case 4: case 8: case 12: {   /* in the resource fork, 64 KB chunks */
        u8 *fork = xattr_bytes(s, r, "com.apple.ResourceFork", &fl);
        if (!fork)
            fail("os.img: a compressed file has no resource fork");
        u64 done = 0;
        if (type == 4) {
            if (fl < 16) fail("os.img: a resource fork is damaged");
            u32 start = (u32)fork[0] << 24 | (u32)fork[1] << 16 | (u32)fork[2] << 8 | fork[3];
            if ((u64)start + 8 > fl) fail("os.img: a resource fork is damaged");
            u32 count = g32(fork + start + 4);
            if ((u64)start + 8 + 8ULL * count > fl) fail("os.img: a resource fork is damaged");
            for (u32 i = 0; i < count && done < usize; i++) {
                u64 off = (u64)start + 4 + g32(fork + start + 8 + 8 * i), ln = g32(fork + start + 12 + 8 * i);
                u64 want = usize - done < 65536 ? usize - done : 65536;
                if (off + ln > fl || !ln) fail("os.img: a resource fork is damaged");
                if (fork[off] == 0xff) {
                    if (ln - 1 < want) fail("os.img: a stored chunk is short");
                    memcpy(out + done, fork + off + 1, want);
                } else
                    inflate_exact(fork + off, ln, out + done, want);
                done += want;
            }
        } else {
            if (fl < 8) fail("os.img: a resource fork is damaged");
            u32 first = g32(fork), count = first / 4;
            if (first > fl || count < 2) fail("os.img: a resource fork is damaged");
            for (u32 i = 0; i + 1 < count && done < usize; i++) {
                u32 a = g32(fork + 4 * i), b = g32(fork + 4 * i + 4);
                u64 want = usize - done < 65536 ? usize - done : 65536;
                if (a >= b || b > fl) fail("os.img: a resource fork is damaged");
                if (fork[a] == 0x06) {
                    if (b - a - 1 < want) fail("os.img: a stored chunk is short");
                    memcpy(out + done, fork + a + 1, want);
                } else
                    lz_exact(fork + a, b - a, out + done, want, type == 8);
                done += want;
            }
        }
        free(fork);
        if (done != usize)
            fail("os.img: a compressed file is short");
        break;
    }
    default:
        fail("a file in /private/var uses compression type %u, which Henge cannot read yet", type);
    }
    free(h);
    return out;
}

static u64 inode_dstream_size(const Recs *r)
{
    if (r->inode_len < 96)
        return 0;
    const u8 *xf = r->inode + 92;
    u32 n = g16(xf), data = 4 + 4 * n;
    for (u32 i = 0; i < n && data <= r->inode_len - 92; i++) {
        u8 t = xf[4 + 4 * i];
        u32 sz = g16(xf + 4 + 4 * i + 2);
        if (t == INO_DSTREAM && data + 8 <= r->inode_len - 92)
            return g64(xf + data);
        data += (sz + 7) & ~7u;
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* The tree that becomes the Data volume                                                                             */

typedef struct Ent {
    char *name;
    struct Ent *parent, *kids, *next;
    u32 nkids;
    u16 mode;
    u32 uid, gid, bsd;
    u64 btime, mtime, ctime, atime;
    u8 *data;          /* a file's contents, or a symlink's target */
    u64 size;
    u64 ino, phys, nblk;
} Ent;

static Ent *ent_new(Ent *parent, const char *name, u16 mode, u32 uid, u32 gid)
{
    Ent *e = xmalloc(sizeof *e);
    e->name = xstrdup(name);
    e->parent = parent;
    e->mode = mode;
    e->uid = uid;
    e->gid = gid;
    e->btime = e->mtime = e->ctime = e->atime = now_ns();
    if (parent) {
        Ent **at = &parent->kids;
        while (*at && strcmp((*at)->name, name) < 0)
            at = &(*at)->next;
        e->next = *at;
        *at = e;
        parent->nkids++;
    }
    return e;
}

static Ent *ent_child(Ent *dir, const char *name)
{
    for (Ent *e = dir->kids; e; e = e->next)
        if (!strcmp(e->name, name))
            return e;
    return NULL;
}

/* A path's directories, made where missing (mode and owner given for the new ones). */
static Ent *ent_mkdirs(Ent *root, const char *path, u16 mode, u32 uid, u32 gid)
{
    char part[256];
    Ent *at = root;
    while (*path) {
        while (*path == '/')
            path++;
        size_t n = strcspn(path, "/");
        if (!n)
            break;
        if (n >= sizeof part)
            fail("path part too long");
        memcpy(part, path, n);
        part[n] = 0;
        path += n;
        Ent *e = ent_child(at, part);
        if (!e)
            e = ent_new(at, part, 0040000 | mode, uid, gid);
        else if ((e->mode & 0170000) != 0040000)
            fail("%s is not a folder in /private/var", part);
        at = e;
    }
    return at;
}

static void ent_file(Ent *dir, const char *name, u16 perm, u32 uid, u32 gid, u8 *data, u64 size)
{
    Ent *e = ent_child(dir, name);
    if (e && (e->mode & 0170000) != 0100000)
        fail("%s is not a file in /private/var", name);
    if (!e)
        e = ent_new(dir, name, 0100000 | perm, uid, gid);
    free(e->data);
    e->mode = 0100000 | perm;
    e->uid = uid;
    e->gid = gid;
    e->data = data;
    e->size = size;
    e->mtime = e->ctime = now_ns();
}

typedef struct { int files, dirs, links, skipped; u64 bytes; } Count;

static void copy_dir(Src *s, u64 id, Ent *dir, int top, Count *c, int depth)
{
    if (depth > 64)
        fail("/private/var is nested too deep");
    Recs r;
    recs_load(s, id, &r);
    for (int i = 0; i < r.ndr; i++) {
        const char *name = r.dr[i].name;
        if (top && !strcmp(name, "staged_system_apps"))
            continue;
        Recs k;
        recs_load(s, r.dr[i].id, &k);
        const u8 *iv = k.inode;
        u16 mode = g16(iv + 80);
        u16 kind = mode & 0170000;
        if (kind != 0040000 && kind != 0100000 && kind != 0120000) {
            c->skipped++;   /* the Mac's copy took folders, files and symlinks only */
            recs_free(&k);
            continue;
        }
        Ent *e = ent_new(dir, name, mode, g32(iv + 72), g32(iv + 76));
        e->btime = g64(iv + 16);
        e->mtime = g64(iv + 24);
        e->ctime = g64(iv + 32);
        e->atime = g64(iv + 40);
        e->bsd = g32(iv + 68) & ~(u32)UF_COMPRESSED;
        int compressed = (g32(iv + 68) & UF_COMPRESSED) != 0;
        if (kind == 0040000) {
            c->dirs++;
            copy_dir(s, r.dr[i].id, e, 0, c, depth + 1);
        } else if (kind == 0120000) {
            u32 tl;
            u8 *t = xattr_bytes(s, &k, "com.apple.fs.symlink", &tl);
            if (!t || !tl || tl > 1024)
                fail("os.img: the symlink %s has no target", name);
            if (t[tl - 1])
                t = xrealloc(t, ++tl), t[tl - 1] = 0;
            e->data = t;
            e->size = strlen((char *)t);
            c->links++;
        } else {
            if (compressed)
                e->data = decmpfs_read(s, &k, &e->size);
            else {
                e->size = inode_dstream_size(&k);
                e->data = stream_read(s, g64(iv + 8), e->size);
            }
            c->files++;
            c->bytes += e->size;
        }
        recs_free(&k);
    }
    recs_free(&r);
}

static void src_open(Src *s, const char *path)
{
    memset(s, 0, sizeof *s);
    s->fd = open(path, O_RDONLY | O_CLOEXEC);
    if (s->fd < 0)
        fail("cannot open %s: %s", path, strerror(errno));
    u8 sb[4096];
    if (pread(s->fd, sb, sizeof sb, 0) != (ssize_t)sizeof sb || memcmp(sb + 32, "NXSB", 4))
        fail("%s is not an APFS disk", path);
    s->bs = g32(sb + 36);
    if (s->bs != 4096)
        fail("os.img has %u-byte blocks; 4096 expected", s->bs);
    for (int i = 0; i < 24; i++)
        s->buf[i] = xmalloc(s->bs);
    /* The newest valid superblock in the checkpoint descriptor area. */
    u8 *best = xmalloc(s->bs), *b = s->buf[0];
    memcpy(best, sb, s->bs);
    u64 base = g64(sb + 112);
    u32 count = g32(sb + 104) & 0x7fffffff;
    for (u32 i = 0; i < count && i < 4096; i++) {
        src_read(s, base + i, b);
        if (!memcmp(b + 32, "NXSB", 4) && (g32(b + 24) & 0xffff) == T_NX && g64(b) == fletcher64(b + 8, s->bs - 8) &&
            g64(b + 16) > g64(best + 16))
            memcpy(best, b, s->bs);
    }
    src_read(s, g64(best + 160), b);
    s->nx_omap_tree = g64(b + 48);
    u64 vol = 0;
    for (int i = 0; i < 100 && !vol; i++)
        vol = g64(best + 184 + 8 * i);
    if (!vol)
        fail("os.img has no volume");
    free(best);
    src_read(s, omap_get(s, s->nx_omap_tree, vol), b);
    if (memcmp(b + 32, "APSB", 4))
        fail("os.img's volume superblock is damaged");
    u64 incompat = g64(b + 56);
    if (!(g64(b + 264) & 1))
        fail("os.img's volume is encrypted");
    if (incompat & 0x20)
        fail("os.img's volume is sealed; this reader takes unsealed OS volumes only");
    s->hashed = (incompat & 0x9) != 0;
    u64 vomap = g64(b + 128);
    u32 rtype = g32(b + 116);
    s->root = g64(b + 136);
    s->root_virtual = !(rtype & OBJ_PHYSICAL);
    src_read(s, vomap, b);
    s->omap_tree = g64(b + 48);
}

static u64 src_lookup(Src *s, const char *path)
{
    u64 id = 2;
    char part[256];
    while (*path) {
        while (*path == '/')
            path++;
        size_t n = strcspn(path, "/");
        if (!n)
            break;
        memcpy(part, path, n < 255 ? n : 255);
        part[n < 255 ? n : 255] = 0;
        path += n;
        Recs r;
        recs_load(s, id, &r);
        u64 next = 0;
        for (int i = 0; i < r.ndr; i++)
            if (!strcmp(r.dr[i].name, part))
                next = r.dr[i].id;
        recs_free(&r);
        if (!next)
            fail("os.img has no /%s", part);
        id = next;
    }
    return id;
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* Binary property lists                                                                                             */

typedef struct Pv {
    char t;            /* d(ict) a(rray) s(tring) i(nt) r(eal) b(ool) D(ata) */
    char *s;
    long long i;
    double r;
    u8 *bytes;
    u32 blen;
    char **keys;
    struct Pv **vals;
    int n;
    u32 id;
} Pv;

static Pv *pv(char t) { Pv *v = xmalloc(sizeof *v); v->t = t; return v; }
static Pv *pv_str(const char *s) { Pv *v = pv('s'); v->s = xstrdup(s); return v; }
static Pv *pv_int(long long i) { Pv *v = pv('i'); v->i = i; return v; }
static Pv *pv_bool(int b) { Pv *v = pv('b'); v->i = b; return v; }
static Pv *pv_real(double r) { Pv *v = pv('r'); v->r = r; return v; }
static Pv *pv_data(const u8 *b, u32 n) { Pv *v = pv('D'); v->bytes = xmalloc(n); memcpy(v->bytes, b, n); v->blen = n; return v; }

static Pv *pv_add(Pv *c, const char *key, Pv *v)
{
    c->keys = xrealloc(c->keys, sizeof *c->keys * (size_t)(c->n + 1));
    c->vals = xrealloc(c->vals, sizeof *c->vals * (size_t)(c->n + 1));
    c->keys[c->n] = key ? xstrdup(key) : NULL;
    c->vals[c->n++] = v;
    return c;
}

typedef struct { u8 *b; size_t n, cap; } Buf;

static void buf_put(Buf *b, const void *p, size_t n)
{
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2 + 256;
        b->b = xrealloc(b->b, b->cap);
    }
    memcpy(b->b + b->n, p, n);
    b->n += n;
}

static void buf_be(Buf *b, u64 v, int n)
{
    u8 t[8];
    for (int i = 0; i < n; i++)
        t[i] = (u8)(v >> 8 * (n - 1 - i));
    buf_put(b, t, (size_t)n);
}

static u32 pv_number(Pv *v, u32 next)
{
    v->id = next++;
    for (int i = 0; i < v->n; i++)
        if (v->t == 'd')
            next++;   /* the key's string object */
    for (int i = 0; i < v->n; i++)
        next = pv_number(v->vals[i], next);
    return next;
}

static void bp_marker(Buf *b, u8 kind, u64 n)
{
    if (n < 15) {
        u8 m = (u8)(kind << 4 | n);
        buf_put(b, &m, 1);
        return;
    }
    u8 m = (u8)(kind << 4 | 0xf);
    buf_put(b, &m, 1);
    if (n < 256) { u8 x = 0x10; buf_put(b, &x, 1); buf_be(b, n, 1); }
    else if (n < 65536) { u8 x = 0x11; buf_put(b, &x, 1); buf_be(b, n, 2); }
    else { u8 x = 0x12; buf_put(b, &x, 1); buf_be(b, n, 4); }
}

static void bp_string(Buf *b, const char *s)
{
    for (const char *p = s; *p; p++)
        if ((u8)*p > 127)
            fail("internal: non-ASCII plist string");
    bp_marker(b, 5, strlen(s));
    buf_put(b, s, strlen(s));
}

static void bp_write(Pv *v, Buf *b, u64 *offs, int ref)
{
    offs[v->id] = b->n;
    switch (v->t) {
    case 'b': { u8 m = v->i ? 0x09 : 0x08; buf_put(b, &m, 1); break; }
    case 'i':
        if (v->i < 0) { u8 m = 0x13; buf_put(b, &m, 1); buf_be(b, (u64)v->i, 8); }
        else if (v->i < 256) { u8 m = 0x10; buf_put(b, &m, 1); buf_be(b, (u64)v->i, 1); }
        else if (v->i < 65536) { u8 m = 0x11; buf_put(b, &m, 1); buf_be(b, (u64)v->i, 2); }
        else if (v->i < 4294967296LL) { u8 m = 0x12; buf_put(b, &m, 1); buf_be(b, (u64)v->i, 4); }
        else { u8 m = 0x13; buf_put(b, &m, 1); buf_be(b, (u64)v->i, 8); }
        break;
    case 'r': { u8 m = 0x23; u64 bits; memcpy(&bits, &v->r, 8); buf_put(b, &m, 1); buf_be(b, bits, 8); break; }
    case 'D': bp_marker(b, 4, v->blen); buf_put(b, v->bytes, v->blen); break;
    case 's': bp_string(b, v->s); break;
    case 'a':
    case 'd': {
        bp_marker(b, v->t == 'a' ? 0xa : 0xd, (u64)v->n);
        if (v->t == 'd')
            for (int i = 0; i < v->n; i++)
                buf_be(b, v->id + 1 + (u64)i, ref);
        for (int i = 0; i < v->n; i++)
            buf_be(b, v->vals[i]->id, ref);
        if (v->t == 'd')
            for (int i = 0; i < v->n; i++) {
                offs[v->id + 1 + i] = b->n;
                bp_string(b, v->keys[i]);
            }
        for (int i = 0; i < v->n; i++)
            bp_write(v->vals[i], b, offs, ref);
        break;
    }
    }
}

static u8 *bplist(Pv *top, u64 *len)
{
    u32 count = pv_number(top, 0);
    int ref = count < 256 ? 1 : 2;
    u64 *offs = xmalloc(sizeof *offs * count);
    Buf b = {0};
    buf_put(&b, "bplist00", 8);
    bp_write(top, &b, offs, ref);
    u64 table = b.n;
    int osz = table < 256 ? 1 : table < 65536 ? 2 : 4;
    for (u32 i = 0; i < count; i++)
        buf_be(&b, offs[i], osz);
    u8 trailer[32] = {0};
    trailer[6] = (u8)osz;
    trailer[7] = (u8)ref;
    Buf t = {0};
    buf_be(&t, count, 8);
    buf_be(&t, 0, 8);
    buf_be(&t, table, 8);
    memcpy(trailer + 8, t.b, 24);
    free(t.b);
    buf_put(&b, trailer, 32);
    free(offs);
    *len = b.n;
    return b.b;
}

static void uuid_upper(char out[37])
{
    u8 u[16];
    random_bytes(u, 16);
    u[6] = (u8)((u[6] & 0x0f) | 0x40);
    u[8] = (u8)((u[8] & 0x3f) | 0x80);
    snprintf(out, 37, "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
             u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

#define MOBILE 501

static void write_pref(Ent *root, const char *home, u32 uid, const char *domain, Pv *dict)
{
    char path[128], name[160];
    snprintf(path, sizeof path, "%s/Library/Preferences", home);
    Ent *dir = ent_mkdirs(root, path, 0755, uid, uid);
    snprintf(name, sizeof name, "%s.plist", domain);
    if (ent_child(dir, name))
        fail("/private/var/%s/%s already exists; merging into it is not done yet", path, name);
    u64 n;
    u8 *b = bplist(dict, &n);
    ent_file(dir, name, 0600, uid, uid, b, n);
}

/* The Mac pipeline's seed-data-skip-setup.py and seed-data-prefs.py, as the iPadOS 27 board runs them. */
static void seed_edits(Ent *root, const char *build)
{
    static const char *const runtime[] = { "keybags", "mobile/tmp", "tmp", "run" };
    for (size_t i = 0; i < sizeof runtime / sizeof *runtime; i++) {
        u32 owner = !strncmp(runtime[i], "mobile/", 7) ? MOBILE : 0;
        ent_mkdirs(root, runtime[i], 0755, owner, owner);
    }
    Ent *tmp = ent_child(root, "tmp");
    tmp->mode = 0040000 | 01777;

    if (!ent_child(root, "mobile"))
        fail("os.img's /private/var has no mobile folder");
    Pv *d;
    d = pv('d');
    pv_add(d, "DMUserDataDisposition", pv_add(pv_add(pv('d'), "SyntheticDidUpgrade", pv_bool(0)), "buildVersion", pv_str(build)));
    pv_add(d, "LastSystemVersion", pv_str(build));
    write_pref(root, "mobile", MOBILE, "com.apple.migration", d);
    d = pv('d');
    pv_add(d, "BKNoWatchdogs", pv_bool(1));
    pv_add(d, "FBLaunchWatchdogExceptions", pv_add(pv('d'), "com.apple.purplebuddy", pv_real(100.0)));
    pv_add(d, "MCForceShowCloudConfigurationUI", pv_bool(0));
    write_pref(root, "mobile", MOBILE, "com.apple.springboard", d);
    d = pv('d');
    pv_add(d, "SetupDone", pv_bool(1));
    pv_add(d, "SetupFinishedAllSteps", pv_bool(1));
    pv_add(d, "SetupVersion", pv_int(11));
    pv_add(d, "daemonizeNeedsToRun", pv_bool(0));
    write_pref(root, "mobile", MOBILE, "com.apple.purplebuddy", d);
    d = pv('d');
    static const char *const mini[] = { "ShouldRunDiagnosticsMiniBuddy", "ShouldRunHSA2MiniBuddy", "ShouldRunKeychainSyncMiniBuddy",
                                        "ShouldRunMesaMiniBuddy", "ShouldRunPaymentMiniBuddy", "ShouldRunStandardMiniBuddy",
                                        "SilentICDPUpgrade" };
    for (size_t i = 0; i < sizeof mini / sizeof *mini; i++)
        pv_add(d, mini[i], pv_bool(0));
    write_pref(root, "mobile", MOBILE, "com.apple.purplebuddy.notbackedup", d);
    write_pref(root, "mobile", MOBILE, "com.apple.managedconfiguration.notbackedup",
               pv_add(pv('d'), "LockdownActivationIndicatesCloudConfigurationAvailable", pv_bool(0)));

    /* An Ethernet service on en0, DHCP, in the current set; en0 a built-in interface (any MAC). */
    char service[37], set[37], key[64];
    uuid_upper(service);
    uuid_upper(set);
    Ent *sc = ent_mkdirs(root, "preferences/SystemConfiguration", 0755, 0, 0);
    if (ent_child(sc, "preferences.plist") || ent_child(sc, "NetworkInterfaces.plist"))
        fail("os.img already has SystemConfiguration preferences; merging into them is not done yet");
    Pv *svc = pv('d');
    pv_add(svc, "DNS", pv('d'));
    pv_add(svc, "IPv4", pv_add(pv('d'), "ConfigMethod", pv_str("DHCP")));
    pv_add(svc, "IPv6", pv_add(pv('d'), "ConfigMethod", pv_str("Automatic")));
    Pv *ifc = pv('d');
    pv_add(ifc, "DeviceName", pv_str("en0"));
    pv_add(ifc, "Hardware", pv_str("Ethernet"));
    pv_add(ifc, "Type", pv_str("Ethernet"));
    pv_add(ifc, "UserDefinedName", pv_str("Ethernet"));
    pv_add(svc, "Interface", ifc);
    Pv *px = pv('d');
    pv_add(px, "ExceptionsList", pv_add(pv_add(pv('a'), NULL, pv_str("*.local")), NULL, pv_str("169.254/16")));
    pv_add(px, "FTPPassive", pv_int(1));
    pv_add(svc, "Proxies", px);
    pv_add(svc, "UserDefinedName", pv_str("Ethernet"));
    Pv *prefs = pv('d');
    snprintf(key, sizeof key, "/Sets/%s", set);
    pv_add(prefs, "CurrentSet", pv_str(key));
    pv_add(prefs, "NetworkServices", pv_add(pv('d'), service, svc));
    Pv *net = pv('d');
    pv_add(net, "Global", pv_add(pv('d'), "IPv4", pv_add(pv('d'), "ServiceOrder", pv_add(pv('a'), NULL, pv_str(service)))));
    snprintf(key, sizeof key, "/NetworkServices/%s", service);
    pv_add(net, "Service", pv_add(pv('d'), service, pv_add(pv('d'), "__LINK__", pv_str(key))));
    Pv *setd = pv('d');
    pv_add(setd, "Network", net);
    pv_add(setd, "UserDefinedName", pv_str("Automatic"));
    pv_add(prefs, "Sets", pv_add(pv('d'), set, setd));
    pv_add(prefs, "__VERSION__", pv_int(20191120));
    u64 n;
    u8 *b = bplist(prefs, &n);
    ent_file(sc, "preferences.plist", 0644, 0, 0, b, n);
    static const u8 mac[6] = { 0x02, 0x00, 0x00, 0xaa, 0xbb, 0x01 };
    Pv *en0 = pv('d');
    pv_add(en0, "Active", pv_bool(1));
    pv_add(en0, "BSD Name", pv_str("en0"));
    pv_add(en0, "IOBuiltin", pv_bool(1));
    pv_add(en0, "IOInterfaceNamePrefix", pv_str("en"));
    pv_add(en0, "IOInterfaceType", pv_int(6));
    pv_add(en0, "IOInterfaceUnit", pv_int(0));
    pv_add(en0, "IOMACAddress", pv_data(mac, 6));
    pv_add(en0, "SCNetworkInterfaceInfo", pv_add(pv('d'), "UserDefinedName", pv_str("Ethernet")));
    pv_add(en0, "SCNetworkInterfaceType", pv_str("Ethernet"));
    Pv *ifs = pv('d');
    pv_add(ifs, "Interfaces", pv_add(pv('a'), NULL, en0));
    pv_add(ifs, "__VERSION__", pv_int(20191120));
    b = bplist(ifs, &n);
    ent_file(sc, "NetworkInterfaces.plist", 0644, 0, 0, b, n);

    static const char *const containers[] = { "containers/Bundle", "containers/Data/System", "containers/Shared/SystemGroup", "containers/Temp" };
    for (size_t i = 0; i < sizeof containers / sizeof *containers; i++)
        ent_mkdirs(root, containers[i], 0755, 0, 0);

    /* seed-data-prefs.py: the board's PREFS. */
    write_pref(root, "mobile", MOBILE, "com.apple.coreanimation", pv_add(pv('d'), "CAEnableMedina", pv_bool(0)));
    write_pref(root, "root", 0, "com.apple.coreanimation", pv_add(pv('d'), "CAEnableMedina", pv_bool(0)));
    write_pref(root, "mobile", MOBILE, "com.apple.backboardd", pv_add(pv('d'), "BKForceMirroredOrientation", pv_str("portrait")));
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* Writing the container                                                                                             */

#define BS 4096u
#define XID 1
#define SPACEMAN_OID 1024
#define REAPER_OID 1025
#define VOL_OID 1026
#define CAT_ROOT_OID 1027
#define IP_FQ_OID 1028
#define MAIN_FQ_OID 1029
#define FIRST_FREE_OID 1124
#define BLOCKS_PER_CHUNK (8 * BS)
#define CHUNKS_PER_CIB ((BS - 40) / 32)
#define BITMAP_XID_OFF 0x150

/* The image: its nonzero blocks, by block number. */
typedef struct { u64 bno; u8 *b; } Blk;
typedef struct { Blk *v; size_t n, cap; u64 count; } Img;

static u8 *img_block(Img *m, u64 bno)
{
    if (bno >= m->count)
        fail("internal: block %llu is past the container", (unsigned long long)bno);
    if (m->n == m->cap) {
        m->cap = m->cap ? 2 * m->cap : 1024;
        m->v = xrealloc(m->v, sizeof *m->v * m->cap);
    }
    m->v[m->n].bno = bno;
    return m->v[m->n++].b = xmalloc(BS);
}

static void obj_seal(u8 *b, u32 size, u64 oid, u32 type, u32 subtype)
{
    p64(b + 8, oid);
    p64(b + 16, XID);
    p32(b + 24, type);
    p32(b + 28, subtype);
    p64(b, fletcher64(b + 8, size - 8));
}

/* Records of a tree, by key. */
typedef struct { u8 *k, *v; u16 kl, vl; u64 child; } Rec;
typedef struct { Rec *v; size_t n, cap; } Recs2;

static Rec *rec_add(Recs2 *r, u16 kl, u16 vl)
{
    if (r->n == r->cap) {
        r->cap = r->cap ? 2 * r->cap : 256;
        r->v = xrealloc(r->v, sizeof *r->v * r->cap);
    }
    Rec *x = &r->v[r->n++];
    memset(x, 0, sizeof *x);
    x->k = xmalloc(kl);
    x->v = xmalloc(vl);
    x->kl = kl;
    x->vl = vl;
    return x;
}

static int fs_keycmp(const void *a, const void *b)
{
    const Rec *x = a, *y = b;
    u64 ix = g64(x->k) & OBJ_ID_MASK, iy = g64(y->k) & OBJ_ID_MASK;
    if (ix != iy) return ix < iy ? -1 : 1;
    u32 tx = (u32)(g64(x->k) >> 60), ty = (u32)(g64(y->k) >> 60);
    if (tx != ty) return tx < ty ? -1 : 1;
    if (tx == R_DIR_REC) {
        u32 hx = g32(x->k + 8) & ~0x3ffu, hy = g32(y->k + 8) & ~0x3ffu;
        if (hx != hy) return hx < hy ? -1 : 1;
        return strcmp((const char *)x->k + 12, (const char *)y->k + 12);
    }
    if (tx == R_XATTR)
        return strcmp((const char *)x->k + 10, (const char *)y->k + 10);
    if (tx == R_FILE_EXTENT) {
        u64 lx = g64(x->k + 8), ly = g64(y->k + 8);
        return lx < ly ? -1 : lx > ly;
    }
    return 0;
}

static int paddr_keycmp(const void *a, const void *b)
{
    const Rec *x = a, *y = b;
    u64 ix = g64(x->k), iy = g64(y->k);   /* object ids, then transaction (omap) or the same type (extents) */
    if (ix != iy) return ix < iy ? -1 : 1;
    if (x->kl >= 16) {
        u64 jx = g64(x->k + 8), jy = g64(y->k + 8);
        return jx < jy ? -1 : jx > jy;
    }
    return 0;
}

/* A B-tree built bottom-up. Nodes are given addresses by the caller (place), then written (tree_write). */
typedef struct {
    int fixed;            /* fixed-size keys and values (object maps) */
    u32 ks, vs;           /* their sizes */
    int physical;
    u32 subtype;
    u32 info_flags;
} TreeKind;

typedef struct { size_t first, count; u64 id, bno; int level; } TNode;
typedef struct {
    TreeKind kind;
    Recs2 levels[16];     /* level 0: the records; level n: one index record per level n-1 node */
    TNode *nodes;         /* in levels order, the root last */
    size_t nnodes;
    int height;
    u32 longest_k, longest_v;
} Tree;

/* The table of contents: fixed-size trees preallocate one for a full node; others round up to 8 entries. */
static u32 toc_bytes(const TreeKind *k, size_t n, int leaf)
{
    if (k->fixed)
        return (BS - 56) / (k->ks + (leaf ? k->vs : 8) + 4) * 4;
    return (u32)((n ? (n + 7) / 8 * 8 : 8) * 8);
}

static size_t node_bytes(const TreeKind *k, const Rec *r, size_t n, int root, int leaf)
{
    size_t sz = 56 + (root ? 40 : 0) + toc_bytes(k, n, leaf);
    for (size_t i = 0; i < n; i++)
        sz += k->fixed ? k->ks + (leaf ? k->vs : 8) : (size_t)r[i].kl + (leaf ? r[i].vl : 8);
    return sz;
}

static void tree_build(Tree *t, const TreeKind *kind, Recs2 *records)
{
    memset(t, 0, sizeof *t);
    t->kind = *kind;
    t->levels[0] = *records;
    for (size_t i = 0; i < records->n; i++) {
        if (records->v[i].kl > t->longest_k) t->longest_k = records->v[i].kl;
        if (records->v[i].vl > t->longest_v) t->longest_v = records->v[i].vl;
    }
    for (int level = 0;; level++) {
        if (level >= 15)
            fail("internal: tree too tall");
        Recs2 *rs = &t->levels[level];
        int leaf = level == 0;
        if (node_bytes(kind, rs->v, rs->n, 1, leaf) <= BS) {
            t->nodes = xrealloc(t->nodes, sizeof *t->nodes * (t->nnodes + 1));
            t->nodes[t->nnodes++] = (TNode){ 0, rs->n, 0, 0, level };
            t->height = level + 1;
            return;
        }
        Recs2 *up = &t->levels[level + 1];
        size_t at = 0;
        while (at < rs->n) {
            size_t take = 1;
            while (at + take < rs->n && node_bytes(kind, rs->v + at, take + 1, 0, leaf) <= BS)
                take++;
            if (node_bytes(kind, rs->v + at, take, 0, leaf) > BS)
                fail("internal: a record does not fit in a node");
            t->nodes = xrealloc(t->nodes, sizeof *t->nodes * (t->nnodes + 1));
            t->nodes[t->nnodes++] = (TNode){ at, take, 0, 0, level };
            Rec *x = rec_add(up, rs->v[at].kl, 8);
            memcpy(x->k, rs->v[at].k, rs->v[at].kl);
            x->child = t->nnodes - 1;
            at += take;
        }
    }
}

static void tree_write(Img *m, Tree *t)
{
    const TreeKind *kind = &t->kind;
    for (size_t ni = 0; ni < t->nnodes; ni++) {
        TNode *nd = &t->nodes[ni];
        int root = ni == t->nnodes - 1, leaf = nd->level == 0;
        Rec *rs = t->levels[nd->level].v + nd->first;
        u8 *b = img_block(m, nd->bno);
        u32 toc_len = toc_bytes(kind, nd->count, leaf), keys = 56 + toc_len, vend = BS - (root ? 40 : 0);
        u32 ko = 0, vo = 0;
        for (size_t i = 0; i < nd->count; i++) {
            const Rec *r = &rs[i];
            u32 kl = kind->fixed ? kind->ks : r->kl;
            u32 vl = leaf ? (kind->fixed ? kind->vs : r->vl) : 8;
            memcpy(b + keys + ko, r->k, r->kl);
            vo += vl;
            if (leaf)
                memcpy(b + vend - vo, r->v, r->vl);
            else
                p64(b + vend - vo, t->nodes[r->child].id);
            if (kind->fixed) {
                p16(b + 56 + 4 * i, (u16)ko);
                p16(b + 56 + 4 * i + 2, (u16)vo);
            } else {
                p16(b + 56 + 8 * i, (u16)ko);
                p16(b + 56 + 8 * i + 2, (u16)kl);
                p16(b + 56 + 8 * i + 4, (u16)vo);
                p16(b + 56 + 8 * i + 6, (u16)vl);
            }
            ko += kl;
        }
        if (keys + ko > vend - vo)
            fail("internal: node overflow");
        p16(b + 32, (u16)((root ? BTN_ROOT : 0) | (leaf ? BTN_LEAF : 0) | (kind->fixed ? BTN_FIXED : 0)));
        p16(b + 34, (u16)nd->level);
        p32(b + 36, (u32)nd->count);
        p16(b + 40, 0);
        p16(b + 42, (u16)toc_len);
        p16(b + 44, (u16)ko);
        p16(b + 46, (u16)(vend - vo - keys - ko));
        p16(b + 48, 0xffff);
        p16(b + 50, 0);
        p16(b + 52, 0xffff);
        p16(b + 54, 0);
        if (root) {
            u8 *info = b + BS - 40;
            p32(info, kind->info_flags);
            p32(info + 4, BS);
            p32(info + 8, kind->fixed ? kind->ks : 0);
            p32(info + 12, kind->fixed ? kind->vs : 0);
            p32(info + 16, kind->fixed ? (t->levels[0].n || kind->subtype == T_FREE_QUEUE ? kind->ks : 0) : t->longest_k);
            p32(info + 20, kind->fixed ? (t->levels[0].n || kind->subtype == T_FREE_QUEUE ? kind->vs : 0) : t->longest_v);
            p64(info + 24, t->levels[0].n);
            p64(info + 32, t->nnodes);
        }
        u32 storage = kind->subtype == T_FREE_QUEUE ? (u32)OBJ_EPHEMERAL : kind->physical ? (u32)OBJ_PHYSICAL : 0;
        obj_seal(b, BS, nd->id, storage | (root ? T_BTREE : T_BTREE_NODE), kind->subtype);
    }
}

/* The record helpers of the file-system tree. */
static Rec *fs_rec(Recs2 *r, u64 id, u32 type, u16 kextra, u16 vl)
{
    Rec *x = rec_add(r, (u16)(8 + kextra), vl);
    p64(x->k, (u64)type << 60 | id);
    return x;
}

static u32 name_hash(const char *name)
{
    u32 h = 0xffffffffu;
    for (const u8 *p = (const u8 *)name; *p; p++) {
        if (*p > 127)
            fail("a name in /private/var is not plain ASCII (%s); Henge cannot hash it yet", name);
        u8 c[4] = { *p, 0, 0, 0 };
        h = crc32c(h, c, 4);
    }
    return (h & 0x3fffff) << 10;
}

static void add_drec(Recs2 *r, u64 parent, const char *name, u64 ino, u64 added, u16 mode)
{
    size_t nl = strlen(name) + 1;
    if (nl > 256)
        fail("a name in /private/var is too long");
    Rec *x = fs_rec(r, parent, R_DIR_REC, (u16)(4 + nl), 18);
    p32(x->k + 8, name_hash(name) | (u32)nl);
    memcpy(x->k + 12, name, nl);
    p64(x->v, ino);
    p64(x->v + 8, added);
    p16(x->v + 16, (u16)(mode >> 12));
}

static void add_inode(Recs2 *r, const Ent *e, u64 parent, const char *name, u32 bs)
{
    int dstream = (e->mode & 0170000) == 0100000 && e->size;
    size_t nl = strlen(name) + 1, pn = (nl + 7) & ~(size_t)7;
    u16 nx = (u16)(1 + dstream);
    size_t used = pn + (dstream ? 40 : 0);
    Rec *x = fs_rec(r, e->ino, R_INODE, 0, (u16)(92 + 4 + 4 * nx + used));
    u8 *v = x->v;
    p64(v, parent);
    p64(v + 8, e->ino);
    p64(v + 16, e->btime);
    p64(v + 24, e->mtime);
    p64(v + 32, e->ctime);
    p64(v + 40, e->atime);
    p64(v + 48, INODE_NO_RSRC_FORK);
    p32(v + 56, (e->mode & 0170000) == 0040000 ? e->nkids : 1);
    p32(v + 60, 0);
    p32(v + 64, 0);
    p32(v + 68, e->bsd);
    p32(v + 72, e->uid);
    p32(v + 76, e->gid);
    p16(v + 80, e->mode);
    u8 *xf = v + 92;
    p16(xf, nx);
    p16(xf + 2, (u16)used);
    xf[4] = INO_NAME;
    xf[5] = XF_DO_NOT_COPY;
    p16(xf + 6, (u16)nl);
    u8 *data = xf + 4 + 4 * nx;
    memcpy(data, name, nl);
    if (dstream) {
        xf[8] = INO_DSTREAM;
        xf[9] = XF_SYSTEM;
        p16(xf + 10, 40);
        u8 *ds = data + pn;
        p64(ds, e->size);
        p64(ds + 8, e->nblk * bs);
        p64(ds + 24, e->size);
    }
}

typedef struct {
    Recs2 fs, extref;
    u64 next_ino, data_blocks;
    u64 files, dirs, links;
} Build;

static void collect(Build *b, Ent *e, u64 parent, const char *name)
{
    add_inode(&b->fs, e, parent, name, BS);
    u16 kind = e->mode & 0170000;
    if (kind == 0040000) {
        if (e->ino >= 16)
            b->dirs++;
        for (Ent *k = e->kids; k; k = k->next) {
            add_drec(&b->fs, e->ino, k->name, k->ino, k->btime, k->mode);
            collect(b, k, e->ino, k->name);
        }
    } else if (kind == 0120000) {
        b->links++;
        size_t tl = e->size + 1;
        Rec *x = fs_rec(&b->fs, e->ino, R_XATTR, (u16)(2 + 21), (u16)(4 + tl));
        p16(x->k + 8, 21);
        memcpy(x->k + 10, "com.apple.fs.symlink", 21);
        p16(x->v, XATTR_EMBEDDED | XATTR_FS_OWNED);
        p16(x->v + 2, (u16)tl);
        memcpy(x->v + 4, e->data, tl);
    } else {
        b->files++;
        if (e->size) {
            Rec *x = fs_rec(&b->fs, e->ino, R_DSTREAM_ID, 0, 4);
            p32(x->v, 1);
            x = fs_rec(&b->fs, e->ino, R_FILE_EXTENT, 8, 24);
            p64(x->k + 8, 0);
            p64(x->v, e->nblk * BS);
            p64(x->v + 8, e->phys);
            x = rec_add(&b->extref, 8, 20);
            p64(x->k, (u64)R_EXTENT << 60 | e->phys);
            p64(x->v, 1ULL << 60 | e->nblk);   /* kind NEW */
            p64(x->v + 8, e->ino);
            p32(x->v + 16, 1);
        }
    }
}

static void number(Ent *e, u64 *next) { for (Ent *k = e->kids; k; k = k->next) { k->ino = (*next)++; number(k, next); } }

static void place_data(Ent *e, u64 *at)
{
    if ((e->mode & 0170000) == 0100000 && e->size) {
        e->nblk = (e->size + BS - 1) / BS;
        e->phys = *at;
        *at += e->nblk;
    }
    for (Ent *k = e->kids; k; k = k->next)
        place_data(k, at);
}

static void write_data(Img *m, Ent *e)
{
    if ((e->mode & 0170000) == 0100000 && e->size)
        for (u64 i = 0; i < e->nblk; i++) {
            u64 n = e->size - i * BS < BS ? e->size - i * BS : BS;
            memcpy(img_block(m, e->phys + i), e->data + i * BS, n);
        }
    for (Ent *k = e->kids; k; k = k->next)
        write_data(m, k);
}

static u32 cpoint_desc_blocks(u64 n)
{
    if (n < 512 * 1024 / 4) return 8;
    if (n < 1024 * 1024 / 4) return 12;
    if (n < 50 * 1024 * 1024 / 4) return (u32)(20 + 60 * ((n - 1024 * 1024 / 4) / (512 * 1024 / 4)) / 23);
    return 280;
}

static u32 cpoint_data_blocks(u64 n)
{
    if (n < 4545) return 52;
    if (n < 13633) return 124;
    if (n < 36353) return (u32)(160 + 36 * ((n - 13633) / 4544));
    if (n < 131777) return (u32)(308 + 4 * ((n - 36353) / 4544));
    if (n < 262144) return (u32)(648 + 4 * ((n - 131777) / 4544));
    if (n == 262144) return 992;
    if (n < 1048576) {
        u64 off = (n - 262144) / 131072;
        return (u32)(1248 + 488 * off + 4 * (((long long)n - (long long)(261280 + off * 131776)) / 2272));
    }
    if (n < 4063232) return (u32)(4112 + 256 * ((n - 1048576) / 131072));
    if (n < 13107200) return (u32)(10000 + 256 * ((n - 4063232) / 131072));
    return 27672;
}

static u16 ip_fq_node_limit(u64 chunks)
{
    u16 r = (u16)(3 * (chunks + 751) / 1127 - 1);
    return r == 2 ? 3 : r;
}

static u16 main_fq_node_limit(u64 blocks)
{
    u16 r = blocks < 0x40000 ? (u16)(1 + (blocks - 1) / 4544) : blocks < 0x100000 ? (u16)(116 + (blocks - 261281) / 2272) : 512;
    return r == 2 ? 3 : r;
}

static void bit_set(u8 *bm, u64 from, u64 n)
{
    for (u64 i = from; i < from + n; i++)
        bm[i / 8] |= (u8)(1u << (i % 8));
}

static void empty_root(Img *m, u64 bno, u64 oid, u32 subtype, int physical)
{
    TreeKind k = { subtype == T_FREE_QUEUE, 16, 8, physical, subtype,
                   subtype == T_FREE_QUEUE ? BT_EPHEMERAL | BT_ALLOW_GHOSTS : BT_PHYSICAL | BT_KV_NONALIGNED };
    Recs2 none = {0};
    Tree t;
    tree_build(&t, &k, &none);
    t.nodes[0].id = oid;
    t.nodes[0].bno = bno;
    if (subtype == T_FREE_QUEUE) {
        /* mkapfs gives an empty free queue a table for a full node of fixed records */
        u8 *b = img_block(m, bno);
        u32 toc = (BS - 56) / (16 + 8 + 4) * 4;
        p16(b + 32, BTN_ROOT | BTN_LEAF | BTN_FIXED);
        p16(b + 42, (u16)toc);
        p16(b + 46, (u16)(BS - 56 - toc - 40));
        p16(b + 48, 0xffff);
        p16(b + 52, 0xffff);
        u8 *info = b + BS - 40;
        p32(info, BT_EPHEMERAL | BT_ALLOW_GHOSTS);
        p32(info + 4, BS);
        p32(info + 8, 16);
        p32(info + 12, 8);
        p32(info + 16, 16);
        p32(info + 20, 8);
        p64(info + 32, 1);
        obj_seal(b, BS, oid, (u32)OBJ_EPHEMERAL | T_BTREE, T_FREE_QUEUE);
        return;
    }
    tree_write(m, &t);
}

typedef struct {
    u64 blocks;
    const u8 *vol_uuid;
    Ent *root;          /* volume root (2) */
    int expanded;
} Layout;

static void write_container(Img *m, Layout *L, IpadosDataReport *rep)
{
    const u64 N = L->blocks;
    m->count = N;
    const u32 desc = cpoint_desc_blocks(N), datab = cpoint_data_blocks(N);
    const u64 DESC_BASE = 1, DATA_BASE = DESC_BASE + desc, END = DATA_BASE + datab;
    const u64 MAIN_OMAP = END, MAIN_OMAP_ROOT = END + 1, VOL_BNO = END + 2, VOL_OMAP = END + 3, VOL_OMAP_ROOT = END + 4,
              CAT_ROOT = END + 5, EXTREF_ROOT = END + 6, SNAP_ROOT = END + 7, IP_BMAP_BASE = END + 10;

    /* Space manager geometry, as mkapfs (no second tier). */
    const u64 chunks = (N + BLOCKS_PER_CHUNK - 1) / BLOCKS_PER_CHUNK;
    const u32 cibs = (u32)((chunks + CHUNKS_PER_CIB - 1) / CHUNKS_PER_CIB);
    if (cibs > 1)
        fail("internal: the container is too big for one chunk-info block");
    const u64 ip_blocks = (chunks + cibs) * 3;
    const u32 ip_bm_size = (u32)((ip_blocks + BLOCKS_PER_CHUNK - 1) / BLOCKS_PER_CHUNK), ip_bmap_blocks = 16 * ip_bm_size;
    const u64 ip_base = IP_BMAP_BASE + ip_bmap_blocks;
    const u32 bm_addr_off = BITMAP_XID_OFF + 8 * ip_bm_size;
    const u32 bm_free_next_off = bm_addr_off + ((2 * ip_bm_size + 7) & ~7u);
    const u32 cib_addr_off = bm_free_next_off + ip_bmap_blocks * 2;
    const u32 tier2_addr_off = cib_addr_off + cibs * 8;
    const u32 sm_size = ((cibs * 8 + cib_addr_off + BS - 1) / BS) * BS, sm_blocks = sm_size / BS;
    if (sm_blocks != 1)
        fail("internal: the space manager takes %u blocks", sm_blocks);
    const u64 REAPER_BNO = DATA_BASE, SM_BNO = REAPER_BNO + 1, IP_FQ_BNO = SM_BNO + sm_blocks, MAIN_FQ_BNO = IP_FQ_BNO + 1;
    const u32 eph_total = (u32)(MAIN_FQ_BNO - REAPER_BNO + 1);

    /* Inode numbers, then where the file data goes: right after the internal pool. */
    L->root->ino = 2;
    u64 next_ino = 16;
    number(L->root, &next_ino);
    u64 at = ip_base + ip_blocks;
    place_data(L->root, &at);

    /* The file-system records. */
    Build b = {0};
    Ent priv = { .name = "private-dir", .mode = 0040755, .ino = 3 };
    priv.btime = priv.mtime = priv.ctime = priv.atime = now_ns();
    add_drec(&b.fs, 1, "root", 2, L->root->btime, L->root->mode);
    add_drec(&b.fs, 1, "private-dir", 3, priv.btime, priv.mode);
    collect(&b, L->root, 1, "root");
    add_inode(&b.fs, &priv, 1, "private-dir", BS);
    qsort(b.fs.v, b.fs.n, sizeof *b.fs.v, fs_keycmp);
    for (size_t i = 1; i < b.fs.n; i++)
        if (!fs_keycmp(&b.fs.v[i - 1], &b.fs.v[i]))
            fail("internal: two file-system records with one key");
    qsort(b.extref.v, b.extref.n, sizeof *b.extref.v, paddr_keycmp);

    /* The trees, and where their nodes go: after the data. */
    TreeKind fsk = { 0, 0, 0, 0, T_FSTREE, BT_KV_NONALIGNED };
    Tree fst;
    tree_build(&fst, &fsk, &b.fs);
    u64 next_oid = FIRST_FREE_OID;
    for (size_t i = 0; i < fst.nnodes; i++) {
        int root = i == fst.nnodes - 1;
        fst.nodes[i].id = root ? CAT_ROOT_OID : next_oid++;
        fst.nodes[i].bno = root ? CAT_ROOT : at++;
    }
    TreeKind erk = { 0, 0, 0, 1, T_BLOCKREFTREE, BT_PHYSICAL | BT_KV_NONALIGNED };
    Tree ert;
    tree_build(&ert, &erk, &b.extref);
    for (size_t i = 0; i < ert.nnodes; i++) {
        int root = i == ert.nnodes - 1;
        ert.nodes[i].bno = ert.nodes[i].id = root ? EXTREF_ROOT : at++;
    }
    Recs2 om = {0};
    for (size_t i = 0; i < fst.nnodes; i++) {
        Rec *x = rec_add(&om, 16, 16);
        p64(x->k, fst.nodes[i].id);
        p64(x->k + 8, XID);
        p32(x->v, 0);
        p32(x->v + 4, BS);
        p64(x->v + 8, fst.nodes[i].bno);
    }
    qsort(om.v, om.n, sizeof *om.v, paddr_keycmp);
    TreeKind omk = { 1, 16, 16, 1, T_OMAP, BT_PHYSICAL };
    Tree omt;
    tree_build(&omt, &omk, &om);
    for (size_t i = 0; i < omt.nnodes; i++) {
        int root = i == omt.nnodes - 1;
        omt.nodes[i].bno = omt.nodes[i].id = root ? VOL_OMAP_ROOT : at++;
    }
    const u64 alloc_end = at;
    if (alloc_end > N)
        fail("the Data disk's contents need %llu MB; the container is %llu MB",
             (unsigned long long)(alloc_end * BS >> 20), (unsigned long long)(N * BS >> 20));

    write_data(m, L->root);
    tree_write(m, &fst);
    tree_write(m, &ert);
    tree_write(m, &omt);
    empty_root(m, SNAP_ROOT, SNAP_ROOT, T_SNAPMETATREE, 1);

    /* The volume's object map. */
    u8 *o = img_block(m, VOL_OMAP);
    p32(o + 40, (u32)OBJ_PHYSICAL | T_BTREE);
    p32(o + 44, (u32)OBJ_PHYSICAL | T_BTREE);
    p64(o + 48, VOL_OMAP_ROOT);
    obj_seal(o, BS, VOL_OMAP, (u32)OBJ_PHYSICAL | T_OMAP, 0);

    /* Blocks the volume owns: its object map and that tree, its three trees' nodes, and the file data. */
    u64 fs_alloc;
    {
        u64 data = 0;
        for (size_t i = 0; i < b.extref.n; i++)
            data += g64(b.extref.v[i].v) & 0x0fffffffffffffffULL;
        fs_alloc = 1 /* omap */ + omt.nnodes + fst.nnodes + ert.nnodes + 1 /* snapshot tree */ + data;
    }

    /* The volume superblock. */
    u8 *v = img_block(m, VOL_BNO);
    memcpy(v + 32, "APSB", 4);
    p64(v + 40, 2);            /* hard-link map records */
    p64(v + 56, 0x8 | (L->expanded ? 0x200 : 0));   /* normalization-insensitive (case-sensitive); expanded records */
    p64(v + 88, fs_alloc);
    p16(v + 96, 5);            /* meta crypto: version 5.0, class F, revision 1 */
    p32(v + 104, 6);
    p16(v + 112, 1);
    p32(v + 116, T_BTREE);
    p32(v + 120, (u32)OBJ_PHYSICAL | T_BTREE);
    p32(v + 124, (u32)OBJ_PHYSICAL | T_BTREE);
    p64(v + 128, VOL_OMAP);
    p64(v + 136, CAT_ROOT_OID);
    p64(v + 144, EXTREF_ROOT);
    p64(v + 152, SNAP_ROOT);
    p64(v + 176, next_ino);
    p64(v + 184, b.files);
    p64(v + 192, b.dirs);
    p64(v + 200, b.links);
    p64(v + 224, fs_alloc);
    memcpy(v + 240, L->vol_uuid, 16);
    p64(v + 256, now_ns());
    p64(v + 264, 1);           /* unencrypted */
    snprintf((char *)v + 272, 32, "henge ipados_data");
    p64(v + 304, now_ns());
    p64(v + 312, XID);
    strcpy((char *)v + 704, "OwnerData");
    p32(v + 960, 3);
    obj_seal(v, BS, VOL_OID, T_FS, 0);

    /* The container's object map: the volume. */
    Recs2 cm = {0};
    Rec *x = rec_add(&cm, 16, 16);
    p64(x->k, VOL_OID);
    p64(x->k + 8, XID);
    p32(x->v + 4, BS);
    p64(x->v + 8, VOL_BNO);
    Tree cmt;
    tree_build(&cmt, &omk, &cm);
    cmt.nodes[0].bno = cmt.nodes[0].id = MAIN_OMAP_ROOT;
    tree_write(m, &cmt);
    o = img_block(m, MAIN_OMAP);
    p32(o + 32, 1);            /* manually managed */
    p32(o + 40, (u32)OBJ_PHYSICAL | T_BTREE);
    p32(o + 44, (u32)OBJ_PHYSICAL | T_BTREE);
    p64(o + 48, MAIN_OMAP_ROOT);
    obj_seal(o, BS, MAIN_OMAP, (u32)OBJ_PHYSICAL | T_OMAP, 0);

    /* Allocation: what is in use, chunk by chunk. */
    const u64 used_chunks = (alloc_end + BLOCKS_PER_CHUNK - 1) / BLOCKS_PER_CHUNK;
    if (used_chunks + cibs > ip_blocks)
        fail("internal: the internal pool is too small");
    u8 *bm = xmalloc(used_chunks * BS);
    bit_set(bm, 0, 1);
    bit_set(bm, DESC_BASE, desc);
    bit_set(bm, DATA_BASE, datab);
    bit_set(bm, MAIN_OMAP, 8);
    bit_set(bm, IP_BMAP_BASE, ip_bmap_blocks);
    bit_set(bm, ip_base, ip_blocks);
    bit_set(bm, ip_base + ip_blocks, alloc_end - (ip_base + ip_blocks));
    u64 used_total = 0;
    const u64 first_chunk_bmap = ip_base, first_cib = ip_base + used_chunks;
    u8 *cib = img_block(m, first_cib);
    p32(cib + 32, 0);
    p32(cib + 36, (u32)chunks);
    for (u64 c = 0; c < chunks; c++) {
        u8 *ci = cib + 40 + 32 * c;
        u64 start = c * BLOCKS_PER_CHUNK;
        u32 count = (u32)(N - start < BLOCKS_PER_CHUNK ? N - start : BLOCKS_PER_CHUNK), used = 0;
        if (c < used_chunks) {
            for (u32 i = 0; i < count; i++)
                used += bm[(start + i) / 8] >> ((start + i) % 8) & 1;
            u8 *chunk_bm = img_block(m, first_chunk_bmap + c);
            memcpy(chunk_bm, bm + c * BS, BS);
            p64(ci + 24, first_chunk_bmap + c);
        }
        p64(ci, XID);
        p64(ci + 8, start);
        p32(ci + 16, count);
        p32(ci + 20, count - used);
        used_total += used;
    }
    obj_seal(cib, BS, first_cib, (u32)OBJ_PHYSICAL | T_CIB, 0);
    free(bm);

    /* The space manager (ephemeral). */
    u8 *sm = img_block(m, SM_BNO);
    p32(sm + 32, BS);
    p32(sm + 36, BLOCKS_PER_CHUNK);
    p32(sm + 40, CHUNKS_PER_CIB);
    p32(sm + 44, (BS - 40) / 8);
    p64(sm + 48, N);
    p64(sm + 56, chunks);
    p32(sm + 64, cibs);
    p32(sm + 68, 0);
    p64(sm + 72, N - used_total);
    p32(sm + 80, cib_addr_off);
    p32(sm + 96 + 32, tier2_addr_off);
    p32(sm + 148, 16);         /* internal-pool bitmap transaction multiplier */
    p64(sm + 152, ip_blocks);
    p32(sm + 160, ip_bm_size);
    p32(sm + 164, ip_bmap_blocks);
    p64(sm + 168, IP_BMAP_BASE);
    p64(sm + 176, ip_base);
    p64(sm + 200 + 8, IP_FQ_OID);
    p16(sm + 200 + 24, ip_fq_node_limit(chunks));
    p64(sm + 240 + 8, MAIN_FQ_OID);
    p16(sm + 240 + 24, main_fq_node_limit(N));
    p16(sm + 320, (u16)ip_bm_size);
    p16(sm + 322, (u16)(ip_bmap_blocks - 1));
    p32(sm + 324, BITMAP_XID_OFF);
    p32(sm + 328, bm_addr_off);
    p32(sm + 332, bm_free_next_off);
    for (u32 i = 0; i < ip_bm_size; i++) {
        p64(sm + BITMAP_XID_OFF + 8 * i, XID);
        p16(sm + bm_addr_off + 2 * i, (u16)i);
    }
    for (u32 i = 0; i < ip_bmap_blocks; i++)
        p16(sm + bm_free_next_off + 2 * i, i < ip_bm_size || i == ip_bmap_blocks - 1 ? 0xffff : (u16)(i + 1));
    p64(sm + cib_addr_off, first_cib);
    obj_seal(sm, BS, SPACEMAN_OID, (u32)OBJ_EPHEMERAL | T_SPACEMAN, 0);

    /* The internal pool's own bitmap: its chunk bitmaps and chunk-info block. */
    u8 *ipb = img_block(m, IP_BMAP_BASE);
    bit_set(ipb, first_cib - ip_base, cibs);
    bit_set(ipb, first_chunk_bmap - ip_base, used_chunks);

    empty_root(m, IP_FQ_BNO, IP_FQ_OID, T_FREE_QUEUE, 0);
    empty_root(m, MAIN_FQ_BNO, MAIN_FQ_OID, T_FREE_QUEUE, 0);

    u8 *rp = img_block(m, REAPER_BNO);
    p64(rp + 32, 1);
    p32(rp + 64, 1);
    p32(rp + 108, BS - 112);
    obj_seal(rp, BS, REAPER_OID, (u32)OBJ_EPHEMERAL | T_REAPER, 0);

    /* Checkpoint: its map, the superblock copy, and block 0. */
    u8 *cm_b = img_block(m, DESC_BASE);
    p32(cm_b + 32, 1);         /* last map */
    p32(cm_b + 36, 4);
    struct { u32 type, subtype, size; u64 oid, paddr; } maps[4] = {
        { (u32)OBJ_EPHEMERAL | T_REAPER, 0, BS, REAPER_OID, REAPER_BNO },
        { (u32)OBJ_EPHEMERAL | T_SPACEMAN, 0, sm_size, SPACEMAN_OID, SM_BNO },
        { (u32)OBJ_EPHEMERAL | T_BTREE, T_FREE_QUEUE, BS, IP_FQ_OID, IP_FQ_BNO },
        { (u32)OBJ_EPHEMERAL | T_BTREE, T_FREE_QUEUE, BS, MAIN_FQ_OID, MAIN_FQ_BNO },
    };
    for (int i = 0; i < 4; i++) {
        u8 *e = cm_b + 40 + 40 * i;
        p32(e, maps[i].type);
        p32(e + 4, maps[i].subtype);
        p32(e + 8, maps[i].size);
        p64(e + 24, maps[i].oid);
        p64(e + 32, maps[i].paddr);
    }
    obj_seal(cm_b, BS, DESC_BASE, (u32)OBJ_PHYSICAL | T_CHECKPOINT_MAP, 0);

    u8 nx[BS];
    memset(nx, 0, sizeof nx);
    memcpy(nx + 32, "NXSB", 4);
    p32(nx + 36, BS);
    p64(nx + 40, N);
    p64(nx + 64, 2);           /* version 2 */
    u8 cu[16];
    random_bytes(cu, 16);
    cu[6] = (u8)((cu[6] & 0x0f) | 0x40);
    cu[8] = (u8)((cu[8] & 0x3f) | 0x80);
    memcpy(nx + 72, cu, 16);
    p64(nx + 88, next_oid > FIRST_FREE_OID ? next_oid : FIRST_FREE_OID);
    p64(nx + 96, XID + 1);
    p32(nx + 104, desc);
    p32(nx + 108, datab);
    p64(nx + 112, DESC_BASE);
    p64(nx + 120, DATA_BASE);
    p32(nx + 128, 2);
    p32(nx + 132, eph_total);
    p32(nx + 140, 2);
    p32(nx + 148, eph_total);
    p64(nx + 152, SPACEMAN_OID);
    p64(nx + 160, MAIN_OMAP);
    p64(nx + 168, REAPER_OID);
    u64 maxfs = (N * BS + (512ULL << 20) - 1) / (512ULL << 20);
    p32(nx + 180, (u32)(maxfs > 100 ? 100 : maxfs));
    p64(nx + 184, VOL_OID);
    p64(nx + 1312, 8ULL << 32 | 4 << 16 | 1);
    obj_seal(nx, BS, 1, (u32)OBJ_EPHEMERAL | T_NX, 0);
    memcpy(img_block(m, DESC_BASE + 1), nx, BS);
    memcpy(img_block(m, 0), nx, BS);

    if (rep) {
        rep->files = (int)b.files;
        rep->folders = (int)b.dirs;
        rep->symlinks = (int)b.links;
        rep->used_blocks = used_total;
    }
}

/* ---------------------------------------------------------------------------------------------------------------- */
/* Output: DBRDISK1 (DarwinBoot's packed RAM disk: the nonzero pages), or a raw image                                */

static int blk_cmp(const void *a, const void *b)
{
    u64 x = ((const Blk *)a)->bno, y = ((const Blk *)b)->bno;
    return x < y ? -1 : x > y;
}

static int all_zero(const u8 *b)
{
    for (u32 i = 0; i < BS; i++)
        if (b[i])
            return 0;
    return 1;
}

static void write_all(int fd, const void *p, size_t n, off_t off, const char *path)
{
    const u8 *c = p;
    while (n) {
        ssize_t w = off < 0 ? write(fd, c, n) : pwrite(fd, c, n, off);
        if (w <= 0)
            fail("cannot write %s: %s", path, strerror(errno));
        c += w;
        n -= (size_t)w;
        if (off >= 0)
            off += w;
    }
}

static void img_output(Img *m, const char *path, int raw)
{
    qsort(m->v, m->n, sizeof *m->v, blk_cmp);
    for (size_t i = 1; i < m->n; i++)
        if (m->v[i].bno == m->v[i - 1].bno)
            fail("internal: block %llu written twice", (unsigned long long)m->v[i].bno);
    char part[4096];
    snprintf(part, sizeof part, "%s.part", path);
    int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0)
        fail("cannot create %s: %s", part, strerror(errno));
    if (raw) {
        if (ftruncate(fd, (off_t)(m->count * BS)))
            fail("cannot size %s: %s", part, strerror(errno));
        for (size_t i = 0; i < m->n; i++)
            if (!all_zero(m->v[i].b))
                write_all(fd, m->v[i].b, BS, (off_t)(m->v[i].bno * BS), part);
    } else {
        /* Extents of consecutive nonzero pages. */
        size_t ext = 0;
        u64 prev = ~0ULL;
        for (size_t i = 0; i < m->n; i++) {
            if (all_zero(m->v[i].b))
                continue;
            if (!ext || m->v[i].bno != prev + 1)
                ext++;
            prev = m->v[i].bno;
        }
        if (ext > 65536)
            fail("the Data disk has too many pieces for the packed format");
        u8 head[32];
        memcpy(head, "DBRDISK1", 8);
        p32(head + 8, 1);
        p32(head + 12, BS);
        p64(head + 16, m->count * BS);
        p64(head + 24, ext);
        write_all(fd, head, 32, -1, part);
        u64 start = 0, len = 0;
        prev = 0;
        for (size_t i = 0; i <= m->n; i++) {
            int end = i == m->n;
            if (!end && all_zero(m->v[i].b))
                continue;
            if (end || !len || m->v[i].bno != prev + 1) {
                if (len) {
                    u8 e[16];
                    p64(e, start * BS);
                    p64(e + 8, len * BS);
                    write_all(fd, e, 16, -1, part);
                }
                if (end)
                    break;
                start = m->v[i].bno;
                len = 0;
            }
            len++;
            prev = m->v[i].bno;
        }
        for (size_t i = 0; i < m->n; i++)
            if (!all_zero(m->v[i].b))
                write_all(fd, m->v[i].b, BS, -1, part);
    }
    if (fsync(fd) || close(fd))
        fail("cannot write %s: %s", part, strerror(errno));
    if (rename(part, path))
        fail("cannot rename %s: %s", part, strerror(errno));
}

/* ---------------------------------------------------------------------------------------------------------------- */

int hv_ipados_data(const IpadosDataOptions *opt, IpadosDataReport *rep)
{
    static Src src;
    static Img img;
    memset(&img, 0, sizeof img);
    if (rep)
        memset(rep, 0, sizeof *rep);
    if (setjmp(fail_jump)) {
        fprintf(stderr, "henge: Data disk: %s\n", fail_text);
        if (rep)
            snprintf(rep->error, sizeof rep->error, "%s", fail_text);
        if (src.fd > 0)
            close(src.fd);
        src.fd = 0;
        return -1;
    }
    if (opt->gib < 1 || opt->gib > 15)   /* one chunk-info block; the board's seed is 2 GB and grows in the store */
        fail("the Data seed's size must be 1 to 15 GB");
    if (!opt->build || !*opt->build)
        fail("no iPadOS build given");
    src_open(&src, opt->os_img);
    if (!src.hashed)
        fail("os.img's volume is not normalization-insensitive; unexpected for iPadOS");
    fprintf(stderr, "henge: reading /private/var from os.img\n");
    u64 var = src_lookup(&src, "/private/var");
    Recs vr;
    recs_load(&src, var, &vr);
    Ent *root = ent_new(NULL, "root", g16(vr.inode + 80), g32(vr.inode + 72), g32(vr.inode + 76));
    root->btime = g64(vr.inode + 16);
    root->mtime = g64(vr.inode + 24);
    root->ctime = g64(vr.inode + 32);
    root->atime = g64(vr.inode + 40);
    recs_free(&vr);
    Count c = {0};
    copy_dir(&src, var, root, 1, &c, 0);
    close(src.fd);
    src.fd = 0;
    fprintf(stderr, "henge: %d files (%llu KB), %d folders, %d symlinks from os.img%s\n", c.files,
            (unsigned long long)(c.bytes >> 10), c.dirs, c.links, c.skipped ? " (special files left out)" : "");
    seed_edits(root, opt->build);
    Layout L = { (u64)opt->gib << 18, opt->vol_uuid, root, !opt->no_expanded_records };
    fprintf(stderr, "henge: writing the Data disk (%d GB container)\n", opt->gib);
    write_container(&img, &L, rep);
    img_output(&img, opt->out, opt->raw);
    for (size_t i = 0; i < img.n; i++)
        free(img.v[i].b);
    free(img.v);
    fprintf(stderr, "henge: Data disk written: %s\n", opt->out);
    return 0;
}

#ifdef IPADOS_DATA_MAIN
int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "usage: %s OS.IMG OUT BUILD VOLUME-UUID [GIB] [--raw] [--no-expanded-records]\n", argv[0]);
        return 2;
    }
    u8 uuid[16];
    if (sscanf(argv[4], "%2hhx%2hhx%2hhx%2hhx-%2hhx%2hhx-%2hhx%2hhx-%2hhx%2hhx-%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx",
               &uuid[0], &uuid[1], &uuid[2], &uuid[3], &uuid[4], &uuid[5], &uuid[6], &uuid[7], &uuid[8], &uuid[9],
               &uuid[10], &uuid[11], &uuid[12], &uuid[13], &uuid[14], &uuid[15]) != 16) {
        fprintf(stderr, "bad UUID\n");
        return 2;
    }
    IpadosDataOptions o = { argv[1], argv[2], argv[3], uuid, argc > 5 && argv[5][0] != '-' ? atoi(argv[5]) : 2, 0, 0 };
    for (int i = 5; i < argc; i++)
        if (!strcmp(argv[i], "--raw"))
            o.raw = 1;
        else if (!strcmp(argv[i], "--no-expanded-records"))
            o.no_expanded_records = 1;
    IpadosDataReport r;
    if (hv_ipados_data(&o, &r))
        return 1;
    printf("files %d folders %d symlinks %d used blocks %llu\n", r.files, r.folders, r.symlinks, (unsigned long long)r.used_blocks);
    return 0;
}
#endif
