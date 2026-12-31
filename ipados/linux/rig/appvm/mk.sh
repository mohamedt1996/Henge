#!/bin/bash
# droidvm.c as a library for the emulator: its devices, tree and disks, without Gunyah
cd /home/user/qrig/dv; H=/home/user/Henge
python3 - <<'P'
import re
s=open('/home/user/Henge/host/droidvm.c').read()
s=re.sub(r'static void clean\(uint8_t \*p, uint64_t len\) \{.*?\n\}\n','static void clean(uint8_t *p, uint64_t len) { (void)p; (void)len; }\n',s,flags=re.S)
open('droidvm_x.c','w').write(s)
P
cat > dv.c <<'C'
#include "droidvm_x.c"
#include <sys/eventfd.h>
#include <libfdt.h>
const uint8_t hv_droidvm_shim_start[1], hv_droidvm_shim_end[1], hv_droidvm_shim_params[1];
int hv_net_attach_board(int (*r)(const uint8_t *, uint32_t), void (*w)(void)) { (void)r; (void)w; return -1; }
void hv_net_send(const uint8_t *f, uint32_t l) { (void)f; (void)l; }
void hv_net_detach(void) {}
void hv_net_poll(void) {}
void hv_vm_set_this_cpu(int i) { (void)i; }
void hv_host_cpu_thread(void) {}
static void *frames(void *a);
int dv_open(const char *dir, uint8_t *ram80000000, uint64_t ram_mb, int cpus, int *fds) {
    ncpu = cpus; win_size = (ram_mb << 20) - (WINDOW_PA - RAM_BASE); boot = ram80000000; win = boot + (WINDOW_PA - RAM_BASE);
    for (int i = 0; i < NSPI; i++) irq_fd[i] = fds[i] = spi_wanted(i) ? eventfd(0, EFD_NONBLOCK) : -1;
    if (blk_open(&vdev[0], 0, dir, "os.img", 1) || blk_open(&vdev[1], 1, dir, "systemos.img", 1) ||
        blk_open(&vdev[2], 2, dir, "data-store.img", 0) || blk_open(&vdev[3], 3, dir, "droidvm-disk.img", 1)) return -1;
    conf_read(&vdev[3], ram_mb << 20);
    screen_w = 2048, screen_h = 2732;
    if (gpu_open()) return -1;
    input_open();
    pthread_t ft; pthread_create(&ft, NULL, frames, NULL);
    for (int i = KEY_SLOT + 1; i < NVIRTIO; i++) vdev[i].slot = i;
    return 0;
}
void dv_load(const char *dir) { /* the firmware, the tree (its /memory as the shim leaves it) and the jump */
    char p[600]; uint64_t n = 0;
    snprintf(p, sizeof p, "%s/edk2-gunyah.fd", dir);
    if (read_file(p, win, 64ull << 20, &n)) abort();
    size_t t = build_dtb(boot + DTB_OFF, DTB_MAX, n, win_size + (WINDOW_PA - RAM_BASE), 0);
    const char *shim = getenv("DV_SHIM");
    if (shim) { /* the app's own boot shim, with what the resource manager adds to the tree; an EL2 stub answers it */
        uint64_t m = 0; void *f = boot + DTB_OFF;
        if (read_file(shim, boot, 1 << 20, &m)) abort();
        uint64_t pr[3] = {HANDOFF_PA, RAM_BASE + DTB_OFF, WINDOW_PA};
        memcpy(boot + strtoul(getenv("DV_PARAMS"), 0, 16), pr, sizeof pr);
        fdt_open_into(f, f, DTB_MAX);
        int h = fdt_add_subnode(f, 0, "hypervisor");
        int d = fdt_add_subnode(f, h, "bell-x@1");
        fdt_setprop(f, d, "compatible", "qcom,gunyah-doorbell", 21); fdt_setprop(f, d, "reg", "\0\0\0\1\0\0\0\2", 8);
        h = fdt_path_offset(f, "/hypervisor");
        d = fdt_add_subnode(f, h, "qcom,resource-manager-rpc@1");
        fdt_setprop(f, d, "compatible", "qcom,resource-manager-1-0\0qcom,resource-manager\0qcom,gunyah-message-queue\0qcom,gunyah-capability", sizeof "qcom,resource-manager-1-0\0qcom,resource-manager\0qcom,gunyah-message-queue\0qcom,gunyah-capability");
        fdt_setprop(f, d, "reg", "\0\0\0\0\0\0\0\5\0\0\0\0\0\0\0\6", 16);
        fdt_pack(f);
        int k = 0;
        for (uint64_t o = 0; o < win_size; k++) { uint64_t c = win_size - o < SHARE_CHUNK ? win_size - o : SHARE_CHUNK;
            handoff[16 + 3 * k] = 100 + k; handoff[17 + 3 * k] = WINDOW_PA + o; handoff[18 + 3 * k] = c; o += c; }
        handoff[2] = k; handoff[3] = WINDOW_PA; handoff[4] = win_size; handoff[1] = 1;
        say("shim %llu bytes, %d pieces", (unsigned long long)m, k);
        return;
    }
    uint8_t want[16] = {0,0,0,0,0x80,0,0,0,0,0,0,0,0,0x40,0,0};
    uint8_t *q = memmem(boot + DTB_OFF, t, want, 16);
    if (!q) abort();
    uint32_t c[4] = {0, WINDOW_PA, win_size >> 32, win_size};
    for (int i = 0; i < 4; i++) { uint32_t b = __builtin_bswap32(c[i]); memcpy(q + 4 * i, &b, 4); }
    uint32_t code[] = {0xd2a80400 | 0, 0xaa1f03e1, 0xaa1f03e2, 0xaa1f03e3, 0xd2a80c05, 0xd61f00a0};
    code[0] = 0xd2a00000 | (0x8020 << 5); code[4] = 0xd2a00005 | (0x8060 << 5);
    memcpy(boot, code, sizeof code);
    say("firmware %llu bytes, tree %zu bytes", (unsigned long long)n, t);
}
static void *frames(void *a) { /* the app's picture of the screen, as its viewer gets it, every 10 s */
    uint8_t *b = NULL; size_t c = 0; uint32_t w, h; uint64_t g = 0; (void)a;
    for (;; sleep(10)) if (hv_droidvm_frame(&b, &c, &w, &h, &g) == 1) {
        FILE *f = fopen("/home/user/qrig/f.tmp", "wb"); fprintf(f, "%u %u\n", w, h); fwrite(b, 4, (size_t)w * h, f); fclose(f); rename("/home/user/qrig/f.tmp", "/home/user/qrig/f.raw");
    }
    return NULL;
}
uint64_t dv_mmio(uint64_t pa, uint64_t v, int wr, unsigned len) { return mmio(pa, v, wr, len); }
uint32_t dv_isr(int spi) { return spi >= VIRTIO_SPI0 && spi < VIRTIO_SPI0 + NVIRTIO ? vdev[spi - VIRTIO_SPI0].isr : 0; }
int dv_spi(uint64_t pa) { return pa >= VIRTIO_BASE && pa < VIRTIO_BASE + NVIRTIO * VIRTIO_STRIDE ? VIRTIO_SPI0 + (int)((pa - VIRTIO_BASE) / VIRTIO_STRIDE) : -1; }
C
gcc -O2 -w -D_GNU_SOURCE -I$H/host -I/home/user/Henge/core -I/home/user/Henge/devices -I$H/vmm -I$H/devices -c dv.c -o dv.o
