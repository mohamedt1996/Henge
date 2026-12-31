/* The iPadOS machine's screen and touch devices (host/droidvm.c), driven through their registers as the board's drivers
   (UniXNU-droidvm DroidVMVirtioGpu.cpp, DroidVMVirtioInput.c) do. No VM: the guest is this process. */
#include "../host/droidvm.c"

const uint8_t hv_droidvm_shim_start[1], hv_droidvm_shim_end[1], hv_droidvm_shim_params[1];

/* The NAT (net_slirp.c), played by the test: what the guest sent, and frames waiting for it. */
static int (*nat_receive)(const uint8_t *, uint32_t);
static void (*nat_wake)(void);
static uint8_t nat_sent[2048], nat_wait[4][2048];
static uint32_t nat_sent_len, nat_sent_n, nat_len[4], nat_head, nat_tail;
int hv_net_attach_board(int (*receive)(const uint8_t *, uint32_t), void (*wake)(void)) { nat_receive = receive, nat_wake = wake; return 0; }
void hv_net_detach(void) {}
void hv_vm_set_this_cpu(int i) { (void)i; }
void hv_host_cpu_thread(void) {}
void hv_net_send(const uint8_t *f, uint32_t len) { memcpy(nat_sent, f, nat_sent_len = len), nat_sent_n++; }
void hv_net_poll(void) {
    while (nat_head != nat_tail && nat_receive(nat_wait[nat_head % 4], nat_len[nat_head % 4])) nat_head++;
}

static int bad;
#define CHECK(c) do { if (!(c)) printf("FAIL line %d: %s\n", __LINE__, #c), bad++; } while (0)
#define G(off) (WINDOW_PA + (off))
static uint64_t W(int s) { return VIRTIO_BASE + VIRTIO_STRIDE * (uint64_t)s; }
static uint32_t rd(int s, uint32_t o) { return (uint32_t)mmio(W(s) + o, 0, 0, 4); }
static void wr(int s, uint32_t o, uint32_t v) { mmio(W(s) + o, v, 1, 4); }

static void start(int s, int id, uint32_t qn, uint64_t at) {
    CHECK(rd(s, 0) == 0x74726976 && rd(s, 4) == 2 && rd(s, 8) == (uint32_t)id);
    wr(s, 0x70, 0);
    CHECK(rd(s, 0x70) == 0);
    wr(s, 0x70, 3);
    wr(s, 0x14, 1);
    CHECK(rd(s, 0x10) & 1);
    wr(s, 0x24, 0), wr(s, 0x20, 2), wr(s, 0x24, 1), wr(s, 0x20, 1), wr(s, 0x70, 11);
    CHECK(rd(s, 0x70) & 8);
    for (uint32_t q = 0; q < 2; q++) {
        uint32_t n = q ? 4 : qn;
        uint64_t p = at + q * 0x4000;
        memset(gptr(p, 0x4000), 0, 0x4000);
        wr(s, 0x30, q);
        CHECK(!rd(s, 0x44) && rd(s, 0x34) >= n);
        wr(s, 0x38, n);
        wr(s, 0x80, (uint32_t)p), wr(s, 0x84, 0), wr(s, 0x90, (uint32_t)p + 0x2000), wr(s, 0x94, 0);
        wr(s, 0xa0, (uint32_t)p + 0x2800), wr(s, 0xa4, 0), wr(s, 0x44, 1);
    }
    wr(s, 0x70, 15);
    CHECK((rd(s, 0x70) & 0x4f) == 15);
}
static void desc(uint64_t q, int i, uint64_t a, uint32_t l, uint16_t f, uint16_t n) {
    uint8_t *d = gptr(q + 16 * i, 16);
    memcpy(d, &a, 8), memcpy(d + 8, &l, 4), memcpy(d + 12, &f, 2), memcpy(d + 14, &n, 2);
}

#define GQ G(0x10000)
static uint16_t gidx;
static uint32_t gcmd(uint32_t type, const void *body, uint32_t len, uint32_t cap) {
    uint8_t *rq = gptr(G(0x20000), 0x20000);
    GpuHdr h = {.type = type, .flags = 1, .fence = 100u + gidx}, a;
    memcpy(rq, &h, sizeof h), memcpy(rq + sizeof h, body, len);
    desc(GQ, 0, G(0x20000), (uint32_t)sizeof h + len, 1, 1);
    desc(GQ, 1, G(0x40000), cap, 2, 0);
    volatile uint16_t *av = gptr(GQ + 0x2000, 2048), *us = gptr(GQ + 0x2800, 8);
    av[2 + gidx % 512] = 0;
    __atomic_store_n(&av[1], ++gidx, __ATOMIC_SEQ_CST);
    wr(GPU_SLOT, 0x50, 0);
    for (int i = 0; i < 5000 && __atomic_load_n(&us[1], __ATOMIC_SEQ_CST) != gidx; i++) usleep(1000);
    CHECK(us[1] == gidx);
    memcpy(&a, gptr(G(0x40000), 4096), sizeof a);
    CHECK((a.flags & 1) && a.fence == h.fence);
    return a.type;
}

static void gpu(void) {
    enum { WW = 96, HH = 64 };
    start(GPU_SLOT, 16, 512, GQ);
    CHECK(rd(GPU_SLOT, 0x108) == 1);
    uint8_t *an = gptr(G(0x40000), 4096);
    CHECK(gcmd(0x100, "", 0, 4096) == 0x1101);
    uint32_t m[6];
    memcpy(m, an + 24, sizeof m);
    CHECK(m[2] == screen_w && m[3] == screen_h && m[4] == 1);
    CHECK(gcmd(0x10a, (uint32_t[2]){0, 0}, 8, 4096) == 0x1104);
    uint8_t *t = an + 32 + 54, sum = 0;
    for (int i = 0; i < 128; i++) sum += an[32 + i];
    uint32_t across = (t[2] | (t[4] >> 4) << 8) + (t[3] | (t[4] & 15) << 8), down = (t[5] | (t[7] >> 4) << 8) + (t[6] | (t[7] & 15) << 8);
    uint64_t clk = (uint64_t)(t[0] | t[1] << 8) * 10000;
    CHECK(sum == 0 && (clk + (uint64_t)across * down / 2) / ((uint64_t)across * down) == 60);

    CHECK(gcmd(0x101, (uint32_t[4]){7, 2, WW, HH}, 16, 24) == 0x1100);
    CHECK(gcmd(0x101, (uint32_t[4]){7, 2, WW, HH}, 16, 24) == 0x1203); /* taken */
    CHECK(gcmd(0x101, (uint32_t[4]){8, 2, 16384, 16384}, 16, 24) == 0x1201); /* too big */
    /* backing in scattered pages, out of order */
    struct { uint32_t id, count; Backing b[6]; } at = {7, 6};
    for (int i = 0; i < 6; i++) at.b[i] = (Backing){G(0x100000 + (uint64_t)(5 - i) * 0x3000), 4096, 0};
    for (uint32_t i = 0; i < WW * HH; i++) {
        uint32_t o = i * 4, v = 0x00100000u + i * 7;
        memcpy(gptr(at.b[o >> 12].addr + (o & 4095), 4), &v, 4);
    }
    CHECK(gcmd(0x106, &at, sizeof at, 24) == 0x1100);
    struct { GpuRect r; uint64_t off; uint32_t id, pad; } tr = {{0, 0, WW, HH}, 0, 7, 0};
    CHECK(gcmd(0x105, &tr, sizeof tr, 24) == 0x1100);
    uint8_t *buf = NULL;
    size_t cap = 0;
    uint32_t w = 0, h = 0;
    uint64_t gen = 0;
    CHECK(hv_droidvm_frame(&buf, &cap, &w, &h, &gen) == -1);
    struct { GpuRect r; uint32_t scanout, id; } sc = {{0, 0, WW, HH}, 0, 7};
    CHECK(gcmd(0x103, &sc, sizeof sc, 24) == 0x1100);
    struct { GpuRect r; uint32_t id, pad; } fl = {{0, 0, WW, HH}, 7, 0};
    CHECK(gcmd(0x104, &fl, sizeof fl, 24) == 0x1100);
    CHECK(hv_droidvm_frame(&buf, &cap, &w, &h, &gen) == 1 && w == WW && h == HH);
    int wrong = 0;
    for (uint32_t i = 0; i < WW * HH; i++) wrong += ((uint32_t *)buf)[i] != 0x00100000u + i * 7;
    CHECK(!wrong);
    CHECK(hv_droidvm_frame(&buf, &cap, &w, &h, &gen) == 0);
    /* a part of it: one pixel block changes, the rest stays */
    uint32_t red = 0x00ff0000, o = (10 * WW + 20) * 4;
    memcpy(gptr(at.b[o >> 12].addr + (o & 4095), 4), &red, 4);
    tr.r = (GpuRect){20, 10, 1, 1}, tr.off = o;
    CHECK(gcmd(0x105, &tr, sizeof tr, 24) == 0x1100 && gcmd(0x104, &fl, sizeof fl, 24) == 0x1100);
    CHECK(hv_droidvm_frame(&buf, &cap, &w, &h, &gen) == 1 && ((uint32_t *)buf)[10 * WW + 20] == red &&
          ((uint32_t *)buf)[10 * WW + 21] == 0x00100000u + (10 * WW + 21) * 7);
    /* what a broken guest could ask */
    tr.r = (GpuRect){0xffffffff, 0, 2, 1};
    CHECK(gcmd(0x105, &tr, sizeof tr, 24) == 0x1205);
    tr.r = (GpuRect){0, 0, WW, HH}, tr.off = 0xffffffffffffff00ull;
    CHECK(gcmd(0x105, &tr, sizeof tr, 24) == 0x1205);
    at.count = 0x10000000;
    CHECK(gcmd(0x106, &at, sizeof at, 24) == 0x1205);
    at.count = 6, at.b[0].addr = 0x1000;
    CHECK(gcmd(0x106, &at, sizeof at, 24) == 0x1100);
    tr.off = 0;
    CHECK(gcmd(0x105, &tr, sizeof tr, 24) == 0x1205);
    CHECK(gcmd(0x10c, "", 0, 24) == 0x1200); /* blobs are not offered */
    CHECK(gcmd(0x102, (uint32_t[2]){7, 0}, 8, 24) == 0x1100 && res_bytes == 0);
    CHECK(hv_droidvm_frame(&buf, &cap, &w, &h, &gen) == -1);
    /* the kernel's driver resets what the firmware left */
    CHECK(gcmd(0x101, (uint32_t[4]){9, 2, WW, HH}, 16, 24) == 0x1100);
    gidx = 0;
    start(GPU_SLOT, 16, 512, GQ);
    CHECK(res_bytes == 0 && gcmd(0x101, (uint32_t[4]){9, 2, WW, HH}, 16, 24) == 0x1100);
}

typedef struct { uint16_t type, code; int32_t value; } Ev;
static unsigned cfg(int s, uint8_t sel, uint8_t sub, uint8_t *out) {
    mmio(W(s) + 0x100, sel, 1, 1), mmio(W(s) + 0x101, sub, 1, 1);
    unsigned n = (uint8_t)mmio(W(s) + 0x102, 0, 0, 1);
    for (unsigned i = 0; i < n; i++) out[i] = (uint8_t)mmio(W(s) + 0x108 + i, 0, 0, 1);
    return n;
}
static void post(int s, uint64_t q, uint64_t ev, int n) {
    volatile uint16_t *av = gptr(q + 0x2000, 1024);
    uint16_t i = av[1];
    for (int k = 0; k < n; k++, i++) desc(q, i % 64, ev + (i % 64) * 8, 8, 2, 0), av[2 + i % 64] = i % 64;
    __atomic_store_n(&av[1], i, __ATOMIC_SEQ_CST);
    wr(s, 0x50, 0);
}
static int is(uint64_t ev, unsigned i, int t, int c, int v) {
    Ev e;
    memcpy(&e, gptr(ev + (i % 64) * 8, 8), 8);
    if (e.type == t && e.code == c && e.value == v) return 1;
    printf("event %u: %d %d %d, not %d %d %d\n", i, e.type, e.code, e.value, t, c, v);
    return 0;
}

static void input(void) {
    uint8_t b[64] = {0};
    CHECK(cfg(TOUCH_SLOT, 0x10, 0, b) == 1 && b[0] == 2);
    unsigned n = cfg(TOUCH_SLOT, 0x11, 3, b);
    CHECK(n > 0x39 / 8 && (b[0x35 / 8] >> (0x35 % 8) & 1) && (b[0x36 / 8] >> (0x36 % 8) & 1));
    int32_t max;
    CHECK(cfg(TOUCH_SLOT, 0x12, 0x35, b) == 20 && (memcpy(&max, b + 4, 4), max == 32767));
    CHECK(cfg(TOUCH_SLOT, 0x12, 0, b) == 0);
    CHECK(cfg(KEY_SLOT, 0x11, 3, b) == 0 && cfg(KEY_SLOT, 0x10, 0, b) == 0);
    CHECK(cfg(KEY_SLOT, 0x11, 1, b) == 16 && (b[30 / 8] >> (30 % 8) & 1) && (b[28 / 8] >> (28 % 8) & 1));

    uint64_t q = G(0x200000), ev = G(0x210000);
    start(TOUCH_SLOT, 18, 64, q);
    post(TOUCH_SLOT, q, ev, 64);
    volatile uint16_t *us = gptr(q + 0x2800, 8);
    hv_droidvm_touch(0, 0, 100, 200), hv_droidvm_touch_frame();
    CHECK(us[1] == 6 && is(ev, 0, 3, 0x2f, 0) && is(ev, 1, 3, 0x39, 1) && is(ev, 2, 3, 0x35, 100) && is(ev, 3, 3, 0x36, 200) &&
          is(ev, 4, 1, 0x14a, 1) && is(ev, 5, 0, 0, 0));
    hv_droidvm_touch(0, 1, 100, 300), hv_droidvm_touch_frame();
    CHECK(us[1] == 9 && is(ev, 7, 3, 0x36, 300));
    hv_droidvm_touch_frame();
    CHECK(us[1] == 9); /* nothing new */
    /* the guest has given no buffers back: moves wait, and the last place and the lift arrive once it does */
    for (int i = 0; i < 100; i++) hv_droidvm_touch(0, 1, 1000 + i, 300), hv_droidvm_touch_frame();
    CHECK(us[1] <= 64);
    hv_droidvm_touch(0, 2, 0, 0), hv_droidvm_touch_frame();
    uint16_t before = us[1];
    post(TOUCH_SLOT, q, ev, before);
    CHECK(us[1] > before && is(ev, us[1] - 1u, 0, 0, 0) && is(ev, us[1] - 2u, 1, 0x14a, 0) && is(ev, us[1] - 3u, 3, 0x39, -1));

    q = G(0x220000), ev = G(0x230000);
    start(KEY_SLOT, 18, 64, q);
    post(KEY_SLOT, q, ev, 64);
    us = gptr(q + 0x2800, 8);
    hv_droidvm_key(30, 1), hv_droidvm_key(30, 0), hv_droidvm_key(500, 1);
    CHECK(us[1] == 4 && is(ev, 0, 1, 30, 1) && is(ev, 1, 0, 0, 0) && is(ev, 2, 1, 30, 0));
}

/* The paravirtual GPU: in the tree and answered only when it is there, each window its own device, its interrupts
   rung on their own doorbells. */
static uint64_t pvg_last[5];
static uint64_t pvg_seen(int device, int write, uint64_t off, uint64_t v, unsigned len) {
    pvg_last[0] = (uint64_t)device, pvg_last[1] = (uint64_t)write, pvg_last[2] = off, pvg_last[3] = v, pvg_last[4] = len;
    return 0x1234;
}
static int tree_has(const uint8_t *t, size_t n, const char *s) { return memmem(t, n, s, strlen(s) + 1) != NULL; }
static void pvg(void) {
    static uint8_t tree[DTB_MAX];
    size_t n = build_dtb(tree, sizeof tree, 1 << 20, 1ull << 30, 0);
    CHECK(n && !tree_has(tree, n, "paravirtualizedgraphics,gpu") && !tree_has(tree, n, "bell-14") && !spi_wanted(PVG_SPI0));
    CHECK(mmio(PVG_PA + 0x1008, 0, 0, 4) == 0);
    pvg_mmio = pvg_seen;
    n = build_dtb(tree, sizeof tree, 1 << 20, 1ull << 30, 0);
    CHECK(n && tree_has(tree, n, "gfx@30200000") && tree_has(tree, n, "paravirtualizedgraphics,gpu"));
    CHECK(tree_has(tree, n, "iosurface-mapper@30210000") && tree_has(tree, n, "paravirtualizedgraphics,iosurface"));
    CHECK(tree_has(tree, n, "bell-14") && tree_has(tree, n, "bell-15"));
    for (int s = 0; s < NSPI; s++) CHECK(s != PVG_SPI0 || !spi_level(s));
    CHECK(mmio(PVG_PA + 0x1008, 0, 0, 4) == 0x1234 && pvg_last[0] == 0 && !pvg_last[1] && pvg_last[2] == 0x1008 && pvg_last[4] == 4);
    mmio(PVG_PA + PVG_SIZE + 0x1030, 7, 1, 8);
    CHECK(pvg_last[0] == 1 && pvg_last[1] == 1 && pvg_last[2] == 0x1030 && pvg_last[3] == 7 && pvg_last[4] == 8);
    int bell[2] = {eventfd(0, EFD_NONBLOCK), eventfd(0, EFD_NONBLOCK)};
    irq_fd[PVG_SPI0] = bell[0], irq_fd[PVG_SPI0 + 1] = bell[1];
    uint64_t rung = 0;
    pvg_raise(1);
    CHECK(read(bell[1], &rung, 8) == 8 && rung == 1 && read(bell[0], &rung, 8) < 0);
    pvg_raise(0);
    CHECK(read(bell[0], &rung, 8) == 8);
    irq_fd[PVG_SPI0] = irq_fd[PVG_SPI0 + 1] = -1, pvg_mmio = NULL;
}

static void offer(uint32_t len) { /* a frame from the network */
    for (uint32_t i = 0; i < len; i++) nat_wait[nat_tail % 4][i] = (uint8_t)(i + nat_tail);
    nat_len[nat_tail++ % 4] = len;
    nat_wake();
}
static void net(void) { /* as DroidVMVirtioNet.c drives it: one 2 KB buffer a frame, 12 bytes of header before it */
    uint64_t q = G(0x300000), rx = G(0x310000), tx = G(0x320000);
    CHECK(rd(NET_SLOT, 8) == 1 && (rd(NET_SLOT, 0x10) & 1u << 5));
    start(NET_SLOT, 1, 4, q);
    const uint8_t mac[6] = {2, 0, 0, 0xaa, 0xbb, 1};
    for (unsigned i = 0; i < 6; i++) CHECK((uint8_t)mmio(W(NET_SLOT) + 0x100 + i, 0, 0, 1) == mac[i]);
    volatile uint16_t *av = gptr(q + 0x2000, 64), *us = gptr(q + 0x2800, 64);
    offer(60); /* no buffer yet: it waits */
    CHECK(us[1] == 0 && nat_head == 0);
    desc(q, 0, rx, 2048, 2, 0), desc(q, 1, rx + 2048, 2048, 2, 0), desc(q, 2, rx + 4096, 100, 2, 0);
    av[2] = 0, av[3] = 1, av[4] = 2;
    __atomic_store_n(&av[1], 2, __ATOMIC_SEQ_CST);
    wr(NET_SLOT, 0x50, 0);
    uint32_t e[2];
    memcpy(e, (void *)(us + 2), 8);
    uint8_t *b = gptr(rx, 8192);
    CHECK(us[1] == 1 && e[0] == 0 && e[1] == 72 && b[10] == 1 && b[0] == 0 && b[12] == 0 && b[71] == 59 && nat_head == 1);
    offer(1514);
    memcpy(e, (void *)(us + 6), 8);
    CHECK(us[1] == 2 && e[0] == 1 && e[1] == 1526 && b[2048 + 12] == 1 && b[2048 + 1525] == (uint8_t)1514 && (rd(NET_SLOT, 0x60) & 1));
    __atomic_store_n(&av[1], 3, __ATOMIC_SEQ_CST);
    offer(200); /* bigger than the buffer: dropped, the buffer returned empty */
    memcpy(e, (void *)(us + 10), 8);
    CHECK(us[1] == 3 && e[1] == 0 && nat_head == 3);

    uint64_t t = q + 0x4000;
    uint8_t *f = gptr(tx, 2048);
    for (int i = 0; i < 100; i++) f[12 + i] = (uint8_t)(200 - i);
    desc(t, 0, tx, 112, 0, 0), desc(t, 1, 0x1000, 112, 0, 0), desc(t, 2, tx, 20, 0, 0);
    av = gptr(t + 0x2000, 64), us = gptr(t + 0x2800, 64);
    av[2] = 0, av[3] = 1, av[4] = 2;
    __atomic_store_n(&av[1], 1, __ATOMIC_SEQ_CST);
    wr(NET_SLOT, 0x50, 1);
    CHECK(us[1] == 1 && nat_sent_n == 1 && nat_sent_len == 100 && nat_sent[0] == 200 && nat_sent[99] == 101);
    __atomic_store_n(&av[1], 3, __ATOMIC_SEQ_CST); /* outside its memory; shorter than a frame */
    wr(NET_SLOT, 0x50, 1);
    CHECK(us[1] == 3 && nat_sent_n == 1);
}

/* The VM's tree: size-max in one cell (what the tablet's resource manager starts), and room for the whole window. */
static const uint8_t *tree_prop(const uint8_t *t, const char *want, uint32_t *len) {
#define BE(p) ((uint32_t)(p)[0] << 24 | (p)[1] << 16 | (p)[2] << 8 | (p)[3])
    const uint8_t *p = t + BE(t + 8), *str = t + BE(t + 12);
    for (;;) {
        uint32_t k = BE(p);
        p += 4;
        if (k == 1) p += (strlen((const char *)p) + 4) & ~3ul;
        else if (k == 3) {
            *len = BE(p);
            if (!strcmp((const char *)str + BE(p + 4), want)) return p + 8;
            p += 8 + ((*len + 3) & ~3u);
        } else if (k == 9) return NULL;
    }
}
static void tree(void) {
    static uint8_t t[1 << 20];
    uint32_t l = 0;
    for (uint64_t gb = 1; gb <= 6; gb++) {
        uint64_t ram = ram_fit(gb << 30);
        CHECK(!(ram & (TWO_MB - 1)) && ram <= ONE_CELL_MAX && (gb > 3 || ram == gb << 30) && ram > (gb > 3 ? 4080ull << 20 : 0));
        CHECK(build_dtb(t, sizeof t, 1 << 20, ram, 0) > 0);
        const uint8_t *v = tree_prop(t, "size-max", &l);
        CHECK(v && l == 4 && BE(v) == ram);
    }
    /* A child of /reserved-memory with no memory behind it is refused at the start; the devices are left out of a bare tree. */
    size_t n = build_dtb(t, sizeof t, 1 << 20, 3ull << 30, 0), m = build_dtb(t + (512 << 10), 512 << 10, 1 << 20, 3ull << 30, 1);
    CHECK(!tree_has(t, n, "reserved-memory") && tree_has(t, n, "rtc@2000") && tree_has(t, n, "config"));
    CHECK(m && m < n && !tree_has(t + (512 << 10), m, "rtc@2000") && !tree_has(t + (512 << 10), m, "virtio,mmio") && tree_has(t + (512 << 10), m, "rm-rpc"));
}

/* henge-reserve, played by a thread: its memory is what the machine gets, cleared; without it, -1. */
static void *reserver(void *arg) {
    int s = *(int *)arg, c = accept(s, NULL, NULL), fd = (int)syscall(SYS_memfd_create, "r", 1u);
    char cmd[8] = {0};
    CHECK(read(c, cmd, 7) == 4 && !strcmp(cmd, "get\n") && ftruncate(fd, 8 << 20) == 0 && pwrite(fd, "old", 3, 4096) == 3);
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } ctl = {{0}};
    struct iovec io = {.iov_base = "ok 8388608 8\n", .iov_len = 13};
    struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl.b, .msg_controllen = sizeof ctl.b};
    ctl.h.cmsg_level = SOL_SOCKET, ctl.h.cmsg_type = SCM_RIGHTS, ctl.h.cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(&ctl.h), &fd, sizeof fd);
    CHECK(sendmsg(c, &m, 0) == 13);
    close(c), close(fd);
    return NULL;
}
static void reserve(void) {
    uint64_t have = 0;
    CHECK(reserve_get(&have) == -1);
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    memcpy(a.sun_path + 1, "henge-gunyah-ram", 16);
    int s = socket(AF_UNIX, SOCK_STREAM, 0), keep = -1;
    CHECK(bind(s, (struct sockaddr *)&a, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + 17)) == 0 && listen(s, 1) == 0);
    pthread_t t;
    pthread_create(&t, NULL, reserver, &s);
    int fd = reserve_get(&have);
    pthread_join(t, NULL);
    CHECK(fd >= 0 && have == 8 << 20);
    uint8_t *p = map_ram(4 << 20, fd, &keep);
    CHECK(p && keep == fd && !((uintptr_t)p & (TWO_MB - 1)) && !p[4096] && !p[4097]);
    close(s);
}

/* RAM in 4 KB pages is refused before any of it is shared (this process's own memory: no 2 MB page seen without root). */
static void small_pages(void) {
    static uint8_t kind[64];
    uint8_t *was = win;
    uint64_t was_size = win_size;
    win_size = 64 << 20;
    win = mmap(NULL, win_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    setenv("HV_GUNYAH_MAX_SMALL_MB", "48", 1);
    CHECK(ram_ready(kind, 32) == -1);
    setenv("HV_GUNYAH_MAX_SMALL_MB", "64", 1);
    CHECK(ram_ready(kind, 32) == 0);
    munmap(win, win_size);
    win = was, win_size = was_size;
}

/* A disk request in scattered pieces, straight to and from the guest's memory, and the boot disk's settings laid over. */
static uint8_t disk(int in, uint64_t sector, const uint32_t *part, int parts) {
    static uint16_t idx;
    const uint64_t q = G(0x200000);
    if (!vdev[0].q[0].ready) {
        wr(0, 0x38, 16), wr(0, 0x80, (uint32_t)q), wr(0, 0x90, (uint32_t)(q + 0x1000)), wr(0, 0xa0, (uint32_t)(q + 0x1800));
        wr(0, 0x44, 1), wr(0, 0x70, 7);
        idx = 0;
    }
    struct { uint32_t type, reserved; uint64_t sector; } h = {in ? 0 : 1, 0, sector};
    memcpy(gptr(G(0x210000), 16), &h, 16);
    desc(q, 0, G(0x210000), 16, 1, 1);
    uint64_t at = 0x220000;
    for (int i = 0; i < parts; i++, at += 0x10000) desc(q, (uint16_t)(i + 1), G(at), part[i], in ? 3 : 1, (uint16_t)(i + 2));
    *(uint8_t *)gptr(G(0x211000), 1) = 0xff;
    desc(q, (uint16_t)(parts + 1), G(0x211000), 1, 2, 0);
    uint16_t *av = gptr(q + 0x1000, 64), *us = gptr(q + 0x1800, 8);
    av[2 + idx % 16] = 0, av[1] = ++idx;
    wr(0, 0x50, 0);
    CHECK(us[1] == idx && rd(0, 0x60) == 1);
    wr(0, 0x64, 1);
    CHECK(rd(0, 0x60) == 0);
    return *(uint8_t *)gptr(G(0x211000), 1);
}
static void disks(void) {
    static const char toml[] = "version = 1\n[boot]\ntimeout = 3\n[[entry]]\nid = \"xnu\"\nargs = \"debug=1 -v\"\n[[entry]]\nid = \"reset\"\n"
                               "title = \"Restart\"\ntype = \"action\"\n[[entry]]\nid = \"shutdown\"\n";
    static const char want[] = "version = 1\n[boot]\ntimeout = 1\n[[entry]]\nid = \"xnu\"\nargs = \"memorystatus_pressure_threshold_mb=459 slto_us=30000000 debug=1 -v\"\n"
                               "[[entry]]\nid = \"shutdown\"\n";
    char dir[] = "/tmp/hengeXXXXXX", path[64];
    CHECK(mkdtemp(dir) != NULL);
    snprintf(path, sizeof path, "%s/d", dir);
    int fd = open(path, O_RDWR | O_CREAT, 0600);
    static uint8_t img[64 * 512];
    for (size_t i = 0; i < sizeof img; i++) img[i] = (uint8_t)(i * 7 + i / 512);
    memset(img + 5120, 0, 4096), memcpy(img + 5120, toml, sizeof toml - 1);
    CHECK(pwrite(fd, img, sizeof img, 0) == (ssize_t)sizeof img);
    close(fd);
    CHECK(blk_open(&vdev[0], 0, dir, "d", 0) == 0);
    CHECK(disk(1, 3, (uint32_t[3]){512, 1024, 512}, 3) == 0);
    CHECK(!memcmp(gptr(G(0x220000), 512), img + 1536, 512) && !memcmp(gptr(G(0x230000), 1024), img + 2048, 1024) &&
          !memcmp(gptr(G(0x240000), 512), img + 3072, 512));
    CHECK(disk(1, 63, (uint32_t[1]){1024}, 1) == 0); /* past the end: zeros */
    CHECK(!memcmp(gptr(G(0x220000), 512), img + 63 * 512, 512) && *(uint8_t *)gptr(G(0x220200), 1) == 0);
    conf_read(&vdev[0], 3066ull << 20);
    CHECK(disk(1, 9, (uint32_t[2]){700, 2884}, 2) == 0); /* from before the settings to after them, cut inside */
    uint8_t *got = malloc(3584);
    memcpy(got, gptr(G(0x220000), 700), 700), memcpy(got + 700, gptr(G(0x230000), 2884), 2884);
    memcpy(img + 5120, want, sizeof want - 1);
    memset(img + 5120 + sizeof want - 1, '\n', sizeof toml - sizeof want);
    CHECK(!memcmp(got, img + 9 * 512, 3584));
    memset(gptr(G(0x220000), 1024), 0x5a, 1024);
    CHECK(disk(0, 20, (uint32_t[1]){1024}, 1) == 0);
    fd = open(path, O_RDONLY);
    CHECK(pread(fd, got, 1536, 20 * 512) == 1536 && got[0] == 0x5a && got[1023] == 0x5a && got[1024] == img[22 * 512]);
    close(fd), free(got), unlink(path), rmdir(dir);
    conf_len = 0;
}

/* The part of the reserve past the iPad's RAM: given back, then whole again. */
static void tail(void) {
    int fd = (int)syscall(SYS_memfd_create, "t", 3u);
    CHECK(ftruncate(fd, 8 << 20) == 0);
    uint8_t *p = mmap(NULL, 8 << 20, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    memset(p, 1, 8 << 20);
    struct stat st;
    fcntl(fd, 1033, 2 | 4);
    tail_give(fd, 4 << 20, 8 << 20);
    fstat(fd, &st);
    CHECK(st.st_blocks * 512 == 4 << 20 && st.st_size == 8 << 20 && p[0] == 1 && p[(4 << 20) - 1] == 1);
    tail_take();
    CHECK(tail_fd < 0);
    munmap(p, 8 << 20), close(fd);
}

int main(void) {
    for (int i = 0; i < NSPI; i++) irq_fd[i] = -1;
    win_size = 16u << 20;
    win = calloc(1, win_size);
    CHECK(gpu_open() == 0);
    input_open();
    CHECK(net_open() == 0);
    gpu();
    /* the firmware's driver leaves a queue's size unsaid: it has the largest */
    wr(GPU_SLOT, 0x70, 0), wr(GPU_SLOT, 0x30, 0), wr(GPU_SLOT, 0x38, 0), wr(GPU_SLOT, 0x44, 1);
    CHECK(vdev[GPU_SLOT].q[0].num == GPU_QMAX);
    wr(GPU_SLOT, 0x70, 0);
    input();
    pvg();
    tree();
    reserve();
    small_pages();
    net();
    disks();
    tail();
    printf(bad ? "test_droidvm: %d failed\n" : "test_droidvm: ok\n", bad);
    return bad != 0;
}
