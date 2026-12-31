/* The iPadOS machine on Gunyah (see droidvm.h and docs/IPADOS.md). Linux/Android only.

   Henge plays crosvm's part for DroidVM's iPadOS board (UniXNU-droidvm): the payload that board builds boots in DroidVM's
   VM, so this VM is laid out as that one is, address for address, as package/crosvm-gunyah.dtb records it. What the
   payload's DarwinBoot does not take from the device tree at boot (it builds the device part of the Apple device tree
   from this tree's virtio-mmio windows, by the device ID each one reports), it takes as DroidVM's crosvm has it.

   Memory, as DroidVM's pseudo-unprotected VMs have it (crosvm aarch64/src/lib.rs, hypervisor/src/gunyah):
     0x80000000  4 MB, lent before the start: the boot shim (droidvm_shim.S) at its base, the device tree at +2 MB
     0x80400000  2 MB, crosvm's hand-over page; nothing in this VM, nor in its tree (see build_dtb and HANDOFF_PA)
     0x80600000  the window, the guest's RAM: the UEFI firmware written at its base, shared after the start through
                 DroidVM's /dev/gunyah_share in pieces the shim accepts, then given to the firmware as /memory
   Devices (all below 1 GB, the resource manager's MMIO range): GICv3 and the timer are Gunyah's; the four 16550 COM
   ports, the PL011 (the console), the PL031 clock and ten virtio-mmio windows are answered here from MMIO exits.
   Interrupts reach the guest through one Gunyah doorbell per SPI (an irqfd each), as in Henge's Mac path.

   Here: the disks (virtio-blk), the serial console to the log, the screen (virtio-gpu's 2D commands, which iPadOS draws on
   the CPU for), a touch screen and a keyboard (virtio-input), the network (virtio-net on the Mac's NAT, net_slirp.c), all
   on virtio-mmio. Not yet: sound, and the GPU's native context. */
#include "droidvm.h"
#include "net_slirp.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

/* Android common kernel include/uapi/linux/gunyah.h (android14-6.1), as host/gunyah.c has them. */
#define GH_IOCTL_TYPE 'G'
#define GH_CREATE_VM _IO(GH_IOCTL_TYPE, 0x0)
struct gh_userspace_memory_region { uint32_t label, flags; uint64_t guest_phys_addr, memory_size, userspace_addr; };
struct gh_vm_dtb_config { uint64_t guest_phys_addr, size; };
#define GH_VM_SET_DTB_CONFIG _IOW(GH_IOCTL_TYPE, 0x2, struct gh_vm_dtb_config)
#define GH_VM_START _IO(GH_IOCTL_TYPE, 0x3)
struct gh_fn_desc { uint32_t type, arg_size; uint64_t arg; };
#define GH_VM_ADD_FUNCTION _IOW(GH_IOCTL_TYPE, 0x4, struct gh_fn_desc)
#define GH_VCPU_RUN _IO(GH_IOCTL_TYPE, 0x5)
#define GH_VCPU_MMAP_SIZE _IO(GH_IOCTL_TYPE, 0x6)
#define GH_VM_ANDROID_LEND_USER_MEM _IOW('A', 0x11, struct gh_userspace_memory_region)
#define GH_FN_VCPU 1
#define GH_FN_IRQFD 2
struct gh_fn_irqfd_arg { uint32_t fd, label, flags, padding; };
#define GH_IRQFD_FLAGS_LEVEL 1u
#define GH_MEM_R 1u
#define GH_MEM_W 2u
#define GH_MEM_X 4u
enum { GH_VCPU_EXIT_UNKNOWN, GH_VCPU_EXIT_MMIO, GH_VCPU_EXIT_STATUS };
struct gh_vcpu_run {
    uint8_t immediate_exit, padding[7];
    uint32_t exit_reason;
    union {
        struct { uint64_t phys_addr; uint8_t data[8]; uint32_t len; uint8_t is_write, resume_action; } mmio;
        struct { uint32_t status; uint16_t type, pad; uint32_t reason_size; uint8_t reason[8]; } status;
    };
};
/* DroidVM's gunyah_host_share module (Droid-VM/gunyah_host_mod, GKI6.1/uapi_gunyah_share.h, GPL-2.0). */
struct ghsm_share_blob { int32_t vm_fd; uint32_t label, flags, mem_handle; uint64_t guest_phys_addr, memory_size, userspace_addr; };
#define GHSM_SHARE_BLOB _IOWR(0x47, 0x14, struct ghsm_share_blob)

#define RAM_BASE 0x80000000ull
#define BOOT_SIZE 0x400000ull      /* the shim, then the tree (crosvm's AARCH64_SHIM_BOOT_REGION_SIZE) */
#define DTB_OFF 0x200000ull
#define DTB_MAX 0x100000ull        /* as the Mac's VM and the probe have it */
#define WINDOW_PA 0x80600000ull    /* where the firmware runs (the tree's /config kernel-address) */
/* The shim's hand-over page here: an MMIO page (every load exits to this file), below 1 GB where the resource manager
   sends faults to the host. Unused in DroidVM's layout (between the virtio windows and the redistributors). */
#define HANDOFF_PA 0x0b000000ull
#define HANDOFF_SIZE 0x5000ull
#define GIC_DIST 0x3fff0000ull
#define VIRTIO_BASE 0x0a000000ull
#define VIRTIO_STRIDE 0x1000ull
#define VIRTIO_SIZE 0x200ull
#define NVIRTIO 10
#define VIRTIO_SPI0 7              /* window i interrupts on SPI 7 + i, level */
#define PL011_PA 0x6000ull
#define PL011_SPI 0x11
#define PL031_PA 0x2000ull
#define PL031_SPI 1
#define NSPI 32
/* The paravirtual GPU (cfg->gpu_create): the windows where Apple's own virtual iPhone has them, on free SPIs. */
#define PVG_PA 0x30200000ull       /* the GPU's registers, then the IOSurface mapper's */
#define PVG_SIZE 0x10000ull
#define PVG_SPI0 20
#define SHARE_CHUNK (256ull << 20)  /* a piece of 2 MB pages (host/gunyah.c's sizes, proven on the tablet) */
#define SMALL_CHUNK (8ull << 20)    /* a piece of 4 KB pages */
#define MAX_PIECES 600
#define MAX_CPUS 8

extern const uint8_t hv_droidvm_shim_start[], hv_droidvm_shim_end[], hv_droidvm_shim_params[];

static int vm_fd = -1, ncpu;
static int vcpu_fd[MAX_CPUS];
static struct gh_vcpu_run *run[MAX_CPUS];
static pthread_t vcpu_tid[MAX_CPUS];
static volatile int vcpu_alive[MAX_CPUS];
static pthread_mutex_t kill_mu = PTHREAD_MUTEX_INITIALIZER;
static volatile int stop_req, end_reason;
static int irq_fd[NSPI];
static uint64_t (*pvg_mmio)(int device, int write, uint64_t off, uint64_t v, unsigned len); /* set: the VM has the GPU */
static uint8_t *boot, *win;
static uint64_t win_size;
static uint64_t handoff[HANDOFF_SIZE / 8];
static pthread_mutex_t dev_mu = PTHREAD_MUTEX_INITIALIZER;
void hv_vm_set_this_cpu(int i);  /* host/vm.c */
void hv_host_cpu_thread(void);   /* android/runner.c: this thread onto the tablet's fast cores */

static void say(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fputs("ipados: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

/* ---- guest memory ---- */

static void *gptr(uint64_t gpa, uint64_t len) {
    if (gpa >= WINDOW_PA && len <= win_size && gpa - WINDOW_PA <= win_size - len) return win + (gpa - WINDOW_PA);
    if (gpa >= RAM_BASE && len <= BOOT_SIZE && gpa - RAM_BASE <= BOOT_SIZE - len) return boot + (gpa - RAM_BASE);
    return NULL;
}

/* ---- interrupts: one doorbell per SPI, rung once per assertion (the shim makes each clear itself on delivery) ---- */

static void raise_spi(int spi) {
    if (spi < 0 || spi >= NSPI || irq_fd[spi] < 0) return;
    uint64_t one = 1;
    if (write(irq_fd[spi], &one, 8) < 0 && errno != EAGAIN) say("ringing the doorbell of SPI %d: %s", spi, strerror(errno));
}

static void pvg_raise(int device) { raise_spi(PVG_SPI0 + (device & 1)); }

/* ---- the serial ports: lines to the log ---- */

typedef struct { char line[512]; size_t n; const char *name; } Console;
static Console con_pl011 = {.name = "console"}, con_com[4] = {{.name = "com1"}, {.name = "com2"}, {.name = "com3"}, {.name = "com4"}};
static void con_put(Console *c, char ch) {
    if (ch == '\r') return;
    if (ch == '\n' || c->n == sizeof c->line - 1) {
        c->line[c->n] = 0;
        fprintf(stderr, "ipados %s| %s\n", c->name, c->line);
        c->n = 0;
        if (ch == '\n') return;
    }
    c->line[c->n++] = ch;
}

static uint32_t pl011_reg[0x1000 / 4];
static uint64_t pl011_rw(uint64_t off, uint64_t v, int wr) {
    static const uint8_t id[8] = {0x11, 0x10, 0x14, 0x00, 0x0d, 0xf0, 0x05, 0xb1};
    if (wr) {
        if (off == 0) con_put(&con_pl011, (char)v);
        else if (off < 0x1000) pl011_reg[off / 4] = (uint32_t)v;
        return 0;
    }
    if (off == 0x18) return 0x90;                     /* FR: transmit empty, receive empty */
    if (off >= 0xfe0 && off < 0x1000) return id[(off - 0xfe0) / 4];
    if (off == 0x3c || off == 0x40) return 0;          /* RIS, MIS: nothing pending */
    return off < 0x1000 ? pl011_reg[off / 4] : 0;
}

static uint8_t com_lcr[4], com_scr[4];
static uint64_t com_rw(int port, uint64_t off, uint64_t v, int wr) {
    if (wr) {
        if (off == 0 && !(com_lcr[port] & 0x80)) con_put(&con_com[port], (char)v);
        else if (off == 3) com_lcr[port] = (uint8_t)v;
        else if (off == 7) com_scr[port] = (uint8_t)v;
        return 0;
    }
    switch (off) {
    case 2: return 0x01;            /* IIR: no interrupt */
    case 3: return com_lcr[port];
    case 5: return 0x60;            /* LSR: transmitter empty */
    case 6: return 0xb0;            /* MSR: CTS, DSR, DCD */
    case 7: return com_scr[port];
    default: return 0;
    }
}

static int64_t rtc_offset;
static uint64_t pl031_rw(uint64_t off, uint64_t v, int wr) {
    static const uint8_t id[8] = {0x31, 0x10, 0x04, 0x00, 0x0d, 0xf0, 0x05, 0xb1};
    int64_t now = (int64_t)time(NULL);
    if (wr) {
        if (off == 0x08) rtc_offset = (int64_t)(uint32_t)v - now; /* LR: the guest sets the clock */
        return 0;
    }
    if (off == 0x00) return (uint32_t)(now + rtc_offset);    /* DR */
    if (off == 0x0c) return 1;                                /* CR: started */
    if (off >= 0xfe0 && off < 0x1000) return id[(off - 0xfe0) / 4];
    return 0;
}

/* ---- virtio-mmio (version 2) and virtio-blk ---- */

#define QMAX 256
typedef struct {
    uint32_t num, ready;
    uint64_t desc, avail, used;
    uint16_t last_avail;
} Vq;
typedef struct {
    int slot, device_id, readonly, fd;
    const char *name;
    uint64_t features, driver_features, sectors;
    uint32_t dfsel, gfsel, qsel, status, isr, gen;
    uint32_t qmax;
    Vq q[2];
    uint8_t config[64];
} Vdev;
static Vdev vdev[NVIRTIO];

#define VIRTIO_F_VERSION_1 (1ull << 32)
#define BLK_F_SEG_MAX (1ull << 2)
#define BLK_F_RO (1ull << 5)
#define BLK_F_FLUSH (1ull << 9)

typedef struct { uint64_t addr; uint32_t len; int write; } Seg;

/* The chain at head as host segments; the count, or -1 if it is broken. */
static int chain(Vdev *d, Vq *q, uint16_t head, Seg *seg, int max) {
    int n = 0;
    uint16_t i = head;
    for (int steps = 0; steps < (int)q->num; steps++) {
        if (i >= q->num || n == max) return -1;
        uint8_t *de = gptr(q->desc + 16ull * i, 16);
        if (!de) return -1;
        uint64_t addr;
        uint32_t len;
        uint16_t flags, next;
        memcpy(&addr, de, 8);
        memcpy(&len, de + 8, 4);
        memcpy(&flags, de + 12, 2);
        memcpy(&next, de + 14, 2);
        seg[n++] = (Seg){addr, len, (flags & 2) != 0};
        if (!(flags & 1)) return n;
        i = next;
    }
    (void)d;
    return -1;
}

/* Copy between the chain's readable (wr 0) or writable (wr 1) bytes, from byte `off` of them, and buf. */
static uint32_t chain_copy(Seg *seg, int n, int wr, uint64_t off, void *buf, uint64_t len) {
    uint64_t done = 0;
    for (int i = 0; i < n && done < len; i++) {
        if (seg[i].write != wr) continue;
        if (off >= seg[i].len) { off -= seg[i].len; continue; }
        uint64_t take = seg[i].len - off;
        if (take > len - done) take = len - done;
        uint8_t *p = gptr(seg[i].addr + off, take);
        if (!p) break;
        if (wr) memcpy(p, (uint8_t *)buf + done, take);
        else memcpy((uint8_t *)buf + done, p, take);
        done += take;
        off = 0;
    }
    return (uint32_t)done;
}
static uint64_t chain_bytes(Seg *seg, int n, int wr) {
    uint64_t t = 0;
    for (int i = 0; i < n; i++)
        if (seg[i].write == wr) t += seg[i].len;
    return t;
}

/* The boot disk's settings file (EFI/UniXNU/unixnu.toml) as this run wants it, over the file's own bytes: conf_read. */
static uint8_t conf_new[4096];
static uint64_t conf_at, conf_len; /* 0: as it is */
static int conf_dev = -1;

/* The file's or the disk's bytes between the disk and the chain's segments, with no copy between: `at` on the disk. */
static uint8_t blk_io(Vdev *d, Seg *seg, int n, int in, uint64_t skip, uint64_t at) {
    for (int i = 0; i < n; i++) {
        if (seg[i].write != in) continue;
        uint64_t len = seg[i].len, o = skip < len ? skip : len;
        skip -= o;
        if (in && i == n - 1) len--; /* the status byte ends the chain */
        while (o < len) {
            uint8_t *p = gptr(seg[i].addr + o, len - o);
            if (!p) return 1;
            ssize_t r = in ? pread(d->fd, p, len - o, (off_t)at) : pwrite(d->fd, p, len - o, (off_t)at);
            if (r < 0 && errno == EINTR) continue;
            if (r < 0 || (!in && r == 0)) return 1;
            if (r == 0) { memset(p, 0, len - o); r = (ssize_t)(len - o); } /* past the file's end */
            if (in && conf_len && d->slot == conf_dev && at < conf_at + conf_len && at + (uint64_t)r > conf_at)
                for (uint64_t k = at > conf_at ? at : conf_at; k < conf_at + conf_len && k < at + (uint64_t)r; k++) p[k - at] = conf_new[k - conf_at];
            o += (uint64_t)r, at += (uint64_t)r;
        }
    }
    return 0;
}

static uint32_t blk_request(Vdev *d, Seg *seg, int n) {
    struct { uint32_t type, reserved; uint64_t sector; } h;
    uint64_t wbytes = chain_bytes(seg, n, 1);
    if (wbytes < 1 || chain_copy(seg, n, 0, 0, &h, sizeof h) != sizeof h) return 0;
    uint8_t status = 0;
    uint64_t data_in = wbytes - 1, written = 0;
    switch (h.type) {
    case 0: /* IN */
        status = blk_io(d, seg, n, 1, 0, h.sector * 512);
        written = data_in;
        break;
    case 1: /* OUT */
        status = d->readonly ? 1 : blk_io(d, seg, n, 0, sizeof h, h.sector * 512);
        break;
    case 4: /* FLUSH */
        if (!d->readonly && fdatasync(d->fd) != 0) status = 1;
        break;
    case 8: { /* GET_ID */
        char id[20] = {0};
        snprintf(id, sizeof id, "henge-%s", d->name);
        uint64_t take = data_in < sizeof id ? data_in : sizeof id;
        chain_copy(seg, n, 1, 0, id, take);
        written = take;
        break;
    }
    default:
        status = 2; /* UNSUPP */
    }
    chain_copy(seg, n, 1, wbytes - 1, &status, 1);
    return (uint32_t)(written + 1);
}

/* A disk's doorbell, answered on the vCPU that rang it but not under the devices' lock: a read that waits for the tablet's
   storage held up every other vCPU's access to any device. A lock a disk; nothing here takes dev_mu. */
static pthread_mutex_t blk_mu[NVIRTIO] = {[0 ... NVIRTIO - 1] = PTHREAD_MUTEX_INITIALIZER};
static void vq_process(Vdev *d) {
    Vq *q = &d->q[0];
    if (!q->ready || !q->num) return;
    uint16_t *avail = gptr(q->avail, 4 + 2ull * q->num);
    uint8_t *used = gptr(q->used, 4 + 8ull * q->num);
    if (!avail || !used) return;
    int any = 0;
    for (;;) {
        uint16_t idx = __atomic_load_n(&avail[1], __ATOMIC_ACQUIRE);
        if (q->last_avail == idx) break;
        uint16_t head = __atomic_load_n(&avail[2 + q->last_avail % q->num], __ATOMIC_RELAXED);
        q->last_avail++;
        Seg seg[130];
        int n = chain(d, q, head, seg, 130);
        uint32_t len = n > 0 ? blk_request(d, seg, n) : 0;
        if (n < 0) say("%s: a broken request (head %u)", d->name, head);
        uint16_t uidx;
        memcpy(&uidx, used + 2, 2);
        uint32_t elem[2] = {head, len};
        memcpy(used + 4 + 8ull * (uidx % q->num), elem, 8);
        __atomic_store_n((uint16_t *)(used + 2), (uint16_t)(uidx + 1), __ATOMIC_RELEASE);
        any = 1;
    }
    if (any) {
        __atomic_fetch_or(&d->isr, 1, __ATOMIC_SEQ_CST);
        raise_spi(VIRTIO_SPI0 + d->slot);
    }
}

/* ---- the queues of the devices below (the disks keep vq_process) ---- */

/* The next chain the guest offered: its head, its segments in seg (*n of them, -1 for a broken one). 0 when there is none. */
static int vq_pop(Vdev *d, Vq *q, uint16_t *head, Seg *seg, int max, int *n) {
    if (!q->ready || !q->num || !(d->status & 4)) return 0;
    uint16_t *avail = gptr(q->avail, 4 + 2ull * q->num);
    if (!avail || !gptr(q->used, 4 + 8ull * q->num)) return 0;
    if (q->last_avail == __atomic_load_n(&avail[1], __ATOMIC_ACQUIRE)) return 0;
    *head = __atomic_load_n(&avail[2 + q->last_avail % q->num], __ATOMIC_RELAXED);
    q->last_avail++;
    *n = chain(d, q, *head, seg, max);
    return 1;
}
static unsigned vq_waiting(Vdev *d, Vq *q) {
    if (!q->ready || !q->num || !(d->status & 4)) return 0;
    uint16_t *avail = gptr(q->avail, 4 + 2ull * q->num);
    return avail ? (uint16_t)(__atomic_load_n(&avail[1], __ATOMIC_ACQUIRE) - q->last_avail) : 0;
}
static void vq_push(Vq *q, uint16_t head, uint32_t len) {
    uint8_t *used = gptr(q->used, 4 + 8ull * q->num);
    if (!used) return;
    uint16_t uidx;
    memcpy(&uidx, used + 2, 2);
    uint32_t elem[2] = {head, len};
    memcpy(used + 4 + 8ull * (uidx % q->num), elem, 8);
    __atomic_store_n((uint16_t *)(used + 2), (uint16_t)(uidx + 1), __ATOMIC_SEQ_CST);
}
/* The interrupt, unless the driver polls (VIRTQ_AVAIL_F_NO_INTERRUPT, as the board's GPU driver mostly does). */
static void vq_interrupt(Vdev *d, Vq *q) {
    uint16_t *avail = gptr(q->avail, 4);
    d->isr |= 1;
    if (avail && !(__atomic_load_n(&avail[0], __ATOMIC_SEQ_CST) & 1)) raise_spi(VIRTIO_SPI0 + d->slot);
}

/* ---- virtio-gpu, 2D: the screen ----
   The firmware's GOP and the board's display driver (DroidVMVirtioGpuDisplay.cpp) both speak the plain 2D commands; the board
   takes them when neither RESOURCE_BLOB nor VIRGL is offered. One thread runs the control queue, since a whole frame's copy is
   too long for a vCPU's exit. dev_mu guards the registers and rings, disp_mu the pictures; only that thread makes, fills and
   frees resources. */
#define GPU_SLOT 4
#define GPU_QMAX 512               /* the board's driver takes 512 or stops */
#define GPU_MAX_RES 64
#define GPU_MAX_BYTES (256ull << 20) /* all resources together */
typedef struct { uint64_t addr; uint32_t len, pad; } Backing;
typedef struct {
    uint32_t id, format, w, h, nback;
    uint8_t *px;
    Backing *back;
    uint64_t back_len;
} Res;
static Res res[GPU_MAX_RES];
static uint64_t res_bytes;
static pthread_mutex_t disp_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gpu_kick = PTHREAD_COND_INITIALIZER, gpu_idle = PTHREAD_COND_INITIALIZER;
static int gpu_busy, gpu_reset_req;
static uint32_t screen_w = 2048, screen_h = 2732;
static uint32_t front_id, front_x, front_y, front_w, front_h; /* scanout 0: a rectangle of a resource (front_id 0: none) */
static uint64_t front_gen;

typedef struct { uint32_t type, flags; uint64_t fence; uint32_t ctx; uint8_t ring, pad[3]; } GpuHdr;
typedef struct { uint32_t x, y, w, h; } GpuRect;

static Res *res_find(uint32_t id) {
    if (id)
        for (int i = 0; i < GPU_MAX_RES; i++)
            if (res[i].id == id) return &res[i];
    return NULL;
}
static void res_free(Res *r) {
    pthread_mutex_lock(&disp_mu);
    if (front_id == r->id) front_id = 0, front_gen++;
    free(r->px), free(r->back);
    res_bytes -= (uint64_t)r->w * r->h * 4;
    memset(r, 0, sizeof *r);
    pthread_mutex_unlock(&disp_mu);
}
/* len bytes at `off` of the resource's guest pages; *seg and *base remember the place, for the row after. */
static int back_read(const Res *r, uint64_t off, uint8_t *to, uint64_t len, uint32_t *seg, uint64_t *base) {
    if (off < *base) *seg = 0, *base = 0;
    while (len) {
        while (*seg < r->nback && off >= *base + r->back[*seg].len) *base += r->back[*seg].len, ++*seg;
        if (*seg >= r->nback) return -1;
        uint64_t in = off - *base, take = r->back[*seg].len - in;
        if (take > len) take = len;
        const uint8_t *p = gptr(r->back[*seg].addr + in, take);
        if (!p) return -1;
        memcpy(to, p, take);
        to += take, off += take, len -= take;
    }
    return 0;
}

static void edid_make(uint8_t e[128]) {
    static const uint8_t head[54] = {0, 255, 255, 255, 255, 255, 255, 0, 0x21, 0x0e, 1, 0, 0, 0, 0, 0, 1, 34, 1, 4, 0xa5, 20, 26, 120, 6};
    memset(e, 0, 128);
    memcpy(e, head, sizeof head);
    for (int i = 38; i < 54; i++) e[i] = 1; /* no standard timings */
    uint32_t hb = 80, vb = 30;
    uint64_t clk = (uint64_t)(screen_w + hb) * (screen_h + vb) * 60 / 10000;
    if (clk > 65535) clk = 65535;
    uint8_t *t = e + 54;
    t[0] = (uint8_t)clk, t[1] = (uint8_t)(clk >> 8);
    t[2] = (uint8_t)screen_w, t[3] = (uint8_t)hb, t[4] = (uint8_t)((screen_w >> 8 & 15) << 4 | hb >> 8);
    t[5] = (uint8_t)screen_h, t[6] = (uint8_t)vb, t[7] = (uint8_t)((screen_h >> 8 & 15) << 4 | vb >> 8);
    t[8] = 8, t[9] = 32, t[10] = 0x36, t[17] = 0x1e;
    for (int i = 72; i < 126; i += 18) e[i + 3] = 0x10; /* unused descriptors */
    uint8_t sum = 0;
    for (int i = 0; i < 127; i++) sum = (uint8_t)(sum + e[i]);
    e[127] = (uint8_t)-sum;
}

/* One control command: `in` (len bytes) answered in out (cap bytes, at least a header); the answer's length. */
static uint32_t gpu_command(const uint8_t *in, uint64_t len, uint8_t *out, uint32_t cap) {
    GpuHdr h, *o = (GpuHdr *)out;
    memcpy(&h, in, sizeof h);
    memset(out, 0, cap);
    uint32_t type = 0x1100, n = sizeof h; /* OK_NODATA */
    union {
        struct { uint32_t id, format, w, h; } create;
        struct { uint32_t id, count; } attach;
        struct { GpuRect r; uint32_t scanout, id; } scanout;
        struct { GpuRect r; uint32_t id, pad; } flush;
        struct { GpuRect r; uint64_t off; uint32_t id, pad; } transfer;
    } c;
    memset(&c, 0, sizeof c);
    memcpy(&c, in + sizeof h, len - sizeof h < sizeof c ? len - sizeof h : sizeof c);
    Res *r;
    switch (h.type) {
    case 0x100: { /* GET_DISPLAY_INFO: 16 scanouts, the first there */
        uint32_t m[6] = {0, 0, screen_w, screen_h, 1, 0};
        if (cap < sizeof h + 16 * sizeof m) { type = 0x1200; break; }
        memcpy(out + sizeof h, m, sizeof m);
        type = 0x1101, n = sizeof h + 16 * sizeof m;
        break;
    }
    case 0x101: { /* RESOURCE_CREATE_2D */
        uint64_t bytes = (uint64_t)c.create.w * c.create.h * 4;
        int known = (c.create.format >= 1 && c.create.format <= 4) || c.create.format == 67 || c.create.format == 68 ||
                    c.create.format == 121 || c.create.format == 134;
        if (!c.create.id || res_find(c.create.id)) { type = 0x1203; break; }
        if (!known || !c.create.w || !c.create.h || c.create.w > 16384 || c.create.h > 16384) { type = 0x1205; break; }
        r = NULL;
        for (int i = 0; i < GPU_MAX_RES && !r; i++)
            if (!res[i].id) r = &res[i];
        if (!r || res_bytes + bytes > GPU_MAX_BYTES) { type = 0x1201; break; }
        uint8_t *px = calloc(1, bytes);
        if (!px) { type = 0x1201; break; }
        pthread_mutex_lock(&disp_mu);
        *r = (Res){.id = c.create.id, .format = c.create.format, .w = c.create.w, .h = c.create.h, .px = px};
        res_bytes += bytes;
        pthread_mutex_unlock(&disp_mu);
        break;
    }
    case 0x102: /* RESOURCE_UNREF */
        if (!(r = res_find(c.attach.id))) { type = 0x1203; break; }
        res_free(r);
        break;
    case 0x106: { /* RESOURCE_ATTACH_BACKING */
        if (!(r = res_find(c.attach.id))) { type = 0x1203; break; }
        uint64_t want = (uint64_t)c.attach.count * sizeof(Backing);
        if (!c.attach.count || len < sizeof h + 8 + want) { type = 0x1205; break; }
        Backing *b = malloc(want);
        if (!b) { type = 0x1201; break; }
        memcpy(b, in + sizeof h + 8, want);
        free(r->back);
        r->back = b, r->nback = c.attach.count, r->back_len = 0;
        for (uint32_t i = 0; i < r->nback; i++) r->back_len += b[i].len;
        break;
    }
    case 0x107: /* RESOURCE_DETACH_BACKING */
        if (!(r = res_find(c.attach.id))) { type = 0x1203; break; }
        free(r->back);
        r->back = NULL, r->nback = 0, r->back_len = 0;
        break;
    case 0x103: /* SET_SCANOUT */
        if (c.scanout.scanout) { type = 0x1202; break; }
        r = res_find(c.scanout.id);
        if (c.scanout.id && !r) { type = 0x1203; break; }
        if (r && (!c.scanout.r.w || !c.scanout.r.h || (uint64_t)c.scanout.r.x + c.scanout.r.w > r->w ||
                  (uint64_t)c.scanout.r.y + c.scanout.r.h > r->h)) { type = 0x1205; break; }
        pthread_mutex_lock(&disp_mu);
        if (r && (front_w != c.scanout.r.w || front_h != c.scanout.r.h || !front_id))
            say("screen: %ux%u", c.scanout.r.w, c.scanout.r.h);
        front_id = c.scanout.id, front_x = c.scanout.r.x, front_y = c.scanout.r.y;
        front_w = c.scanout.r.w, front_h = c.scanout.r.h, front_gen++;
        pthread_mutex_unlock(&disp_mu);
        break;
    case 0x105: { /* TRANSFER_TO_HOST_2D */
        if (!(r = res_find(c.transfer.id))) { type = 0x1203; break; }
        GpuRect t = c.transfer.r;
        if ((uint64_t)t.x + t.w > r->w || (uint64_t)t.y + t.h > r->h || !r->back) { type = 0x1205; break; }
        uint32_t seg = 0;
        uint64_t base = 0, stride = (uint64_t)r->w * 4;
        pthread_mutex_lock(&disp_mu);
        if (t.x == 0 && t.w == r->w) {
            if (t.h && back_read(r, c.transfer.off, r->px + t.y * stride, stride * t.h, &seg, &base)) type = 0x1205;
        } else {
            for (uint32_t y = 0; y < t.h && type == 0x1100; y++)
                if (back_read(r, c.transfer.off + y * stride, r->px + (t.y + y) * stride + t.x * 4ull, t.w * 4ull, &seg, &base)) type = 0x1205;
        }
        pthread_mutex_unlock(&disp_mu);
        break;
    }
    case 0x104: { /* RESOURCE_FLUSH */
        static uint64_t frames;
        if (!(r = res_find(c.flush.id))) { type = 0x1203; break; }
        pthread_mutex_lock(&disp_mu);
        if (r->id == front_id) front_gen++;
        pthread_mutex_unlock(&disp_mu);
        if (++frames == 1 || frames % 1000 == 0) say("screen: %llu frames", (unsigned long long)frames);
        break;
    }
    case 0x10a: { /* GET_EDID */
        uint32_t size = 128;
        if (c.create.id) { type = 0x1202; break; }
        if (cap < sizeof h + 8 + 1024) { type = 0x1200; break; }
        memcpy(out + sizeof h, &size, 4);
        edid_make(out + sizeof h + 8);
        type = 0x1104, n = sizeof h + 8 + 1024;
        break;
    }
    default: {
        static int said;
        if (said++ < 8) say("virtio-gpu: command %#x is not offered", h.type);
        type = 0x1200;
    }
    }
    o->type = type;
    if (h.flags & 1) o->flags = h.flags & 3, o->fence = h.fence, o->ring = h.ring;
    o->ctx = h.ctx;
    return n;
}

static void gpu_forget(void) { /* a reset: every resource is gone */
    for (int i = 0; i < GPU_MAX_RES; i++)
        if (res[i].id) res_free(&res[i]);
}

static void *gpu_thread(void *arg) {
    Vdev *d = arg;
    static Seg seg[64];
    static uint8_t out[4096] __attribute__((aligned(8)));
    uint8_t *in = NULL;
    uint64_t in_cap = 0;
    pthread_mutex_lock(&dev_mu);
    for (;;) {
        uint16_t head;
        int n;
        if (gpu_reset_req) {
            gpu_forget();
            gpu_reset_req = 0;
            pthread_cond_broadcast(&gpu_idle);
        }
        if (!vq_pop(d, &d->q[0], &head, seg, 64, &n)) {
            pthread_cond_wait(&gpu_kick, &dev_mu);
            continue;
        }
        gpu_busy = 1;
        pthread_mutex_unlock(&dev_mu);
        uint32_t len = 0;
        uint64_t rd = n > 0 ? chain_bytes(seg, n, 0) : 0, wr = n > 0 ? chain_bytes(seg, n, 1) : 0;
        if (rd >= sizeof(GpuHdr) && rd <= (4u << 20) && wr >= sizeof(GpuHdr)) {
            if (rd > in_cap) {
                free(in);
                in = malloc(rd);
                in_cap = in ? rd : 0;
            }
            if (in && chain_copy(seg, n, 0, 0, in, rd) == rd) {
                len = gpu_command(in, rd, out, wr < sizeof out ? (uint32_t)wr : (uint32_t)sizeof out);
                len = chain_copy(seg, n, 1, 0, out, len);
            }
        }
        if (!len) say("virtio-gpu: a broken command (head %u)", head);
        pthread_mutex_lock(&dev_mu);
        vq_push(&d->q[0], head, len);
        vq_interrupt(d, &d->q[0]);
        gpu_busy = 0;
        pthread_cond_broadcast(&gpu_idle);
    }
    return NULL;
}

/* The cursor queue: iPadOS draws its own pointer; answered and left. */
static void gpu_cursor(Vdev *d) {
    Seg seg[8];
    uint16_t head;
    int n, any = 0;
    while (vq_pop(d, &d->q[1], &head, seg, 8, &n)) {
        GpuHdr h = {0};
        uint32_t len = 0;
        if (n > 0 && chain_copy(seg, n, 0, 0, &h, sizeof h) == sizeof h) {
            h.type = 0x1100;
            len = chain_copy(seg, n, 1, 0, &h, sizeof h);
        }
        vq_push(&d->q[1], head, len);
        any = 1;
    }
    if (any) vq_interrupt(d, &d->q[1]);
}

static int gpu_open(void) {
    Vdev *d = &vdev[GPU_SLOT];
    d->slot = GPU_SLOT, d->name = "virtio-gpu", d->device_id = 16, d->qmax = GPU_QMAX, d->fd = -1;
    d->features = VIRTIO_F_VERSION_1 | 2 /* EDID */;
    uint32_t cfg[4] = {0, 0, 1, 0}; /* events, scanouts, capsets */
    memcpy(d->config, cfg, sizeof cfg);
    pthread_t t;
    if (pthread_create(&t, NULL, gpu_thread, d)) return -1;
    pthread_detach(t);
    return 0;
}

/* The screen for a viewer: copied to *buf (grown as needed) when it is newer than *gen. 1 copied, 0 no change, -1 no screen yet. */
int hv_droidvm_frame(uint8_t **buf, size_t *cap, uint32_t *w, uint32_t *h, uint64_t *gen) {
    int rc = -1;
    pthread_mutex_lock(&disp_mu);
    Res *r = res_find(front_id);
    if (r) {
        *w = front_w, *h = front_h;
        size_t row = (size_t)front_w * 4, need = row * front_h;
        if (*gen == front_gen && *buf) rc = 0;
        else {
            if (*cap < need) {
                uint8_t *nb = realloc(*buf, need);
                if (nb) *buf = nb, *cap = need;
            }
            if (*cap >= need) {
                for (uint32_t y = 0; y < front_h; y++)
                    memcpy(*buf + y * row, r->px + ((size_t)(front_y + y) * r->w + front_x) * 4, row);
                if (r->format == 67 || r->format == 68 || r->format == 121 || r->format == 134) /* RGB order: to BGR */
                    for (size_t i = 0; i < need; i += 4) {
                        uint8_t t = (*buf)[i];
                        (*buf)[i] = (*buf)[i + 2], (*buf)[i + 2] = t;
                    }
                *gen = front_gen;
                rc = 1;
            }
        }
    }
    pthread_mutex_unlock(&disp_mu);
    return rc;
}

/* ---- virtio-input: the touch screen and a keyboard ----
   As DroidVMVirtioInput.c recognises them: a direct multi-touch screen (protocol B) and a keyboard with A and Enter. */
#define TOUCH_SLOT 5
#define KEY_SLOT 6
#define FINGERS 10
#define TOUCH_MAX 32767
enum { EV_SYN, EV_KEY, EV_ABS = 3, BTN_TOUCH = 0x14a, ABS_MT_SLOT = 0x2f, ABS_MT_X = 0x35, ABS_MT_Y = 0x36, ABS_MT_ID = 0x39 };
typedef struct { int32_t id, x, y; } Finger;               /* id -1: up */
static Finger finger_want[FINGERS], finger_sent[FINGERS]; /* where the fingers are, and where the guest was told they are */
static int32_t finger_next = 1;
static int touch_down_sent;
static struct { uint16_t code; uint8_t down; } keyq[64];
static unsigned keyq_in, keyq_out;

static void input_select(Vdev *d) {
    uint8_t sel = d->config[0], sub = d->config[1], *u = d->config + 8;
    unsigned n = 0;
    int touch = d->slot == TOUCH_SLOT;
    memset(d->config + 2, 0, sizeof d->config - 2);
#define BIT(b) (u[(b) / 8] |= (uint8_t)(1u << ((b) % 8)), n = n > (b) / 8 + 1 ? n : (b) / 8 + 1)
    if (sel == 1) n = (unsigned)snprintf((char *)u, 32, "%s", touch ? "Henge touch screen" : "Henge keyboard");
    else if (sel == 3) { uint16_t ids[4] = {6, 0x1af4, touch ? 1 : 2, 1}; memcpy(u, ids, n = sizeof ids); }
    else if (sel == 0x10 && touch) BIT(1u); /* INPUT_PROP_DIRECT */
    else if (sel == 0x11 && touch && sub == EV_KEY) BIT(BTN_TOUCH);
    else if (sel == 0x11 && touch && sub == EV_ABS) { BIT(ABS_MT_SLOT); BIT(ABS_MT_X); BIT(ABS_MT_Y); BIT(ABS_MT_ID); }
    else if (sel == 0x11 && !touch && sub == EV_KEY) for (unsigned k = 1; k < 128; k++) BIT(k);
    else if (sel == 0x12 && touch) {
        int32_t max = sub == ABS_MT_X || sub == ABS_MT_Y ? TOUCH_MAX : sub == ABS_MT_SLOT ? FINGERS - 1 : sub == ABS_MT_ID ? 65535 : 0;
        if (max) { memcpy(u + 4, &max, 4); n = 20; }
    }
#undef BIT
    d->config[2] = (uint8_t)n;
}

static void input_event(Vdev *d, uint16_t type, uint16_t code, int32_t value) {
    struct { uint16_t type, code; int32_t value; } e = {type, code, value};
    Seg seg[4];
    uint16_t head;
    int n;
    if (!vq_pop(d, &d->q[0], &head, seg, 4, &n)) return;
    vq_push(&d->q[0], head, n > 0 ? chain_copy(seg, n, 1, 0, &e, sizeof e) : 0);
}

/* What the guest has not been told yet, as far as it has buffers for it; the rest goes when it returns some. dev_mu held. */
static void touch_flush(void) {
    Vdev *d = &vdev[TOUCH_SLOT];
    int changed = 0, down = 0, need = 2;
    for (int i = 0; i < FINGERS; i++) {
        changed += memcmp(&finger_want[i], &finger_sent[i], sizeof(Finger)) != 0;
        down += finger_want[i].id >= 0;
    }
    need += 4 * changed;
    if (!changed || vq_waiting(d, &d->q[0]) < (unsigned)need) return;
    for (int i = 0; i < FINGERS; i++) {
        Finger *w = &finger_want[i], *s = &finger_sent[i];
        if (!memcmp(w, s, sizeof *w)) continue;
        input_event(d, EV_ABS, ABS_MT_SLOT, i);
        if (w->id != s->id) input_event(d, EV_ABS, ABS_MT_ID, w->id);
        if (w->id >= 0) {
            if (w->id != s->id || w->x != s->x) input_event(d, EV_ABS, ABS_MT_X, w->x);
            if (w->id != s->id || w->y != s->y) input_event(d, EV_ABS, ABS_MT_Y, w->y);
        }
        *s = *w;
    }
    if (!!down != touch_down_sent) input_event(d, EV_KEY, BTN_TOUCH, touch_down_sent = !!down);
    input_event(d, EV_SYN, 0, 0);
    vq_interrupt(d, &d->q[0]);
}
static void key_flush(void) {
    Vdev *d = &vdev[KEY_SLOT];
    int any = 0;
    while (keyq_out != keyq_in && vq_waiting(d, &d->q[0]) >= 2) {
        input_event(d, EV_KEY, keyq[keyq_out % 64].code, keyq[keyq_out % 64].down);
        input_event(d, EV_SYN, 0, 0);
        keyq_out++, any = 1;
    }
    if (any) vq_interrupt(d, &d->q[0]);
}
static void input_reset(Vdev *d) {
    if (d->slot == TOUCH_SLOT) {
        for (int i = 0; i < FINGERS; i++) finger_sent[i] = (Finger){-1, 0, 0};
        touch_down_sent = 0;
    } else keyq_out = keyq_in;
}
static void input_open(void) {
    for (int s = TOUCH_SLOT; s <= KEY_SLOT; s++) {
        Vdev *d = &vdev[s];
        d->slot = s, d->device_id = 18, d->qmax = 64, d->fd = -1, d->features = VIRTIO_F_VERSION_1;
        d->name = s == TOUCH_SLOT ? "touch" : "keyboard";
        input_reset(d);
    }
    for (int i = 0; i < FINGERS; i++) finger_want[i] = (Finger){-1, 0, 0};
}

/* A finger, 0..32767 across and down the screen; phase 0 down, 1 moved, 2 up. Told to the guest at hv_droidvm_touch_frame. */
void hv_droidvm_touch(int finger, int phase, int x, int y) {
    if (finger < 0 || finger >= FINGERS) return;
    x = x < 0 ? 0 : x > TOUCH_MAX ? TOUCH_MAX : x, y = y < 0 ? 0 : y > TOUCH_MAX ? TOUCH_MAX : y;
    pthread_mutex_lock(&dev_mu);
    Finger *f = &finger_want[finger];
    if (phase == 2) *f = (Finger){-1, 0, 0};
    else if (phase == 0) *f = (Finger){finger_next++ & 0xffff, x, y};
    else if (f->id >= 0) f->x = x, f->y = y;
    pthread_mutex_unlock(&dev_mu);
}
void hv_droidvm_touch_frame(void) {
    pthread_mutex_lock(&dev_mu);
    touch_flush();
    pthread_mutex_unlock(&dev_mu);
}
void hv_droidvm_key(int code, int down) { /* a Linux input code */
    if (code < 1 || code > 127) return;
    pthread_mutex_lock(&dev_mu);
    if (keyq_in - keyq_out < 64) keyq[keyq_in % 64].code = (uint16_t)code, keyq[keyq_in % 64].down = down != 0, keyq_in++;
    key_flush();
    pthread_mutex_unlock(&dev_mu);
}

/* ---- virtio-net on the NAT the Mac uses (net_slirp.c): DHCP, and DNS through the tablet ----
   Queue 0 receives, queue 1 sends; every frame has a 12-byte header, all zero but the buffer count. */
#define NET_SLOT 7
#define NET_HDR 12
static uint8_t net_frame[65550];

/* A frame for the guest; 0 when it has no buffer for it now. dev_mu held (hv_net_poll). */
static int net_receive(const uint8_t *frame, uint32_t len) {
    Vdev *d = &vdev[NET_SLOT];
    Seg seg[8];
    uint16_t head;
    int n;
    if (!vq_pop(d, &d->q[0], &head, seg, 8, &n)) return 0;
    uint8_t hdr[NET_HDR] = {[10] = 1};
    uint32_t put = 0;
    if (n > 0 && chain_bytes(seg, n, 1) >= NET_HDR + (uint64_t)len) /* else: too small for it, dropped */
        put = chain_copy(seg, n, 1, 0, hdr, NET_HDR) + chain_copy(seg, n, 1, NET_HDR, (void *)(uintptr_t)frame, len);
    vq_push(&d->q[0], head, put);
    vq_interrupt(d, &d->q[0]);
    return 1;
}
static void net_wake(void) {
    pthread_mutex_lock(&dev_mu);
    hv_net_poll();
    pthread_mutex_unlock(&dev_mu);
}
static void net_send(Vdev *d) {
    Seg seg[8];
    uint16_t head;
    int n, any = 0;
    while (vq_pop(d, &d->q[1], &head, seg, 8, &n)) {
        uint32_t len = n > 0 ? chain_copy(seg, n, 0, NET_HDR, net_frame, sizeof net_frame) : 0;
        if (len >= 14) hv_net_send(net_frame, len);
        vq_push(&d->q[1], head, 0);
        any = 1;
    }
    if (any) vq_interrupt(d, &d->q[1]);
}
static int net_open(void) {
    if (hv_net_attach_board(net_receive, net_wake) != 0) return -1;
    static const uint8_t mac[6] = {0x02, 0x00, 0x00, 0xaa, 0xbb, 0x01}; /* the one the board's network service names */
    Vdev *d = &vdev[NET_SLOT];
    d->slot = NET_SLOT, d->name = "network", d->device_id = 1, d->qmax = QMAX, d->fd = -1;
    d->features = VIRTIO_F_VERSION_1 | (1ull << 5) /* MAC */;
    memcpy(d->config, mac, sizeof mac);
    return 0;
}

/* A doorbell of queue `n`; dev_mu held. */
static void vq_notify(Vdev *d, uint32_t n) {
    if (d->device_id == 16 && n == 0) pthread_cond_signal(&gpu_kick);
    else if (d->device_id == 16 && n == 1) gpu_cursor(d);
    else if (d->device_id == 1 && n == 0) hv_net_poll();
    else if (d->device_id == 1 && n == 1) net_send(d);
    else if (d->slot == TOUCH_SLOT && n == 0) touch_flush();
    else if (d->slot == KEY_SLOT && n == 0) key_flush();
}
static void dev_reset(Vdev *d) {
    d->status = 0;
    if (d->device_id == 16) { /* the command it runs ends first: its answer goes to the old rings */
        gpu_reset_req = 1;
        pthread_cond_signal(&gpu_kick);
        while (gpu_busy || gpu_reset_req) pthread_cond_wait(&gpu_idle, &dev_mu);
    }
    if (d->device_id == 18) input_reset(d);
    if (d->device_id == 2) pthread_mutex_lock(&blk_mu[d->slot]); /* the request it answers ends first */
    memset(d->q, 0, sizeof d->q);
    if (d->device_id == 2) pthread_mutex_unlock(&blk_mu[d->slot]);
    d->isr = 0;
    d->driver_features = 0;
}

static uint64_t virtio_rw(Vdev *d, uint64_t off, uint64_t v, int wr) {
    Vq *q = d->qsel < (d->device_id == 2 ? 1u : 2u) ? &d->q[d->qsel] : NULL;
    if (!wr) {
        switch (off) {
        case 0x000: return 0x74726976;          /* "virt" */
        case 0x004: return 2;
        case 0x008: return (uint32_t)d->device_id;
        case 0x00c: return 0x554d4551;          /* the vendor crosvm and QEMU report */
        case 0x010: return d->dfsel < 2 ? (uint32_t)(d->features >> (32 * d->dfsel)) : 0;
        case 0x034: return q ? d->qmax : 0;
        case 0x044: return q ? q->ready : 0;
        case 0x060: return d->isr;
        case 0x070: return d->status;
        case 0x0fc: return d->gen;
        default:
            if (off >= 0x100 && off < 0x100 + sizeof d->config) {
                uint64_t r = 0;
                size_t o = off - 0x100, l = sizeof d->config - o < 8 ? sizeof d->config - o : 8;
                memcpy(&r, d->config + o, l);
                return r;
            }
            return 0;
        }
    }
    if (!d->device_id) return 0;
    switch (off) {
    case 0x014: d->dfsel = (uint32_t)v; break;
    case 0x020:
        if (d->gfsel < 2) {
            uint64_t mask = 0xffffffffull << (32 * d->gfsel);
            d->driver_features = (d->driver_features & ~mask) | (((uint64_t)(uint32_t)v << (32 * d->gfsel)) & d->features);
        }
        break;
    case 0x024: d->gfsel = (uint32_t)v; break;
    case 0x030: d->qsel = (uint32_t)v; break;
    case 0x038: if (q && v && v <= d->qmax && !(v & (v - 1))) q->num = (uint32_t)v; break;
    case 0x044:
        /* A queue whose size the driver never sets has the largest, as in crosvm and QEMU: the firmware's virtio-gpu driver
           writes 0 there, and waited for its first command for ever (0.3.145 on the tablet: silent after its first line). */
        if (q) { q->ready = v & 1; if (!q->ready) q->last_avail = 0; else if (!q->num) q->num = d->qmax; }
        break;
    case 0x050: if (d->status & 4) vq_notify(d, (uint32_t)v); break;
    case 0x064: __atomic_fetch_and(&d->isr, ~(uint32_t)v, __ATOMIC_SEQ_CST); break;
    case 0x070:
        d->status = (uint32_t)v;
        if (v == 0) dev_reset(d);
        break;
    case 0x080: if (q) q->desc = (q->desc & ~0xffffffffull) | (uint32_t)v; break;
    case 0x084: if (q) q->desc = (q->desc & 0xffffffffull) | (v << 32); break;
    case 0x090: if (q) q->avail = (q->avail & ~0xffffffffull) | (uint32_t)v; break;
    case 0x094: if (q) q->avail = (q->avail & 0xffffffffull) | (v << 32); break;
    case 0x0a0: if (q) q->used = (q->used & ~0xffffffffull) | (uint32_t)v; break;
    case 0x0a4: if (q) q->used = (q->used & 0xffffffffull) | (v << 32); break;
    default:
        if (d->device_id == 18 && (off == 0x100 || off == 0x101)) { /* virtio-input: what the driver asks about */
            d->config[off - 0x100] = (uint8_t)v;
            input_select(d);
        }
        break;
    }
    return 0;
}

static int blk_open(Vdev *d, int slot, const char *dir, const char *file, int ro) {
    char path[1100];
    snprintf(path, sizeof path, "%s/%s", dir, file);
    d->slot = slot;
    d->name = file;
    d->fd = open(path, (ro ? O_RDONLY : O_RDWR) | O_CLOEXEC);
    if (d->fd < 0) {
        say("%s: %s", path, strerror(errno));
        return -1;
    }
    struct stat st;
    fstat(d->fd, &st);
    d->device_id = 2;
    d->qmax = QMAX;
    d->readonly = ro;
    d->sectors = (uint64_t)st.st_size / 512;
    d->features = VIRTIO_F_VERSION_1 | BLK_F_SEG_MAX | BLK_F_FLUSH | (ro ? BLK_F_RO : 0);
    memcpy(d->config, &d->sectors, 8);
    uint32_t seg_max = 126;
    memcpy(d->config + 12, &seg_max, 4);
    say("disk %d: %s, %llu MB%s", slot, file, (unsigned long long)(st.st_size >> 20), ro ? ", read-only" : "");
    return 0;
}

/* The boot disk's settings for this run, laid over its unixnu.toml as the guest reads it (the file on the tablet is not
   changed), in the file's own length: the "Restart" entry of the firmware's menu, which nobody can pick here, makes the
   room.
   - memorystatus_pressure_threshold_mb: the kernel has 1280 built in (DroidVMBootArgs27.c, for a 5.5 GB guest with its GPU's
     memory in it). Below that much free memory it ends services over their soft limits. With 3 GB that is reached a minute
     into the first start, and it ended lsd (over 16 MB while it registers iPadOS's apps), again and again (0.3.146 on the
     tablet), so the first start could never finish. 15% of the RAM is XNU's own default.
   - slto_us: how long a CPU waits for a kernel spin lock before the kernel gives up (a panic): 30 s, not half a second. A vCPU
     that holds one can be off its core for longer than that, where the tablet is busy or short of memory (seen in the
     emulator, twice). The disk's own arguments (tlto_us=0, ml-timeout-lock-panic-scale) cover the other kinds of lock.
     DarwinBoot takes 1023 bytes of arguments; the disk has 915.
   - the menu waits 1 second, not 3. */
static void conf_read(Vdev *d, uint64_t ram) {
    static const char head[] = "version = 1\n[boot]";
    const size_t span = 4u << 20;
    uint8_t *b = malloc(span);
    ssize_t got = b ? pread(d->fd, b, span, 0) : -1;
    uint8_t *f = got > 8192 ? memmem(b, (size_t)got - 4096, head, sizeof head - 1) : NULL;
    if (f) {
        char old[4097], add[96];
        memcpy(old, f, 4096), old[4096] = 0;
        size_t len = strnlen(old, 4096);
        char *args = strstr(old, "args = \""), *cut = strstr(old, "[[entry]]\nid = \"reset\""), *next = cut ? strstr(cut + 9, "[[entry]]") : NULL;
        int n = snprintf(add, sizeof add, "memorystatus_pressure_threshold_mb=%llu slto_us=30000000 ", (unsigned long long)((ram >> 20) * 15 / 100));
        if (args && cut > args && next && next - cut >= n && len < 4096 && !strstr(old, "memorystatus_pressure_threshold_mb")) {
            size_t a = (size_t)(args + 8 - old), c = (size_t)(cut - old), e = (size_t)(next - old);
            memset(conf_new, '\n', sizeof conf_new);
            memcpy(conf_new, old, a);
            memcpy(conf_new + a, add, (size_t)n);
            memcpy(conf_new + a + n, old + a, c - a);
            memcpy(conf_new + c + n, old + e, len - e);
            uint8_t *t = memmem(conf_new, a, "timeout = 3\n", 12);
            if (t) t[10] = '1';
            conf_at = (uint64_t)(f - b), conf_len = len, conf_dev = d->slot;
            say("the boot disk's settings for this run: %s", add);
        }
    }
    if (!conf_len) say("the boot disk's settings are used as they are");
    free(b);
}

/* The Data store's disk (UniXNU-droidvm tools/rig/make-data-store.sh): a sparse file whose 4 KB block 0 is the label
   "DroidVMDataStore" and version 1 (little-endian), the store after it. */
static int make_data_store(const char *dir, uint64_t gb) {
    char path[1100];
    snprintf(path, sizeof path, "%s/data-store.img", dir);
    if (access(path, F_OK) == 0) return 0;
    int fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) { say("making %s: %s", path, strerror(errno)); return -1; }
    uint8_t blk[4096] = "DroidVMDataStore\001\000\000\000";
    int ok = pwrite(fd, blk, sizeof blk, 0) == (ssize_t)sizeof blk && ftruncate(fd, (off_t)(gb << 30)) == 0;
    close(fd);
    if (!ok) { unlink(path); say("making %s failed", path); return -1; }
    say("made the Data store's disk, %llu GB (sparse: it takes room only as iPadOS writes)", (unsigned long long)gb);
    return 0;
}

/* ---- the hand-over page ---- */

static const char *phase_name(uint64_t p) {
    switch (p) {
    case 1: return "started";
    case 2: return "found the resource manager";
    case 3: return "accepted the RAM";
    case 4: return "device tree done";
    case 5: return "jumping to the firmware";
    case 0xdead: return "stopped";
    default: return "?";
    }
}
static uint64_t shim_rep[0x200];
static void shim_report(uint64_t off, uint64_t v) {
    if (off / 8 < 0x200) shim_rep[off / 8] = v;
    switch (off) {
    case 0x00:
        say("boot shim: %s", phase_name(v));
        if (v == 0xdead)
            say("boot shim stopped: piece %llu, send %#llx, reply error %#llx, tries %llu, ESR %#llx ELR %#llx FAR %#llx",
                (unsigned long long)shim_rep[1], (unsigned long long)shim_rep[2], (unsigned long long)shim_rep[3],
                (unsigned long long)shim_rep[10], (unsigned long long)shim_rep[4], (unsigned long long)shim_rep[5],
                (unsigned long long)shim_rep[6]);
        break;
    case 0x58: say("boot shim: %llu interrupt doorbells set to clear on delivery", (unsigned long long)v); break;
    case 0x68: say("boot shim: /memory %s", v ? "now names the window" : "not found in the tree (the firmware sees only the boot region)"); break;
    default: break;
    }
}

/* ---- MMIO ---- */

static uint64_t mmio(uint64_t pa, uint64_t v, int wr, unsigned len) {
    static int unknown;
    if (pa >= HANDOFF_PA && pa < HANDOFF_PA + HANDOFF_SIZE) {
        uint64_t off = pa - HANDOFF_PA;
        if (wr) {
            if (off >= 0x4000) shim_report(off - 0x4000, v);
            return 0;
        }
        return off < 0x4000 ? handoff[off / 8] : 0;
    }
    /* Not under the devices' lock: each access waits for the GPU's process, which takes its own locks. */
    if (pvg_mmio && pa >= PVG_PA && pa < PVG_PA + 2 * PVG_SIZE)
        return pvg_mmio((int)((pa - PVG_PA) / PVG_SIZE), wr, (pa - PVG_PA) % PVG_SIZE, v, len);
    if (wr && pa >= VIRTIO_BASE && pa < VIRTIO_BASE + NVIRTIO * VIRTIO_STRIDE && (pa - VIRTIO_BASE) % VIRTIO_STRIDE == 0x050) {
        Vdev *d = &vdev[(pa - VIRTIO_BASE) / VIRTIO_STRIDE];
        if (d->device_id == 2) {
            pthread_mutex_lock(&blk_mu[d->slot]);
            if ((d->status & 4) && v == 0) vq_process(d);
            pthread_mutex_unlock(&blk_mu[d->slot]);
            return 0;
        }
    }
    pthread_mutex_lock(&dev_mu);
    uint64_t r = 0;
    if (pa >= VIRTIO_BASE && pa < VIRTIO_BASE + NVIRTIO * VIRTIO_STRIDE && (pa - VIRTIO_BASE) % VIRTIO_STRIDE < VIRTIO_SIZE)
        r = virtio_rw(&vdev[(pa - VIRTIO_BASE) / VIRTIO_STRIDE], (pa - VIRTIO_BASE) % VIRTIO_STRIDE, v, wr);
    else if (pa >= PL011_PA && pa < PL011_PA + 0x1000) r = pl011_rw(pa - PL011_PA, v, wr);
    else if (pa >= PL031_PA && pa < PL031_PA + 0x1000) r = pl031_rw(pa - PL031_PA, v, wr);
    else if (pa >= 0x3f8 && pa < 0x400) r = com_rw(0, pa - 0x3f8, v, wr);
    else if (pa >= 0x2f8 && pa < 0x300) r = com_rw(1, pa - 0x2f8, v, wr);
    else if (pa >= 0x3e8 && pa < 0x3f0) r = com_rw(2, pa - 0x3e8, v, wr);
    else if (pa >= 0x2e8 && pa < 0x2f0) r = com_rw(3, pa - 0x2e8, v, wr);
    else if (unknown++ < 32)
        say("%s %u bytes at %#llx: nothing there", wr ? "a store of" : "a load of", len, (unsigned long long)pa);
    pthread_mutex_unlock(&dev_mu);
    return r;
}

/* ---- the device tree (DroidVM's, as package/crosvm-gunyah.dtb has it, less the devices this VM does not offer yet) ---- */

typedef struct { uint8_t s[65536]; size_t n; char str[4096]; size_t ns; } Fdt;
static void be32(Fdt *f, uint32_t v) { f->s[f->n++] = v >> 24; f->s[f->n++] = v >> 16; f->s[f->n++] = v >> 8; f->s[f->n++] = v; }
static void pad4(Fdt *f) { while (f->n & 3) f->s[f->n++] = 0; }
static void begin(Fdt *f, const char *name) {
    be32(f, 1);
    size_t l = strlen(name) + 1;
    memcpy(f->s + f->n, name, l);
    f->n += l;
    pad4(f);
}
static void end(Fdt *f) { be32(f, 2); }
static uint32_t stroff(Fdt *f, const char *name) {
    for (size_t i = 0; i < f->ns; i += strlen(f->str + i) + 1)
        if (!strcmp(f->str + i, name)) return (uint32_t)i;
    size_t l = strlen(name) + 1, at = f->ns;
    memcpy(f->str + f->ns, name, l);
    f->ns += l;
    return (uint32_t)at;
}
static void prop(Fdt *f, const char *name, const void *v, size_t len) {
    be32(f, 3);
    be32(f, (uint32_t)len);
    be32(f, stroff(f, name));
    if (len) memcpy(f->s + f->n, v, len);
    f->n += len;
    pad4(f);
}
static void prop_str(Fdt *f, const char *name, const char *v) { prop(f, name, v, strlen(v) + 1); }
static void prop_u32s(Fdt *f, const char *name, const uint32_t *v, int count) {
    uint8_t b[128 * 4];
    for (int i = 0; i < count; i++) b[4 * i] = v[i] >> 24, b[4 * i + 1] = v[i] >> 16, b[4 * i + 2] = v[i] >> 8, b[4 * i + 3] = v[i];
    prop(f, name, b, (size_t)count * 4);
}
static void prop_u32(Fdt *f, const char *name, uint32_t v) { prop_u32s(f, name, &v, 1); }
static void prop_reg(Fdt *f, uint64_t a, uint64_t s) {
    uint32_t r[4] = {(uint32_t)(a >> 32), (uint32_t)a, (uint32_t)(s >> 32), (uint32_t)s};
    prop_u32s(f, "reg", r, 4);
}

static int spi_wanted(int spi) {
    return (spi >= VIRTIO_SPI0 && spi < VIRTIO_SPI0 + NVIRTIO) || spi == PL011_SPI || (pvg_mmio && (spi == PVG_SPI0 || spi == PVG_SPI0 + 1));
}
static int spi_level(int spi) { return spi >= VIRTIO_SPI0 && spi < VIRTIO_SPI0 + NVIRTIO; }

static size_t build_dtb(uint8_t *out, size_t cap, uint64_t payload_size, uint64_t size_max, int bare) {
    static Fdt f;
    memset(&f, 0, sizeof f);
    const uint32_t GIC = 1;
    char n[48];
    begin(&f, "");
    prop_u32(&f, "interrupt-parent", GIC);
    prop_str(&f, "compatible", "linux,dummy-virt");
    prop_u32(&f, "#address-cells", 2);
    prop_u32(&f, "#size-cells", 2);

    begin(&f, "chosen");
    prop_str(&f, "bootargs", "panic=-1 console=ttyAMA0");
    prop_str(&f, "stdout-path", "/pl011@6000");
    prop_str(&f, "droidvm,smbios-processor-version", "Qualcomm Snapdragon");
    uint32_t seed[66];
    if (getrandom(seed, sizeof seed, 0) != (ssize_t)sizeof seed)
        for (int i = 0; i < 66; i++) seed[i] = (uint32_t)rand() ^ (uint32_t)time(NULL) * 2654435761u;
    prop_u32s(&f, "kaslr-seed", seed, 2);
    prop_u32s(&f, "rng-seed", seed + 2, 64);
    end(&f);

    if (!bare) {
        begin(&f, "config");
        prop_u32(&f, "kernel-address", (uint32_t)WINDOW_PA);
        prop_u32(&f, "kernel-size", (uint32_t)((payload_size + 0xfffff) & ~0xfffffull));
        end(&f);
    }

    /* The boot region only: the shim points this range at the window once it has accepted it (droidvm_shim.S). One
       node named `memory` and nothing more: the resource manager fails the tree for any other (host/gunyah.c). */
    begin(&f, "memory");
    prop_str(&f, "device_type", "memory");
    prop_reg(&f, RAM_BASE, BOOT_SIZE);
    end(&f);

    /* No /reserved-memory: the resource manager looks for memory it was given at each address named there and, finding
       none, refuses the start with NORESOURCE (its source, 2023: patch_resmem_nodes in vm_creation.c; the tablet's
       "RM rejected message 56000004. Error: 2", which Linux calls "No such device"). DroidVM's crosvm shares its
       hand-over page at 0x80400000 before the start and names it; here nothing is there and nothing uses it. */

    begin(&f, "cpus");
    prop_u32(&f, "#address-cells", 1);
    prop_u32(&f, "#size-cells", 0);
    for (int i = 0; i < ncpu; i++) {
        snprintf(n, sizeof n, "cpu@%d", i);
        begin(&f, n);
        prop_str(&f, "device_type", "cpu");
        prop_str(&f, "compatible", "arm,armv8");
        prop_str(&f, "enable-method", "psci");
        prop_u32(&f, "reg", (uint32_t)i);
        prop_u32(&f, "phandle", 0x100u + (uint32_t)i);
        end(&f);
    }
    end(&f);

    begin(&f, "intc");
    prop_str(&f, "compatible", "arm,gic-v3");
    prop_u32(&f, "#interrupt-cells", 3);
    prop(&f, "interrupt-controller", NULL, 0);
    uint64_t redist = 0x20000ull * (uint64_t)ncpu;
    uint32_t gic[8] = {0, (uint32_t)GIC_DIST, 0, 0x10000, 0, (uint32_t)(GIC_DIST - redist), 0, (uint32_t)redist};
    prop_u32s(&f, "reg", gic, 8);
    prop_u32(&f, "phandle", GIC);
    prop_u32(&f, "#address-cells", 2);
    prop_u32(&f, "#size-cells", 2);
    end(&f);

    begin(&f, "timer");
    prop_str(&f, "compatible", "arm,armv8-timer");
    uint32_t cpumask = ((1u << ncpu) - 1) << 8;
    uint32_t ppis[12] = {1, 13, cpumask | 8, 1, 14, cpumask | 8, 1, 11, cpumask | 8, 1, 10, cpumask | 8};
    prop_u32s(&f, "interrupts", ppis, 12);
    prop(&f, "always-on", NULL, 0);
    end(&f);

    static const uint16_t coms[4] = {0x3f8, 0x2f8, 0x3e8, 0x2e8};
    static const uint32_t com_spi[4] = {0, 2, 0, 2};
    for (int i = 0; !bare && i < 4; i++) {
        snprintf(n, sizeof n, "U6_16550A@%x", coms[i]);
        begin(&f, n);
        prop_str(&f, "compatible", "ns16550a");
        prop_reg(&f, coms[i], 8);
        prop_u32(&f, "clock-frequency", 0x1c2000);
        uint32_t irq[3] = {0, com_spi[i], 1};
        prop_u32s(&f, "interrupts", irq, 3);
        end(&f);
    }

    if (!bare) {
        begin(&f, "pl011@6000");
        prop(&f, "compatible", "arm,pl011\0arm,sbsa-uart", 24);
        prop_reg(&f, PL011_PA, 0x1000);
        uint32_t uirq[3] = {0, PL011_SPI, 1};
        prop_u32s(&f, "interrupts", uirq, 3);
        prop_u32(&f, "current-speed", 115200);
        end(&f);
    }

    for (int i = 0; !bare && i < NVIRTIO; i++) {
        snprintf(n, sizeof n, "virtio_mmio@%llx", (unsigned long long)(VIRTIO_BASE + VIRTIO_STRIDE * i));
        begin(&f, n);
        prop_str(&f, "compatible", "virtio,mmio");
        prop_reg(&f, VIRTIO_BASE + VIRTIO_STRIDE * i, VIRTIO_SIZE);
        uint32_t irq[3] = {0, (uint32_t)(VIRTIO_SPI0 + i), 4};
        prop_u32s(&f, "interrupts", irq, 3);
        prop(&f, "dma-coherent", NULL, 0);
        end(&f);
    }

    /* The paravirtual GPU: DarwinBoot makes /arm-io/gfx and /arm-io/iosurface-mapper of these (ipados/linux/gpu). */
    for (int i = 0; !bare && pvg_mmio && i < 2; i++) {
        snprintf(n, sizeof n, "%s@%llx", i ? "iosurface-mapper" : "gfx", (unsigned long long)(PVG_PA + PVG_SIZE * i));
        begin(&f, n);
        prop_str(&f, "compatible", i ? "paravirtualizedgraphics,iosurface" : "paravirtualizedgraphics,gpu");
        prop_reg(&f, PVG_PA + PVG_SIZE * i, PVG_SIZE);
        uint32_t irq[3] = {0, (uint32_t)(PVG_SPI0 + i), 1};
        prop_u32s(&f, "interrupts", irq, 3);
        end(&f);
    }

    begin(&f, "psci");
    prop_str(&f, "compatible", "arm,psci-0.2");
    prop_str(&f, "method", "hvc");
    end(&f);

    if (!bare) {
        begin(&f, "pclk@3M");
        prop_u32(&f, "#clock-cells", 0);
        prop_str(&f, "compatible", "fixed-clock");
        prop_u32(&f, "clock-frequency", 3141592);
        prop_u32(&f, "phandle", 0x18);
        end(&f);
        begin(&f, "rtc@2000");
        prop_str(&f, "compatible", "arm,primecell");
        prop_u32(&f, "arm,primecell-periphid", 0x41030);
        prop_reg(&f, PL031_PA, 0x1000);
        uint32_t rirq[3] = {0, PL031_SPI, 1};
        prop_u32s(&f, "interrupts", rirq, 3);
        prop_u32(&f, "clocks", 0x18);
        prop_str(&f, "clock-names", "apb_pclk");
        end(&f);
    }

    begin(&f, "gunyah-vm-config");
    prop_str(&f, "image-name", "crosvm-vm");
    prop_str(&f, "os-type", "linux");
    /* Faults below the RAM come here (host/gunyah.c 0.3.94: without it the resource manager sends only [0, 1 GB)). */
    uint32_t vmmio[4] = {0, 0, (uint32_t)(RAM_BASE >> 32), (uint32_t)RAM_BASE};
    prop_u32s(&f, "vmmio-ranges", vmmio, 4);
    begin(&f, "memory");
    prop_u32(&f, "#address-cells", 2);
    prop_u32(&f, "#size-cells", 2);
    uint32_t base[2] = {(uint32_t)(RAM_BASE >> 32), (uint32_t)RAM_BASE};
    prop_u32s(&f, "base-address", base, 2);
    /* One cell, as Henge's Mac VM and the probe have it: the node above says no #size-cells. */
    prop_u32(&f, "size-max", (uint32_t)size_max);
    end(&f);
    begin(&f, "interrupts");
    prop_u32(&f, "config", GIC);
    end(&f);
    begin(&f, "vcpus");
    prop_str(&f, "affinity", "proxy");
    end(&f);
    begin(&f, "vdevices");
    prop_str(&f, "generate", "/hypervisor");
    for (int spi = 0; spi < NSPI; spi++) {
        if (!spi_wanted(spi)) continue;
        char path[48];
        snprintf(n, sizeof n, "bell-%x", spi);
        snprintf(path, sizeof path, "/hypervisor/bell-%x", spi);
        begin(&f, n);
        prop_str(&f, "vdevice-type", "doorbell");
        prop_str(&f, "generate", path);
        prop_u32(&f, "label", (uint32_t)spi);
        prop(&f, "peer-default", NULL, 0);
        prop(&f, "source-can-clear", NULL, 0);
        uint32_t irq[3] = {0, (uint32_t)spi, spi_level(spi) ? 4u : 1u};
        prop_u32s(&f, "interrupts", irq, 3);
        end(&f);
    }
    begin(&f, "rm-rpc");
    prop_str(&f, "vdevice-type", "rm-rpc");
    prop_str(&f, "generate", "/hypervisor/qcom,resource-mgr");
    prop_u32(&f, "label", 0);
    prop(&f, "console-dev", NULL, 0);
    prop_u32(&f, "message-size", 240);
    prop_u32(&f, "queue-depth", 8);
    end(&f);
    end(&f);
    end(&f);
    end(&f);
    be32(&f, 9);

    size_t hdr = 40, rsv = 16, total = hdr + rsv + f.n + f.ns;
    if (total > cap) return 0;
    uint32_t h[10] = {0xd00dfeed, (uint32_t)total, (uint32_t)(hdr + rsv), (uint32_t)(hdr + rsv + f.n), (uint32_t)hdr,
                      17, 16, 0, (uint32_t)f.ns, (uint32_t)f.n};
    for (int i = 0; i < 10; i++) out[4 * i] = h[i] >> 24, out[4 * i + 1] = h[i] >> 16, out[4 * i + 2] = h[i] >> 8, out[4 * i + 3] = h[i];
    memset(out + hdr, 0, rsv);
    memcpy(out + hdr + rsv, f.s, f.n);
    memcpy(out + hdr + rsv + f.n, f.str, f.ns);
    return total;
}

/* ---- RAM ---- */

static void put_file(const char *path, const char *v) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    if (write(fd, v, strlen(v)) < 0) { /* not root, or not this kernel: the defaults stay */ }
    close(fd);
}

/* Which 2 MB pieces of the window are one 2 MB page each (host/gunyah.c's classify, for the window). */
static uint64_t pfn_of(int pm, const uint8_t *va) {
    uint64_t e = 0;
    if (pread(pm, &e, 8, (off_t)(((uintptr_t)va >> 12) * 8)) != 8 || !(e >> 63)) return 0;
    return e & ((1ull << 55) - 1);
}
static void classify(uint8_t *kind, uint64_t nchunks) {
    memset(kind, 0, nchunks);
    int pm = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC), kf = open("/proc/kpageflags", O_RDONLY | O_CLOEXEC);
    if (pm >= 0 && kf >= 0) {
        for (uint64_t c = 0; c < nchunks; c++) {
            const uint8_t *va = win + (c << 21);
            uint64_t first = pfn_of(pm, va), last = pfn_of(pm, va + (2u << 20) - 4096), flags = 0;
            if (!first || (first & 511) || last != first + 511) continue;
            if (pread(kf, &flags, 8, (off_t)(first * 8)) == 8 && (flags >> 22 & 1)) kind[c] = 1;
        }
    } else {
        say("page frames unreadable (%s): every piece shared as 4 KB pages", strerror(errno));
    }
    if (pm >= 0) close(pm);
    if (kf >= 0) close(kf);
}

/* A CPU with its MMU off reads memory, not caches: what this process wrote (the firmware, the zeroes of new pages)
   goes to memory first (host/gunyah.c clean_all_ram). */
static void clean(uint8_t *p, uint64_t len) {
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    uint64_t line = 4ull << ((ctr >> 16) & 15);
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)(line - 1), e = (uintptr_t)p + len;
    for (; a < e; a += line) __asm__ volatile("dc civac, %0" ::"r"(a) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
typedef struct { uint8_t *p; uint64_t len; } Part;
static void *clean_worker(void *arg) {
    Part *pt = arg;
    clean(pt->p, pt->len);
    return NULL;
}
static void clean_window(void) {
    enum { W = 4 };
    Part part[W];
    pthread_t t[W];
    int nt = 0;
    uint64_t step = (win_size / W + (2u << 20) - 1) & ~((2ull << 20) - 1);
    for (int i = 0; i < W; i++) {
        uint64_t o = (uint64_t)i * step;
        if (o >= win_size) break;
        part[i] = (Part){win + o, win_size - o < step ? win_size - o : step};
        if (pthread_create(&t[nt], NULL, clean_worker, &part[i]) == 0) nt++;
        else clean_worker(&part[i]);
    }
    for (int i = 0; i < nt; i++) pthread_join(t[i], NULL);
}

#define TWO_MB (2ull << 20)
#define ONE_CELL_MAX 0xfff00000ull /* the most room above RAM_BASE that one cell can say (whole MB) */

/* The most RAM (from RAM_BASE, the window's end on 2 MB) for a machine asked to have `ram` bytes. */
static uint64_t ram_fit(uint64_t ram) {
    if (ram < (1ull << 30)) ram = 1ull << 30;
    if (ram > ONE_CELL_MAX) ram = ONE_CELL_MAX;
    return ram & ~(TWO_MB - 1);
}

/* henge-reserve's memory (android/tools/henge_reserve.c; devices/vmapple.c's reserve_get): its memfd, or -1. */
static int reserve_get(uint64_t *size) {
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0), fd = -1;
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    static const char name[] = "henge-gunyah-ram";
    memcpy(a.sun_path + 1, name, sizeof name - 1);
    if (s < 0 || connect(s, (struct sockaddr *)&a, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + sizeof name)) < 0) {
        if (s >= 0) close(s);
        return -1;
    }
    char reply[128] = {0};
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr h; } ctl;
    struct iovec io = {.iov_base = reply, .iov_len = sizeof reply - 1};
    struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl.b, .msg_controllen = sizeof ctl.b};
    ssize_t n = write(s, "get\n", 4) == 4 ? recvmsg(s, &m, MSG_CMSG_CLOEXEC) : -1;
    close(s);
    for (struct cmsghdr *c = n > 0 ? CMSG_FIRSTHDR(&m) : NULL; c; c = CMSG_NXTHDR(&m, c))
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(c), sizeof fd);
    unsigned long long have = 0;
    if (fd >= 0 && sscanf(reply, "ok %llu", &have) != 1) { close(fd); return -1; }
    *size = have;
    return fd;
}

/* What henge-reserve holds past the iPad's RAM (the reserve is as big as the Mac needs: 4 GB, of which 3 GB for the iPad)
   goes back to Android while the iPad runs, and is taken again after. 0.3.146 on the tablet: 1 GB lay there unused while
   Android swapped the whole app out ("isn't responding") and then ended it for want of memory. */
static int tail_fd = -1;
static uint64_t tail_at, tail_len;
static void tail_give(int reserve, uint64_t from, uint64_t to) {
    if (reserve < 0 || to <= from) return;
    if (fallocate(reserve, 3 /* FALLOC_FL_KEEP_SIZE | FALLOC_FL_PUNCH_HOLE */, (off_t)from, (off_t)(to - from)) != 0) {
        say("the %llu MB of the reserve the iPad does not use stay reserved: %s", (unsigned long long)((to - from) >> 20), strerror(errno));
        return;
    }
    tail_fd = dup(reserve), tail_at = from, tail_len = to - from;
    say("the %llu MB of the reserve the iPad does not use are Android's while it runs", (unsigned long long)(tail_len >> 20));
}
static void tail_take(void) {
    if (tail_fd < 0) return;
    put_file("/sys/kernel/mm/transparent_hugepage/shmem_enabled", "advise");
    put_file("/sys/kernel/mm/transparent_hugepage/defrag", "madvise");
    put_file("/proc/sys/vm/compact_memory", "1");
    uint8_t *span = mmap(NULL, tail_len + TWO_MB, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    uint8_t *at = (uint8_t *)(((uintptr_t)span + TWO_MB - 1) & ~(uintptr_t)(TWO_MB - 1));
    if (span == MAP_FAILED || mmap(at, tail_len, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, tail_fd, (off_t)tail_at) == MAP_FAILED) return;
    madvise(at, tail_len, MADV_HUGEPAGE);
    uint64_t good = 0;
    for (uint64_t o = 0; o < tail_len; o += TWO_MB) {
        if (madvise(at + o, TWO_MB, 23 /* MADV_POPULATE_WRITE */) != 0) break; /* no memory for it now: the rest stays Android's */
        good += madvise(at + o, TWO_MB, 25 /* MADV_COLLAPSE */) == 0;
    }
    say("the reserve is whole again for the Mac: %llu of %llu MB in 2 MB pages%s", (unsigned long long)(good * 2), (unsigned long long)(tail_len >> 20),
        good * TWO_MB == tail_len ? "" : " (if the Mac does not start, restart the tablet)");
    close(tail_fd), tail_fd = -1;
}

/* What Android has left, every half minute: a run that ends for want of memory shows it coming. */
static void *memory_thread(void *unused) {
    (void)unused;
    for (int t = 0; !stop_req; t++) {
        sleep(1);
        if (t % 30 != 5) continue;
        char line[128], psi[128] = "";
        unsigned long long total = 0, avail = 0, stotal = 0, sfree = 0, v;
        FILE *f = fopen("/proc/meminfo", "r");
        while (f && fgets(line, sizeof line, f)) {
            if (sscanf(line, "MemTotal: %llu", &v) == 1) total = v;
            if (sscanf(line, "MemAvailable: %llu", &v) == 1) avail = v;
            if (sscanf(line, "SwapTotal: %llu", &v) == 1) stotal = v;
            if (sscanf(line, "SwapFree: %llu", &v) == 1) sfree = v;
        }
        if (f) fclose(f);
        if ((f = fopen("/proc/pressure/memory", "r")) != NULL) {
            if (fgets(psi, sizeof psi, f)) psi[strcspn(psi, "\n")] = 0;
            fclose(f);
        }
        say("the tablet's memory: %llu of %llu MB available, %llu of %llu MB of swap used; waiting for memory: %s", avail >> 10, total >> 10,
            (stotal - sfree) >> 10, stotal >> 10, psi);
    }
    return NULL;
}

/* `reserve`: the memfd to use, else -1 and one is made. `keep`: where the memfd goes when another process maps the RAM
   too (the GPU's), else NULL and it is closed. */
static uint8_t *map_ram(uint64_t size, int reserve, int *keep) {
    put_file("/sys/kernel/mm/transparent_hugepage/shmem_enabled", "advise");
    put_file("/sys/kernel/mm/transparent_hugepage/defrag", "madvise");
    int fd = reserve;
    if (fd < 0) {
        fd = (int)syscall(SYS_memfd_create, "henge-ipados-ram", 1u /* MFD_CLOEXEC */);
        if (fd < 0 || ftruncate(fd, (off_t)size) != 0) { say("the RAM's memfd: %s", strerror(errno)); return NULL; }
    }
    /* On a 2 MB boundary, so its pages can be 2 MB ones. */
    uint8_t *span = mmap(NULL, size + TWO_MB, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (span == MAP_FAILED) { close(fd); return NULL; }
    uint8_t *at = (uint8_t *)(((uintptr_t)span + TWO_MB - 1) & ~(uintptr_t)(TWO_MB - 1));
    uint8_t *p = mmap(at, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (keep && p != MAP_FAILED) *keep = fd;
    else close(fd);
    if (p == MAP_FAILED) { say("mapping the RAM: %s", strerror(errno)); return NULL; }
    if (reserve >= 0) memset(p, 0, size); /* the last run's, of either system */
    else {
        madvise(p, size, MADV_HUGEPAGE);
        for (uint64_t o = 0; o < size; o += 4096) p[o] = 0; /* touched now: present and pinned before it is shared */
    }
    struct rlimit nolimit = {RLIM_INFINITY, RLIM_INFINITY};
    setrlimit(RLIMIT_MEMLOCK, &nolimit);
    if (mlock(p, size) != 0) say("locking the RAM: %s (it may be swapped)", strerror(errno));
    return p;
}

/* Which pieces of the RAM are 2 MB pages, after putting the others into 2 MB pages; -1 when too much is left in 4 KB
   ones. Sharing those stops the whole tablet: at 56 MB of them with macOS (host/gunyah.c 0.3.139). */
static int ram_ready(uint8_t *kind, uint64_t nch) {
    uint64_t huge = 0;
    for (int pass = 0; pass < 4; pass++) {
        classify(kind, nch);
        huge = 0;
        for (uint64_t c = 0; c < nch; c++) huge += kind[c];
        say("RAM: %llu of %llu MB in 2 MB pages", (unsigned long long)(huge * 2), (unsigned long long)(win_size >> 20));
        if (huge == nch || pass == 3) break;
        put_file("/proc/sys/vm/compact_memory", "1");
        for (uint64_t c = 0; c < nch; c++) if (!kind[c]) madvise(win + c * TWO_MB, TWO_MB, 25 /* MADV_COLLAPSE */);
    }
    const char *ms = getenv("HV_GUNYAH_MAX_SMALL_MB");
    uint64_t most = ms && *ms ? strtoull(ms, NULL, 10) : 48, small = (win_size >> 20) - huge * 2;
    if (small <= most) return 0;
    say("%llu MB of the RAM is in 4 KB pages, and Gunyah takes at most %llu MB of those safely (the tablet stops): not started. "
        "In Henge, Gunyah memory: turn on Reserve at boot, restart the tablet, then run iPadOS",
        (unsigned long long)small, (unsigned long long)most);
    return -1;
}

/* ---- the VM up to its start ---- */

/* The kernel's own lines about Gunyah since `fd` was put at the log's end: why the resource manager refused. */
static void kmsg_say(int fd) {
    char rec[2048];
    ssize_t n;
    for (int shown = 0; fd >= 0 && shown < 20;) {
        n = read(fd, rec, sizeof rec - 1);
        if (n < 0 && errno == EPIPE) continue; /* overwritten meanwhile: the next record */
        if (n <= 0) break;
        rec[n] = 0;
        char *t = strchr(rec, ';'), *e = t ? strchr(t, '\n') : NULL;
        if (!t) continue;
        if (e) *e = 0;
        if (strcasestr(t, "gunyah") || strcasestr(t, "gh_") || strcasestr(t, "RM ")) say("the kernel: %s", t + 1), shown++;
    }
}

static void vm_drop(void) {
    for (int i = 0; i < MAX_CPUS; i++) if (vcpu_fd[i] >= 0) close(vcpu_fd[i]), vcpu_fd[i] = -1;
    for (int i = 0; i < NSPI; i++) if (irq_fd[i] >= 0) close(irq_fd[i]), irq_fd[i] = -1;
    if (vm_fd >= 0) close(vm_fd);
    vm_fd = -1;
}

/* A VM made and started with `size_max` of room above RAM_BASE: 0, or -1 with nothing left of it. `bare`: its tree has
   only the kinds of nodes the Mac's has, which the tablet starts; it cannot run iPadOS, but tells where a refusal lies.
   No RAM is in it yet, so a refusal costs nothing. Its boot region is new each time and stays (4 MB): the kernel may still
   be taking the last one's back. */
static int vm_start(int dev, uint64_t fw_len, uint64_t size_max, int bare) {
    vm_fd = ioctl(dev, GH_CREATE_VM, 0);
    if (vm_fd < 0) { say("creating the VM: %s", strerror(errno)); return -1; }
    boot = mmap(NULL, BOOT_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
    if (boot == MAP_FAILED) { say("mapping the boot region: %s", strerror(errno)); boot = NULL; goto no; }
    size_t shim_len = (size_t)(hv_droidvm_shim_end - hv_droidvm_shim_start);
    memcpy(boot, hv_droidvm_shim_start, shim_len);
    uint64_t params[3] = {HANDOFF_PA, RAM_BASE + DTB_OFF, WINDOW_PA};
    memcpy(boot + (hv_droidvm_shim_params - hv_droidvm_shim_start), params, sizeof params);
    size_t dtb_len = build_dtb(boot + DTB_OFF, DTB_MAX, fw_len, size_max, bare);
    if (!dtb_len) { say("the device tree is too big"); goto no; }
    clean(boot, BOOT_SIZE);
    say("the VM: boot region %#llx (4 MB, lent: shim %zu bytes, tree %zu bytes), RAM up to %#llx%s",
        (unsigned long long)RAM_BASE, shim_len, dtb_len, (unsigned long long)(RAM_BASE + size_max), bare ? " (a tree without the devices, to find what is refused)" : "");
    struct gh_userspace_memory_region r = {.label = 0, .flags = GH_MEM_R | GH_MEM_W | GH_MEM_X, .guest_phys_addr = RAM_BASE,
                                           .memory_size = BOOT_SIZE, .userspace_addr = (uintptr_t)boot};
    if (ioctl(vm_fd, GH_VM_ANDROID_LEND_USER_MEM, &r) < 0) { say("lending the boot region: %s", strerror(errno)); goto no; }
    struct gh_vm_dtb_config dtb = {.guest_phys_addr = RAM_BASE + DTB_OFF, .size = DTB_MAX};
    if (ioctl(vm_fd, GH_VM_SET_DTB_CONFIG, &dtb) < 0) { say("setting the device tree: %s", strerror(errno)); goto no; }

    int bells = 0;
    for (int spi = 0; spi < NSPI; spi++) {
        if (!spi_wanted(spi)) continue;
        int efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (efd < 0) { say("eventfd: %s", strerror(errno)); goto no; }
        struct gh_fn_irqfd_arg a = {.fd = (uint32_t)efd, .label = (uint32_t)spi, .flags = spi_level(spi) ? GH_IRQFD_FLAGS_LEVEL : 0};
        struct gh_fn_desc fn = {.type = GH_FN_IRQFD, .arg_size = sizeof a, .arg = (uintptr_t)&a};
        if (ioctl(vm_fd, GH_VM_ADD_FUNCTION, &fn) < 0) {
            say("doorbell for SPI %d: %s", spi, strerror(errno));
            close(efd);
            continue;
        }
        irq_fd[spi] = efd;
        bells++;
    }
    say("%d interrupt doorbells", bells);
    for (int i = 0; i < ncpu; i++) {
        uint32_t id = (uint32_t)i;
        struct gh_fn_desc fn = {.type = GH_FN_VCPU, .arg_size = sizeof id, .arg = (uintptr_t)&id};
        vcpu_fd[i] = ioctl(vm_fd, GH_VM_ADD_FUNCTION, &fn);
        if (vcpu_fd[i] < 0) { say("adding vCPU %d: %s", i, strerror(errno)); goto no; }
    }
    int km = open("/dev/kmsg", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (km >= 0) lseek(km, 0, SEEK_END);
    int rc = ioctl(vm_fd, GH_VM_START, 0);
    if (rc < 0) say("starting the VM: %s", strerror(errno)), kmsg_say(km);
    if (km >= 0) close(km);
    if (rc >= 0) return 0;
no:
    vm_drop();
    return -1;
}

/* ---- vCPUs ---- */

static void on_sigusr(int sig) { (void)sig; }

/* A vCPU that runs on without an exit keeps its CPU from Android, and Gunyah's watchdog then resets the tablet (the Mac's
   first hand-over, host/gunyah.c 0.3.77-0.3.78, 0.3.103): one inside GH_VCPU_RUN for 20 ms or more is called back by a
   signal, and its thread yields. An exit that comes back with the signal is handled all the same (below). */
static uint64_t run_since[MAX_CPUS];
static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static void *kick_thread(void *unused) {
    (void)unused;
    while (!stop_req) {
        usleep(2000);
        uint64_t now = now_ns();
        for (int i = 0; i < ncpu; i++) {
            uint64_t t = __atomic_load_n(&run_since[i], __ATOMIC_ACQUIRE);
            if (!t || now < t + 20000000ull) continue;
            pthread_mutex_lock(&kill_mu);
            if (vcpu_alive[i]) pthread_kill(vcpu_tid[i], SIGUSR1);
            pthread_mutex_unlock(&kill_mu);
        }
    }
    return NULL;
}

static void *vcpu_thread(void *arg) {
    int id = (int)(intptr_t)arg;
    struct gh_vcpu_run *r = run[id];
    sigset_t s;
    sigemptyset(&s);
    sigaddset(&s, SIGUSR1);
    pthread_sigmask(SIG_UNBLOCK, &s, NULL);
    hv_vm_set_this_cpu(id);
    hv_host_cpu_thread(); /* a fast core, as the Mac's CPUs have */
    uint64_t exits = 0;
    while (!stop_req) {
        r->exit_reason = GH_VCPU_EXIT_UNKNOWN;
        __atomic_store_n(&run_since[id], now_ns(), __ATOMIC_RELEASE);
        int rc = ioctl(vcpu_fd[id], GH_VCPU_RUN, 0);
        int err = errno;
        __atomic_store_n(&run_since[id], 0, __ATOMIC_RELEASE);
        if (rc < 0) {
            if (err != EINTR && err != EAGAIN) {
                say("running vCPU %d failed: %s", id, strerror(err));
                end_reason = -1;
                break;
            }
            /* An exit the driver filled in before the signal is still an exit (host/gunyah.c 0.3.101). */
            if (r->exit_reason != GH_VCPU_EXIT_MMIO && r->exit_reason != GH_VCPU_EXIT_STATUS) {
                sched_yield();
                continue;
            }
        }
        if (r->exit_reason == GH_VCPU_EXIT_MMIO) {
            unsigned len = r->mmio.len > 8 ? 8 : r->mmio.len;
            r->mmio.resume_action = 0;
            if (exits++ == 0) say("vCPU %d runs (its first exit: %s %#llx)", id, r->mmio.is_write ? "a store to" : "a load from",
                                  (unsigned long long)r->mmio.phys_addr);
            if (r->mmio.is_write) {
                uint64_t v = 0;
                memcpy(&v, r->mmio.data, len);
                mmio(r->mmio.phys_addr, v, 1, len);
            } else {
                uint64_t v = mmio(r->mmio.phys_addr, 0, 0, len);
                memset(r->mmio.data, 0, sizeof r->mmio.data);
                memcpy(r->mmio.data, &v, len);
            }
        } else if (r->exit_reason == GH_VCPU_EXIT_STATUS) {
            uint32_t reason = 0;
            memcpy(&reason, r->status.reason, r->status.reason_size < 4 ? r->status.reason_size : 4);
            say("the VM stopped (seen by vCPU %d): status %u (1 load failed, 2 exited, 3 crashed), type %u, reason %#x", id,
                r->status.status, r->status.type, reason);
            end_reason = r->status.status == 2 ? 0 : -1;
            break;
        } else {
            say("unknown exit %u on vCPU %d", r->exit_reason, id);
            end_reason = -1;
            break;
        }
    }
    stop_req = 1;
    pthread_mutex_lock(&kill_mu);
    vcpu_alive[id] = 0;
    for (int i = 0; i < ncpu; i++)
        if (i != id && vcpu_alive[i]) pthread_kill(vcpu_tid[i], SIGUSR1);
    pthread_mutex_unlock(&kill_mu);
    return NULL;
}

/* From a signal handler (the app's Stop): no lock, a flag and a kick to each vCPU still running. */
void hv_droidvm_stop(void) {
    stop_req = 1;
    for (int i = 0; i < ncpu; i++)
        if (vcpu_alive[i] && !pthread_equal(vcpu_tid[i], pthread_self())) pthread_kill(vcpu_tid[i], SIGUSR1);
}

/* ---- the run ---- */

static int read_file(const char *path, uint8_t *to, uint64_t cap, uint64_t *len) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { say("%s: %s", path, strerror(errno)); return -1; }
    struct stat st;
    fstat(fd, &st);
    if ((uint64_t)st.st_size > cap) { say("%s is too big (%lld bytes)", path, (long long)st.st_size); close(fd); return -1; }
    uint64_t done = 0;
    while (done < (uint64_t)st.st_size) {
        ssize_t r = read(fd, to + done, (size_t)((uint64_t)st.st_size - done));
        if (r <= 0) { close(fd); return -1; }
        done += (uint64_t)r;
    }
    close(fd);
    *len = done;
    return 0;
}

static int machine_run(const HvDroidvmConfig *cfg);
int hv_droidvm_run(const HvDroidvmConfig *cfg) {
    int rc = machine_run(cfg);
    tail_take();
    return rc;
}
static int machine_run(const HvDroidvmConfig *cfg) {
    ncpu = cfg->ncpus < 1 ? 1 : cfg->ncpus > MAX_CPUS ? MAX_CPUS : cfg->ncpus;
    uint64_t ram = ram_fit((cfg->ram_mb ? cfg->ram_mb : 5120) << 20), have = 0;
    /* The memory reserved at boot, as the Mac's: a machine asked to be bigger gets what is there. */
    int reserve = reserve_get(&have);
    if (reserve >= 0 && have < (1ull << 30)) { close(reserve); reserve = -1; }
    if (reserve >= 0 && ram - (WINDOW_PA - RAM_BASE) > have) ram = ram_fit(have);
    win_size = ram - (WINDOW_PA - RAM_BASE);
    for (int i = 0; i < NSPI; i++) irq_fd[i] = -1;
    for (int i = 0; i < MAX_CPUS; i++) vcpu_fd[i] = -1;
    say("the iPadOS machine (experimental): %d CPUs, %llu MB of RAM, from %s", ncpu, (unsigned long long)(ram >> 20), cfg->dir);

    /* The disks first: nothing is started for a folder that is not complete. Read-only disks, then the Data store
       (DarwinBoot names the first writable disk the Data store), then the payload's FAT disk for the firmware. */
    if (make_data_store(cfg->dir, cfg->data_gb ? cfg->data_gb : 16) != 0) return -1;
    if (blk_open(&vdev[0], 0, cfg->dir, "os.img", 1) || blk_open(&vdev[1], 1, cfg->dir, "systemos.img", 1) ||
        blk_open(&vdev[2], 2, cfg->dir, "data-store.img", 0) || blk_open(&vdev[3], 3, cfg->dir, "droidvm-disk.img", 1)) {
        say("the folder is missing one of the release's files: see Install iPadOS in the app");
        return -1;
    }
    conf_read(&vdev[3], ram);
    if (cfg->screen_w >= 320 && cfg->screen_w <= 4095 && cfg->screen_h >= 320 && cfg->screen_h <= 4095)
        screen_w = (uint32_t)cfg->screen_w & ~7u, screen_h = (uint32_t)cfg->screen_h & ~1u;
    if (gpu_open()) { say("the screen's thread did not start"); return -1; }
    input_open();
    say("screen: %ux%u offered; touch screen and keyboard", screen_w, screen_h);
    for (int i = KEY_SLOT + 1; i < NVIRTIO; i++) vdev[i].slot = i; /* present in the tree, no device yet (device ID 0) */
    if (net_open() == 0) say("network: the tablet's connection, shared as with the Mac (DHCP)");
    else say("network: not started; iPadOS runs without it");

    int gs = open("/dev/gunyah_share", O_RDWR | O_CLOEXEC);
    if (gs < 0) { say("/dev/gunyah_share: %s (the henge-gunyah Magisk module loads DroidVM's gunyah-host-share)", strerror(errno)); return -1; }
    int dev = open("/dev/gunyah", O_RDWR | O_CLOEXEC);
    if (dev < 0) { say("/dev/gunyah: %s (it needs root)", strerror(errno)); return -1; }

    if (reserve >= 0) say("%llu MB of RAM from the %llu MB reserved for Gunyah", (unsigned long long)(win_size >> 20), (unsigned long long)(have >> 20));
    else say("preparing %llu MB of RAM (none is reserved for Gunyah)", (unsigned long long)(win_size >> 20));
    int ram_fd = -1;
    tail_give(reserve, win_size, have);
    win = map_ram(win_size, reserve, cfg->gpu_create && cfg->gpu_mmio ? &ram_fd : NULL);
    if (!win) return -1;
    uint64_t nch = win_size >> 21;
    uint8_t *kind = calloc(nch, 1);
    if (!kind || ram_ready(kind, nch) != 0) { free(kind); return -1; }
    if (ram_fd >= 0) {
        if (cfg->gpu_create(WINDOW_PA, win_size, ram_fd, pvg_raise)) pvg_mmio = cfg->gpu_mmio;
        else close(ram_fd);
        say("3D graphics: %s", pvg_mmio ? "on (Apple's paravirtual GPU)" : "off; the iPad draws in software");
    }
    char path[1100];
    uint64_t fw_len = 0;
    snprintf(path, sizeof path, "%s/edk2-gunyah.fd", cfg->dir);
    if (read_file(path, win, 64ull << 20, &fw_len) != 0) { say("the UEFI firmware (edk2-gunyah.fd) could not be read"); return -1; }
    say("UEFI firmware: %llu KB at %#llx", (unsigned long long)(fw_len >> 10), (unsigned long long)WINDOW_PA);

    /* Again: the app's GPU maps the RAM too since, and Android moves pages (0.3.138: 348 MB fell into 4 KB ones). */
    if (ram_ready(kind, nch) != 0) { free(kind); return -1; }
    clean_window();
    if (vm_start(dev, fw_len, ram, 0) != 0) {
        if (vm_start(dev, fw_len, ram, 1) == 0) {
            say("without the devices in its tree the VM starts: one of them is what Gunyah refuses");
            vm_drop();
        } else say("without the devices in its tree the VM is refused too");
        free(kind);
        return -1;
    }
    say("the VM started: sharing its RAM");

    /* The window, shared into the running VM in pieces (2 MB pages up to 256 MB, 4 KB pages up to 8 MB), each piece's
       handle in the hand-over page for the shim; "ready" last. */
    int pieces = 0;
    for (uint64_t done = 0; done < win_size; pieces++) {
        if (pieces == MAX_PIECES) { say("the RAM needs more than %d pieces (too much of it in 4 KB pages)", MAX_PIECES); free(kind); return -1; }
        uint64_t c = done >> 21;
        int k = c < nch ? kind[c] : 0;
        uint64_t cap = k ? SHARE_CHUNK : SMALL_CHUNK, n = 0;
        while (done + n < win_size && n < cap && ((done + n) >> 21) < nch && kind[(done + n) >> 21] == k) n += 2u << 20;
        if (!n || done + n > win_size) n = win_size - done < cap ? win_size - done : cap;
        struct ghsm_share_blob sb = {.vm_fd = vm_fd, .label = 0x4000u + (uint32_t)pieces, .flags = GH_MEM_R | GH_MEM_W | GH_MEM_X,
                                     .guest_phys_addr = WINDOW_PA + done, .memory_size = n, .userspace_addr = (uintptr_t)win + done};
        if (ioctl(gs, GHSM_SHARE_BLOB, &sb) < 0) {
            say("sharing the RAM at %#llx: %s (after %d pieces)", (unsigned long long)(WINDOW_PA + done), strerror(errno), pieces);
            free(kind);
            hv_droidvm_stop();
            return -1;
        }
        handoff[16 + 3 * pieces] = sb.mem_handle, handoff[17 + 3 * pieces] = WINDOW_PA + done, handoff[18 + 3 * pieces] = n;
        done += n;
    }
    free(kind);
    handoff[0] = 0x4441504945474e48ull; /* "HNGEIPAD" */
    handoff[2] = (uint64_t)pieces;
    handoff[3] = WINDOW_PA;
    handoff[4] = win_size;
    __atomic_store_n(&handoff[1], 1, __ATOMIC_RELEASE);
    say("RAM shared as %d pieces; the shim accepts them", pieces);

    long sz = ioctl(vcpu_fd[0], GH_VCPU_MMAP_SIZE, 0);
    if (sz < 0) sz = ioctl(dev, GH_VCPU_MMAP_SIZE, 0);
    if (sz <= 0) { say("asking the vCPU's run area size: %s", strerror(errno)); return -1; }
    for (int i = 0; i < ncpu; i++) {
        run[i] = mmap(NULL, (size_t)sz, PROT_READ | PROT_WRITE, MAP_SHARED, vcpu_fd[i], 0);
        if (run[i] == MAP_FAILED) { say("mapping a vCPU's run area: %s", strerror(errno)); return -1; }
    }
    struct sigaction sa = {.sa_handler = on_sigusr}; /* no SA_RESTART: a stop breaks GH_VCPU_RUN */
    sigaction(SIGUSR1, &sa, NULL);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 4u << 20);
    pthread_mutex_lock(&kill_mu);
    for (int i = 0; i < ncpu; i++)
        if (pthread_create(&vcpu_tid[i], &attr, vcpu_thread, (void *)(intptr_t)i) == 0) vcpu_alive[i] = 1;
    pthread_mutex_unlock(&kill_mu);
    /* The engine's own pages stay out of swap, locked as they are touched (host/gunyah.c 0.3.128). */
    if (mlockall(1 | 2 | 4 /* MCL_CURRENT | MCL_FUTURE | MCL_ONFAULT */) != 0) say("the engine's memory may be swapped: %s", strerror(errno));
    pthread_t kicker, memory;
    int kicking = pthread_create(&kicker, &attr, kick_thread, NULL) == 0;
    int watching = pthread_create(&memory, &attr, memory_thread, NULL) == 0;
    say("running: the shim, then the UEFI firmware, UniXNU and DarwinBoot, then the kernel");
    for (int i = 0; i < ncpu; i++) pthread_join(vcpu_tid[i], NULL);
    if (kicking) pthread_join(kicker, NULL);
    if (watching) pthread_join(memory, NULL);
    hv_net_detach();
    for (int i = 0; i < NVIRTIO; i++)
        if (vdev[i].device_id && !vdev[i].readonly) fdatasync(vdev[i].fd);
    say("the machine stopped (%s)", end_reason == 0 ? "powered off or stopped" : "an error: see above");
    if (shim_rep[0] != 5) say("the boot shim did not reach the firmware (its last phase: %s)", phase_name(shim_rep[0]));
    return end_reason;
}
