#include "vmapple.h"
#include "pvg_lite.h"
#include "sysreg.h"

/* The paravirtual GPU run by the host instead of pvg_lite: 1 if it took the device. Android's pvg_reims.c
   defines it; elsewhere this default leaves the GPU to pvg_lite. */
__attribute__((weak)) int hv_pvg_external_create(HvMachine *m, HvGic *gic, uint64_t gfx_pa, uint64_t iosfc_pa, int gfx_irq,
                                                 int iosfc_irq) {
    (void)m, (void)gic, (void)gfx_pa, (void)iosfc_pa, (void)gfx_irq, (void)iosfc_irq;
    return 0;
}

/* A second, independent paravirtual-GPU host (Graphics: applegfx; android/pvg_applegfx.c, libapplegfx-vulkan):
   tried before reims so neither path is the only one. Each create gates on its own HV_GPU_* variable and
   returns 0 when it is not the chosen backend or is not built into this engine, so the chain falls through
   applegfx -> reims -> pvg_lite. */
__attribute__((weak)) int hv_pvg_applegfx_create(HvMachine *m, HvGic *gic, uint64_t gfx_pa, uint64_t iosfc_pa, int gfx_irq,
                                                 int iosfc_irq) {
    (void)m, (void)gic, (void)gfx_pa, (void)iosfc_pa, (void)gfx_irq, (void)iosfc_irq;
    return 0;
}

/* Graphics: rgfx: today's reims-vgpu's PCI GPU, in the app (android/pvg_reims.c); 1 if it is on the bus. */
__attribute__((weak)) int hv_rgfx_external_create(HvMachine *m, HvGic *gic, HvPcie *pcie) {
    (void)m, (void)gic, (void)pcie;
    return 0;
}

#include <errno.h>
#ifdef __linux__
#include "plat_linux.h"
#include <stddef.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#else
#include <mach/mach.h>
#include <mach/mach_error.h>
#include <mach/vm_map.h>
#endif
#include <pthread.h>
#include <pthread/qos.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <time.h>

#include "timer.h"

#define ROM_SIZE 0x00100000ull

uint64_t hv_vmapple_mem = VMAPPLE_MEM_VZ;
static int ambrosia;
void hv_vmapple_set_ambrosia(int on) {
    ambrosia = on != 0;
    hv_vmapple_mem = ambrosia ? VMAPPLE_MEM_AMBROSIA : VMAPPLE_MEM_VZ;
}
int hv_vmapple_ambrosia(void) { return ambrosia; }

/* pvpanic (MMIO): reads give the events supported, as QEMU's default
   (panicked, crash loaded); a write reports one. */
static uint64_t pvpanic_read(void *opaque, uint64_t off, unsigned size) {
    (void)opaque, (void)off, (void)size;
    return 3;
}

static void pvpanic_write(void *opaque, uint64_t off, uint64_t v, unsigned size) {
    (void)off, (void)size;
    HvVmapple *b = opaque;
    b->panic_events = v;
    fprintf(stderr, "hengevm: guest reported a panic (pvpanic event %llx)\n", (unsigned long long)v);
    /* The panic text, wherever the kernel formatted it (pram is not always
       where the log ends up, e.g. in the restore OS). */
    const char key[] = "panic(cpu ";
    for (uint8_t *p = b->ram, *end = b->ram + b->ram_size; p && p < end;) {
        p = memmem(p, (size_t)(end - p), key, sizeof key - 1);
        if (!p) break;
        size_t n = 0;
        while (p + n < end && n < 3000 && (p[n] == '\n' || p[n] == '\t' || (p[n] >= 32 && p[n] < 127))) n++;
        if (n > 80) {
            /* The log goes on past NULs (backtrace, kexts): print what reads as text, run by run. Runs
               shorter than a dozen characters are the memory beyond the log, whose stray printable bytes
               showed in the app's Log as lines of "/9// //9/": they count as gap, not text, and 512 bytes
               of gap end the dump. */
            char out[6001];
            size_t k = 0, gap = 0;
            for (size_t i = 0; i < 6000 && p + i < end && k < 6000;) {
                size_t run = 0;
                while (p + i + run < end && i + run < 6000 &&
                       (p[i + run] == '\n' || p[i + run] == '\t' || (p[i + run] >= 32 && p[i + run] < 127))) run++;
                if (run == 0 || (i && run < 12)) {
                    gap += run ? run : 1;
                    if (gap > 512) break;
                    i += run ? run : 1;
                    continue;
                }
                if (k && out[k - 1] != '\n') out[k++] = '\n';
                size_t take = run < 6000 - k ? run : 6000 - k;
                memcpy(out + k, p + i, take), k += take;
                i += run, gap = 0;
            }
            out[k] = 0;
            fprintf(stderr, "hengevm: panic text at PA %llx:\n%s\n", (unsigned long long)(VMAPPLE_MEM + (uint64_t)(p - b->ram)), out);
            break;
        }
        p += sizeof key - 1;
    }
    if (v & 1) hv_machine_halt(b->m, HV_HALT_PANIC);
}

/* Not in QEMU's vmapple, which targets macOS 12 guests. iBootStage2 (Sequoia)
   reads 0x30240040 and uses its PL031 driver ("pl031-rtc") if the value is
   0xf001, or an Apple virtual RTC ("avp-rtc") otherwise. HengeVM has a PL031,
   so it answers 0xf001. The kernel's AppleVirtualPlatformRTC uses the same
   window: +0 is a 64-bit microsecond counter, and wall time is the counter
   plus an offset the driver keeps in NVRAM ("AvpRtc", absent until the guest
   sets the clock), so the counter is Unix time in microseconds. +0x18 bit 0
   enables it, +0x20 is the interrupt control and +0x38 the alarm; they are
   plain storage here (the driver arms no alarm). Anything else is logged. */
static uint64_t rtc_select_read(void *opaque, uint64_t off, unsigned size) {
    HvVmapple *b = opaque;
    if (off == 0x40) return 0xf001;
    if (off < 0x40 && !(off & 7) && off) return b->avp_rtc[off / 8];
    if (off == 0 || off == 4) {
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        uint64_t us = (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000;
        return off ? us >> 32 : size == 4 ? (uint32_t)us : us;
    }
    if (b->m->log) fprintf(stderr, "hengevm: read of unknown register 0x%llx+%llx (size %u)\n",
                           (unsigned long long)VMAPPLE_RTC_SELECT, (unsigned long long)off, size);
    return 0;
}

static void rtc_select_write(void *opaque, uint64_t off, uint64_t v, unsigned size) {
    HvVmapple *b = opaque;
    if (off && off < 0x40 && !(off & 7)) {
        b->avp_rtc[off / 8] = v;
        return;
    }
    if (b->m->log) fprintf(stderr, "hengevm: write of unknown register 0x%llx+%llx = %llx (size %u)\n",
                           (unsigned long long)VMAPPLE_RTC_SELECT, (unsigned long long)off, (unsigned long long)v, size);
}

/* macOS 27's virtual Mac (device tree: avp-ctrr at arm-io +0x20260000, avp-sealed-registers at +0x20270000).
   iBEC (mBoot-20457) reads an information block from avp-ctrr before it locks the kernel's text, and panics
   (4962211b03d706d:203) on a machine without one:
     +0x00 magic 'ctrr' (0x63747272)   +0x04 version 1   +0x0c must be > 7   +0x10 must be < 15
     +0x20, +0x28 the physical range the locked regions must lie in   +0x50, +0x70 must be 7
   then programs region registers (+0x40.., +0xc0.., +0xd0). Nothing is enforced here: both devices are
   plain registers that keep what is written, which is all the firmware can see of them. HV_AVP_LOG logs them. */
typedef struct {
    const char *name;
    int log;
    uint8_t regs[0x10000];
} AvpRegs;

static uint64_t avp_regs_read(void *opaque, uint64_t off, unsigned size) {
    AvpRegs *r = opaque;
    uint64_t v = 0;
    if (off + size <= sizeof r->regs) memcpy(&v, r->regs + off, size);
    if (r->log) fprintf(stderr, "hengevm: %s read +%llx (size %u) = %llx\n", r->name, (unsigned long long)off, size,
                        (unsigned long long)v);
    return v;
}

static void avp_regs_write(void *opaque, uint64_t off, uint64_t v, unsigned size) {
    AvpRegs *r = opaque;
    if (off + size <= sizeof r->regs) memcpy(r->regs + off, &v, size);
    if (r->log) fprintf(stderr, "hengevm: %s write +%llx (size %u) = %llx\n", r->name, (unsigned long long)off, size,
                        (unsigned long long)v);
}

static void avp_put(AvpRegs *r, uint64_t off, uint64_t v, unsigned size) { memcpy(r->regs + off, &v, size); }

static void avp_regs_create(HvVmapple *b, uint64_t ram_size) {
    HvMachine *m = b->m;
    AvpRegs *ctrr = calloc(1, sizeof *ctrr), *sealed = calloc(1, sizeof *sealed);
    b->ctrr = ctrr, b->sealed = sealed;
    ctrr->name = "avp-ctrr", sealed->name = "avp-sealed-registers";
    ctrr->log = sealed->log = getenv("HV_AVP_LOG") != NULL;
    avp_put(ctrr, 0x00, 0x63747272, 4);
    avp_put(ctrr, 0x04, 1, 4);
    avp_put(ctrr, 0x0c, 14, 4);
    avp_put(ctrr, 0x10, 14, 4);
    avp_put(ctrr, 0x20, VMAPPLE_MEM, 8);
    avp_put(ctrr, 0x28, VMAPPLE_MEM + ram_size, 8);
    avp_put(ctrr, 0x50, 7, 8);
    avp_put(ctrr, 0x70, 7, 8);
    hv_machine_add_mmio(m, VMAPPLE_CTRR, sizeof ctrr->regs, ctrr, avp_regs_read, avp_regs_write, "avp-ctrr");
    hv_machine_add_mmio(m, VMAPPLE_SEALED, sizeof sealed->regs, sealed, avp_regs_read, avp_regs_write, "avp-sealed-registers");
}

/* The guest's device tree gives the GIC a third region (gic,vmapple1), and
   the kernel's AppleVirtualPlatformPCIEMSIController asserts that the type
   register at +0x8 has bit 31 ("valid") set. It splits the rest into two
   13-bit fields and uses +0x40 as the doorbell: an MSI frame in the style of
   GICv2m, so it follows that layout: base INTID in bits 28..16, count in bits
   12..0, and a write of an INTID to +0x40 makes it pending. */
static uint64_t gic_msi_read(void *opaque, uint64_t off, unsigned size) {
    HvVmapple *b = opaque;
    if (off == 0x8) return 1u << 31 | (uint32_t)VMAPPLE_MSI_BASE << 16 | VMAPPLE_MSI_COUNT;
    if (b->m->log) fprintf(stderr, "hengevm: gic msi frame read +%llx (size %u)\n", (unsigned long long)off, size);
    return 0;
}

static void gic_msi_write(void *opaque, uint64_t off, uint64_t v, unsigned size) {
    HvVmapple *b = opaque;
    if (off == 0x40) {
        if (v >= VMAPPLE_MSI_BASE && v < VMAPPLE_MSI_BASE + VMAPPLE_MSI_COUNT) hv_gicv3_pend(b->gic, (int)v);
        else if (b->m->log) fprintf(stderr, "hengevm: msi doorbell for INTID %llu outside the frame\n", (unsigned long long)v);
        return;
    }
    if (b->m->log) fprintf(stderr, "hengevm: gic msi frame write +%llx = %llx (size %u)\n", (unsigned long long)off,
                           (unsigned long long)v, size);
}

/* Guest RAM the memory limit does not count: asking the kernel to leave these
   pages out of this process's footprint. It allows that once a debugger has
   been attached, which is how an iOS app gets to use JIT at all. Returns NULL
   if it is refused. In pieces, as one memory entry has a size limit. */
#ifdef __linux__
static uint8_t *alloc_no_footprint(uint64_t size) { (void)size; return NULL; } /* no ledger on Linux: anonymous or file RAM below */
#else
extern kern_return_t mach_memory_entry_ownership(mach_port_t entry, task_t owner, int ledger_tag, int ledger_flags);

static uint8_t *alloc_no_footprint(uint64_t size) {
    enum { CHUNK = 128u << 20, MAP_MEM_LEDGER_TAGGED_ = 0x002000, MAP_MEM_NAMED_CREATE_ = 0x020000, LEDGER_TAG_DEFAULT = 1, LEDGER_NO_FOOTPRINT = 1 };
    vm_address_t base = 0;
    if (vm_allocate(mach_task_self(), &base, size, VM_FLAGS_ANYWHERE) != KERN_SUCCESS) return NULL;
    for (uint64_t off = 0; off < size; off += CHUNK) {
        uint64_t len = size - off < CHUNK ? size - off : CHUNK;
        memory_object_size_t got = len;
        mach_port_t entry = MACH_PORT_NULL;
        kern_return_t kr = mach_make_memory_entry_64(mach_task_self(), &got, 0, MAP_MEM_NAMED_CREATE_ | MAP_MEM_LEDGER_TAGGED_ | VM_PROT_READ | VM_PROT_WRITE, &entry, MACH_PORT_NULL);
        if (kr == KERN_SUCCESS) kr = mach_memory_entry_ownership(entry, TASK_NULL, LEDGER_TAG_DEFAULT, LEDGER_NO_FOOTPRINT);
        if (kr == KERN_SUCCESS) {
            vm_address_t to = base + off;
            kr = vm_map(mach_task_self(), &to, len, 0, VM_FLAGS_OVERWRITE, entry, 0, FALSE, VM_PROT_READ | VM_PROT_WRITE, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
        }
        if (entry != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), entry);
        if (kr != KERN_SUCCESS) {
            fprintf(stderr, "hengevm: guest RAM outside the footprint refused: %s\n", mach_error_string(kr));
            vm_deallocate(mach_task_self(), base, size);
            return NULL;
        }
    }
    fprintf(stderr, "hengevm: guest RAM (%llu MB) is outside the footprint\n", (unsigned long long)(size >> 20));
    return (uint8_t *)base;
}

#endif

/* A mapped file's page is slow to touch the first time and as fast as any other
   afterwards, so a background thread gets there before the guest does. Adding
   zero dirties the page without changing it, whatever the guest has written. */
/* An Apple register block's bytes (64 KB), for saving the machine. */
uint8_t *hv_vmapple_avp_regs(void *avp) { return avp ? ((AvpRegs *)avp)->regs : NULL; }

struct PrefaultArgs {
    uint8_t *ram;
    uint64_t size;
};

static void *prefault_thread(void *arg) {
    struct PrefaultArgs a = *(struct PrefaultArgs *)arg;
    free(arg);
    pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (uint64_t off = 0; off < a.size; off += 0x4000) __atomic_fetch_add((volatile uint64_t *)(a.ram + off), 0, __ATOMIC_RELAXED);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fprintf(stderr, "hengevm: guest RAM file ready in %.1f s\n", (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-9);
    return NULL;
}

static uint64_t tick_locked(HvMachine *m, HvCpu *cpu) {
    HvVmapple *b = m->tick_opaque;
    uint64_t deadline = hv_timer_update(b->gic, cpu);
    if (cpu->index != 0) return deadline; /* the others only have their own timers to look after */
    hv_pl031_tick(b->rtc);
    if (b->poll) b->poll();
    if (b->pvg) hv_pvg_lite_poll(b->pvg);
    hv_virtio_blk_poll(b->root_blk);
    hv_virtio_blk_poll(b->aux_blk);
    hv_xhci_poll(b->usb);
    hv_virtio_input_poll(b->keyboard);
    hv_virtio_input_poll(b->mouse);
    hv_virtio_snd_poll(b->snd);
    hv_virtio_usb_poll(b->vusb);
    hv_virtio_balloon_poll(b->balloon);
    hv_bdif_poll(b->bdif);
    return deadline; /* every GIC state change already updated the CPU's lines */
}

/* Devices and the GIC are shared by the CPUs: one at a time. */
static uint64_t tick(HvMachine *m, HvCpu *cpu) {
    if (cpu->index != 0) return hv_timer_update(((HvVmapple *)m->tick_opaque)->gic, cpu); /* its own timer: the GIC's lock only */
    hv_dev_lock(m);
    uint64_t deadline = tick_locked(m, cpu);
    hv_dev_unlock(m);
    return deadline;
}

#ifdef __linux__
/* One number of /proc/meminfo in MB (-1: not there). */
static long long meminfo_mb(const char *key) {
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[160];
    long long v = -1, kb;
    size_t n = strlen(key);
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, key, n) && line[n] == ':' && sscanf(line + n + 1, "%lld", &kb) == 1) { v = kb >> 10; break; }
    fclose(f);
    return v;
}

/* HV_RAM_THP=2: touch the guest's RAM in order, 32 MB at a call, so the kernel hands out its huge pages while
   memory still has them (hv_vmapple_create). MADV_POPULATE_WRITE (Linux 5.14) takes the pages as a write
   fault would and changes no byte; a kernel without it ends the walk at the first call.

   It stops where the tablet has no memory left to give without swapping (0.3.53). On the tablet (2026-11-12,
   build 57) the walk took all 4096 MB in 2.7 s with about 1 GB available, and 14 to 18 MB of it ended up
   huge. The likely reason (not measured): past what was free, each page it took pushed another out to swap (a
   zero page costs zram nothing, which would explain the speed), and a page that comes back from swap comes
   back small. Touching ahead can only help for memory the tablet has; the rest is taken as the Mac touches
   it, huge where a 2 MB piece is free then. */
static void *ram_populate(void *arg) {
    struct { uint8_t *at; uint64_t size; } *all = arg;
    const uint64_t step = 32ull << 20;
    const long long floor_mb = 768;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    uint64_t done = 0;
    long long left = -1;
    const char *why = "all of it";
    for (; done < all->size; done += step) {
        left = meminfo_mb("MemAvailable");
        if (left >= 0 && left < floor_mb) { why = "the tablet has no more to give without swapping"; break; }
        uint64_t n = all->size - done < step ? all->size - done : step;
        if (madvise(all->at + done, n, 23 /* MADV_POPULATE_WRITE */) != 0) {
            fprintf(stderr, "hengevm: guest RAM touched ahead: stopped at %llu MB (%s)\n", (unsigned long long)(done >> 20), strerror(errno));
            return NULL;
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    fprintf(stderr, "hengevm: guest RAM touched ahead: %llu of %llu MB in %.1f s (%s; %lld MB of the tablet's memory still available, "
                    "%lld MB of shared memory in huge pages)\n",
            (unsigned long long)(done >> 20), (unsigned long long)(all->size >> 20),
            (double)(t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9, why, meminfo_mb("MemAvailable"), meminfo_mb("ShmemHugePages"));
    return NULL;
}

/* The RAM file mapped on a 2 MB boundary: the kernel maps a huge page of a file whole only where the mapping
   and the file agree on where 2 MB pieces start. It places such a mapping there itself while huge pages for
   shared memory are on; this does not depend on that. MAP_FAILED: the caller maps it plainly. */
static uint8_t *map_on_2mb(int fd, uint64_t size) {
    const uint64_t align = 2ull << 20;
    uint8_t *reserved = mmap(NULL, size + align, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (reserved == MAP_FAILED) return MAP_FAILED;
    uint8_t *at = (uint8_t *)(((uintptr_t)reserved + align - 1) & ~(uintptr_t)(align - 1));
    uint8_t *ram = mmap(at, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (ram == MAP_FAILED) { munmap(reserved, size + align); return MAP_FAILED; }
    if (at > reserved) munmap(reserved, (size_t)(at - reserved));
    uint8_t *end = at + size, *reserved_end = reserved + size + align;
    if (reserved_end > end) munmap(end, (size_t)(reserved_end - end));
    return ram;
}

/* HV_RAM_RESERVE (the Gunyah engine, which runs as root): the Mac's RAM from henge-reserve (android/tools/
   henge_reserve.c), which took it in 2 MB pages at boot and keeps it pinned. Its memfd over the abstract socket
   @henge-gunyah-ram; -1 when it does not run or holds less than the Mac needs. */
static int reserve_get(uint64_t need, uint64_t *huge_mb, uint64_t *have) {
    int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    static const char name[] = "henge-gunyah-ram";
    memcpy(a.sun_path + 1, name, sizeof name - 1);
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + sizeof name);
    if (s < 0 || connect(s, (struct sockaddr *)&a, len) < 0) {
        if (s >= 0) close(s);
        return -1;
    }
    (void)!write(s, "get\n", 4);
    char reply[128] = {0}, ctl[CMSG_SPACE(sizeof(int))];
    struct iovec io = {.iov_base = reply, .iov_len = sizeof reply - 1};
    struct msghdr m = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl};
    ssize_t n = recvmsg(s, &m, MSG_CMSG_CLOEXEC);
    close(s);
    int fd = -1;
    for (struct cmsghdr *c = n > 0 ? CMSG_FIRSTHDR(&m) : NULL; c; c = CMSG_NXTHDR(&m, c))
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(c), sizeof fd);
    unsigned long long size = 0, huge = 0;
    if (fd < 0 || sscanf(reply, "ok %llu %llu", &size, &huge) != 2) { if (fd >= 0) close(fd); return -1; }
    if (size < need) {
        fprintf(stderr, "hengevm: the reserved memory is %llu MB, less than the Mac's %llu: not used (reserve more, or "
                        "lower the RAM setting)\n", size >> 20, (unsigned long long)(need >> 20));
        close(fd);
        return -1;
    }
    *huge_mb = huge;
    *have = size;
    return fd;
}
#endif

int hv_vmapple_create(HvVmapple *b, HvMachine *m, HvCpu *cpu, uint64_t ram_size, HvDisk *root, HvDisk *aux,
                      const HvCfgParams *cfg, const uint8_t mac[6]) {
    memset(b, 0, sizeof *b);
    b->ram_fd = -1;
    b->m = m;
    b->cpu = cpu;
    b->ncpus = cfg->nr_cpus ? (int)cfg->nr_cpus : 1;
    if (b->ncpus > HV_MAX_CPUS) b->ncpus = HV_MAX_CPUS;
    b->ram_size = ram_size;
    /* HV_RAM_FILE: guest RAM in a file. iOS's memory limit counts anonymous
       pages and not pages of a mapped file, which it can also write out and
       drop by itself, so the guest can have more RAM than the app may hold.
       The file is unlinked at once and goes away with the process. */
    const char *ram_file = getenv("HV_RAM_FILE");
    b->ram = MAP_FAILED;
    if (!getenv("HV_RAM_NO_LEDGER")) {
        uint8_t *free_of_footprint = alloc_no_footprint(ram_size);
        if (free_of_footprint) b->ram = free_of_footprint;
    }
#ifdef __linux__
    /* HV_RAM_MEMFD (Android): guest RAM in memory the kernel never writes to storage (a memfd), still a file
       another process can map: its name for them is /proc/<this pid>/fd/<n>, which HV_RAM_FILE becomes. A
       regular file on the tablet's flash is written back by the kernel for as long as the guest writes its
       RAM, which is always: gigabytes of flash writes an hour, a write-protection fault on every page after
       each writeback, and the guest's CPUs held back whenever the dirty pages outrun the flash. (Linux has no
       per-app memory ledger to dodge, which is what the file is for on iOS.) No prefault: memory is taken as
       the guest touches it. */
    if (b->ram == MAP_FAILED && getenv("HV_RAM_RESERVE")) {
        uint64_t huge = 0, have = 0;
        int fd = reserve_get(ram_size, &huge, &have);
        /* 0.3.136, Ambrosia: Gunyah's GPU memory test takes 256 MB (HV_GUNYAH_GPU_TEST_MB) of the reserve past the
           Mac's RAM. A reserve no bigger than the RAM (as taken at boot before 0.3.135) gives the Mac 256 MB less for
           this run, so no new reserve is needed. Only above 2304 MB: Ambrosia puts its ramdisk at +2 GiB. */
        /* Graphics: rgfx (HV_GPU_RGFX=1): the room is today's runtime's GPU region, 1024 MB (android/pvg_reims.c). */
        const char *te = getenv("HV_GUNYAH_GPU_TEST_MB"), *rg = getenv("HV_GPU_RGFX");
        int rgfx = rg && *rg == '1';
        uint64_t test = rgfx ? 1024ull << 20 : ambrosia ? (te && *te ? strtoull(te, NULL, 10) : 256) << 20 : 0, two = 2ull << 20;
        if (fd >= 0 && test && have < ram_size + test && have >= test + (2304ull << 20)) {
            uint64_t less = (have - test) & ~(two - 1);
            if (less < ram_size) {
                fprintf(stderr, rgfx ? "hengevm: the reserved memory (%llu MB) has no room past the Mac's RAM for the GPU's 1024 MB: "
                                       "the Mac gets %llu MB this run, not %llu\n"
                                     : "hengevm: the reserved memory (%llu MB) has no room past the Mac's RAM for the GPU memory test: "
                                "the Mac gets %llu MB this run, not %llu\n", (unsigned long long)(have >> 20),
                        (unsigned long long)(less >> 20), (unsigned long long)(ram_size >> 20));
                ram_size = less;
                b->ram_size = ram_size;
            }
        }
        if (fd >= 0) b->ram = map_on_2mb(fd, ram_size);
        if (b->ram != MAP_FAILED) {
            /* 0.3.104: henge-reserve's pages hold the last run's RAM (its kernels, its panics): a Mac starts with
               cleared memory, as the JIT's fresh memfd gives it, so nothing old is mistaken for this boot's. */
            struct timespec t0, t1;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            memset(b->ram, 0, ram_size);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            fprintf(stderr, "hengevm: the reserved memory cleared of the last run's in %lld ms\n",
                    (long long)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000));
            b->ram_fd = fd;
            b->ram_reserved = 1;
            static char name[64], number[16];
            snprintf(name, sizeof name, "/proc/%d/fd/%d", (int)getpid(), fd);
            setenv("HV_RAM_FILE", name, 1);
            snprintf(number, sizeof number, "%d", fd);
            setenv("HV_RAM_FD", number, 1);
            fprintf(stderr, "hengevm: guest RAM (%llu MB) is the memory reserved for Gunyah (%llu MB of it in 2 MB pages, pinned)\n",
                    (unsigned long long)(ram_size >> 20), (unsigned long long)huge);
        } else {
            if (fd >= 0) close(fd);
            fprintf(stderr, "hengevm: no memory reserved for Gunyah (Settings > Gunyah memory); the Mac's RAM is taken now, "
                            "and the hand-over needs it all in 2 MB pages\n");
        }
    }
    if (b->ram == MAP_FAILED && ram_file && *ram_file && getenv("HV_RAM_MEMFD")) {
        /* Sealable, and sealed against shrinking once it has its size: /dev/udmabuf makes dma-bufs only of such
           a memfd's pages, which is how a Vulkan driver gets the Mac's memory in place (android/gpu/REIMS.md). */
        int fd = (int)syscall(SYS_memfd_create, "henge-ram", 2u /* MFD_ALLOW_SEALING */);
        if (fd < 0) fd = (int)syscall(SYS_memfd_create, "henge-ram", 0u);
        if (fd >= 0 && ftruncate(fd, (off_t)ram_size) == 0) {
            if (fcntl(fd, 1033 /* F_ADD_SEALS */, 2 /* F_SEAL_SHRINK */) != 0)
                fprintf(stderr, "hengevm: guest RAM could not be sealed against shrinking (%s): no dma-bufs of it\n", strerror(errno));
            if (getenv("HV_RAM_THP")) b->ram = map_on_2mb(fd, ram_size);
            if (b->ram == MAP_FAILED) b->ram = mmap(NULL, ram_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        }
        if (b->ram != MAP_FAILED) {
            /* The memory balloon (Settings > Give memory back) punches holes in it: a page macOS hands back is
               freed at once, in both processes' mappings and with no copy left in swap. A dma-buf of the pages
               (Zero-copy) pins the pages it holds until it goes, but it goes with the Metal object over them,
               and macOS can give back only pages no object holds (reims-vgpu's dma_buf.rs: "an import goes with
               its buffer"); the next dma-buf is made of the file's pages as they are then. */
            b->ram_fd = fd;
            static char name[64];
            snprintf(name, sizeof name, "/proc/%d/fd/%d", (int)getpid(), fd); /* the fd stays open: it is the name */
            setenv("HV_RAM_FILE", name, 1);
            /* The descriptor itself, for a process that may not open that name (an Android app, whose SELinux
               policy lets it use a tmpfs file it is passed, never open one): android/gpu/ram_fd.h. */
            char number[16];
            snprintf(number, sizeof number, "%d", fd);
            setenv("HV_RAM_FD", number, 1);
            fprintf(stderr, "hengevm: guest RAM (%llu MB) is in memory (%s), not written to storage\n",
                    (unsigned long long)(ram_size >> 20), name);
            /* HV_RAM_THP (Android, Settings > Huge pages; the app sets the kernel's shmem huge pages to
               `advise` with root): 2 MB pages for the Mac's RAM, so the JIT's loads and stores miss the host's
               TLB less. Not on Gunyah, which takes its own memory and resets the tablet on huge pages. */
            if (getenv("HV_RAM_THP")) {
                fprintf(stderr, "hengevm: guest RAM asked for in huge pages: %s (mapped %s a 2 MB boundary)\n",
                        madvise(b->ram, ram_size, MADV_HUGEPAGE) == 0 ? "the kernel took the request" : strerror(errno),
                        (uintptr_t)b->ram & ((2u << 20) - 1) ? "OFF" : "on");
                /* HV_RAM_THP=2 (Settings > Huge pages: Eager): the kernel gives a huge page only where 2 MB of
                   memory lie free together when the page is first touched, and a tablet's memory is cut up
                   more the longer the Mac runs (the tablet, 2026-11-12: 84 MB of 4096 in huge pages). So the
                   RAM is touched now, in order, by a thread of its own while the Mac boots: the same memory
                   the boot takes anyway, taken while whole 2 MB runs are still to be had. */
                if (atoi(getenv("HV_RAM_THP")) >= 2) {
                    static struct { uint8_t *at; uint64_t size; } all;
                    all.at = b->ram, all.size = ram_size;
                    pthread_t t;
                    pthread_attr_t a;
                    pthread_attr_init(&a);
                    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
                    if (pthread_create(&t, &a, ram_populate, &all) != 0)
                        fprintf(stderr, "hengevm: guest RAM is not touched ahead: no thread (%s)\n", strerror(errno));
                    pthread_attr_destroy(&a);
                }
            }
        } else {
            fprintf(stderr, "hengevm: guest RAM in memory failed (%s); a file instead\n", strerror(errno));
            if (fd >= 0) close(fd);
        }
    }
#endif
    if (b->ram == MAP_FAILED && ram_file && *ram_file) {
        int fd = open(ram_file, O_RDWR | O_CREAT | O_TRUNC, 0600);
        if (fd >= 0) {
            /* HV_RAM_KEEP: the Android app's renderer maps the same file (android/gpu/link.h); it
               removes the name once it has the mapping. */
            if (!getenv("HV_RAM_KEEP")) unlink(ram_file);
            if (ftruncate(fd, (off_t)ram_size) == 0)
                b->ram = mmap(NULL, ram_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (b->ram != MAP_FAILED) b->ram_fd = fd; /* the balloon punches holes in it */
            else close(fd);
        }
        if (b->ram == MAP_FAILED) fprintf(stderr, "hengevm: guest RAM file %s failed: %s; using anonymous memory\n", ram_file, strerror(errno));
        else {
            fprintf(stderr, "hengevm: guest RAM (%llu MB) is backed by a file\n", (unsigned long long)(ram_size >> 20));
            if (!getenv("HV_RAM_NO_PREFAULT")) {
                struct PrefaultArgs *a = malloc(sizeof *a);
                a->ram = b->ram, a->size = ram_size;
                if (pthread_create(&b->prefault_thread, NULL, prefault_thread, a) == 0) b->prefault_started = 1;
                else free(a);
            }
        }
    }
    if (b->ram == MAP_FAILED) b->ram = mmap(NULL, ram_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (b->ram == MAP_FAILED) return -1;
    b->rom = mmap(NULL, ROM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (b->rom == MAP_FAILED) return -1;
    /* QEMU maps the firmware as RAM, and so do we. */
    hv_machine_add_ram(m, VMAPPLE_FIRMWARE, ROM_SIZE, b->rom, 0);
    hv_machine_add_ram(m, VMAPPLE_MEM, ram_size, b->ram, 0);

    b->gic = hv_gicv3_create(m, VMAPPLE_GIC_DIST, VMAPPLE_GIC_REDIST);
    hv_machine_add_mmio(m, VMAPPLE_GIC_MSI, 0x10000, b, gic_msi_read, gic_msi_write, "gic-msi");
    b->uart = hv_pl011_create(m, b->gic, VMAPPLE_UART, 32 + VMAPPLE_IRQ_UART);
    b->rtc = hv_pl031_create(m, b->gic, VMAPPLE_RTC, 32 + VMAPPLE_IRQ_RTC);
    b->gpio = hv_pl061_create(m, b->gic, VMAPPLE_GPIO, 32 + VMAPPLE_IRQ_GPIO);
    b->bdif = hv_bdif_create(m, VMAPPLE_BDOOR, root, aux);
    b->aes = hv_aes_create(m, b->gic, VMAPPLE_AES_1, VMAPPLE_AES_2, 32 + VMAPPLE_IRQ_AES);
    hv_machine_add_mmio(m, VMAPPLE_PVPANIC, 2, b, pvpanic_read, pvpanic_write, "pvpanic");
    /* HV_NO_GPU (experiment): no paravirtual GPU. Its registers read as zero and ignore writes, so
       macOS's driver finds no device instead of faulting, and macOS may fall back to the plain framebuffer. */
    /* 0.3.137: Henge's Ambrosia keeps the gfx and iosurface-mapper nodes (android/ambrosia/build.sh), so the GPU
       device is the same as on Apple's boot. */
    if (getenv("HV_NO_GPU")) {
        hv_machine_add_mmio(m, VMAPPLE_GFX, 0x10000, NULL, NULL, NULL, "gfx-absent");
        hv_machine_add_mmio(m, VMAPPLE_IOSFC, 0x10000, NULL, NULL, NULL, "iosurface-absent");
    } else {
        /* A host may run the whole device elsewhere: applegfx (libapplegfx-vulkan) or reims (reims-vgpu),
           each gated by its own HV_GPU_* variable. The first that takes the device wins; else pvg_lite. */
        if (!hv_pvg_applegfx_create(m, b->gic, VMAPPLE_GFX, VMAPPLE_IOSFC, 32 + 0x11, 32 + 0x10) &&
            !hv_pvg_external_create(m, b->gic, VMAPPLE_GFX, VMAPPLE_IOSFC, 32 + 0x11, 32 + 0x10))
            b->pvg = hv_pvg_lite_create(m, b->gic, VMAPPLE_GFX, VMAPPLE_IOSFC, 32 + 0x11, 32 + 0x10);
    }
    hv_machine_add_mmio(m, VMAPPLE_RTC_SELECT, 0x4000, b, rtc_select_read, rtc_select_write, "rtc-select");
    avp_regs_create(b, ram_size);
    HvCfgParams p = *cfg;
    p.ram_size = ram_size;
    b->cfg = hv_cfg_create(m, VMAPPLE_CONFIG, &p);
    b->pcie = hv_pcie_create(m, b->gic, VMAPPLE_PCIE_ECAM, 0x10000000, VMAPPLE_PCIE_MMIO,
                             ambrosia ? VMAPPLE_PCIE_MMIO_AMBROSIA_SIZE : VMAPPLE_PCIE_MMIO_VZ_SIZE, 32 + VMAPPLE_IRQ_PCIE);
    /* Same order as QEMU's documented command line: aux, root, then the NIC. */
    if (aux) b->aux_blk = hv_virtio_blk_create(m, b->pcie, aux, HV_VBLK_AUX);
    if (root) b->root_blk = hv_virtio_blk_create(m, b->pcie, root, HV_VBLK_ROOT);
    if (mac) b->net = hv_virtio_net_create(m, b->pcie, mac);
    b->usb = hv_xhci_create(m, b->pcie);
    /* HV_INPUT_ORDER (experiment): "keyboard" = keyboard only, "swap" = mouse first. */
    const char *order = getenv("HV_INPUT_ORDER");
    if (order && !strcmp(order, "swap")) b->mouse = hv_virtio_input_create(m, b->pcie, HV_VINPUT_MOUSE);
    b->keyboard = hv_virtio_input_create(m, b->pcie, HV_VINPUT_KEYBOARD);
    if (!order) b->mouse = hv_virtio_input_create(m, b->pcie, HV_VINPUT_MOUSE);
    /* Graphics: rgfx: today's runtime's GPU, a PCI device of its own beside Apple's (pvg_lite then). */
    if (!getenv("HV_NO_GPU")) hv_rgfx_external_create(m, b->gic, b->pcie);
    if (!getenv("HV_NO_SOUND")) b->snd = hv_virtio_snd_create(m, b->pcie);
    if ((aux && !b->aux_blk) || (root && !b->root_blk)) return -1;
    if (getenv("HV_BALLOON") && b->ram_reserved) fprintf(stderr, "hengevm: Give memory back is off: the Mac's RAM is the memory reserved for Gunyah\n");
    if (getenv("HV_BALLOON") && !b->ram_reserved) {
        b->balloon = hv_virtio_balloon_create(m, b->pcie, b->ram, VMAPPLE_MEM, ram_size, b->ram_fd);
        hv_virtio_balloon_set_target(b->balloon, (uint64_t)atoll(getenv("HV_BALLOON")) << 20);
    }
    /* Installer boots (the ROM goes to DFU) get the USB device port, as VZ gives it. */
    if (cfg->run_installer1 || cfg->run_installer2) {
        b->vusb = hv_virtio_usb_create(m, b->pcie);
        b->bdif->usb = b->vusb;
    }

    m->tick = tick;
    m->tick_opaque = b;
    cpu->m = m;
    return 0;
}

int hv_vmapple_load_rom(HvVmapple *b, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(b->rom, 1, ROM_SIZE, f);
    int more = fgetc(f) != EOF;
    fclose(f);
    return n == 0 || more ? -1 : 0;
}

void hv_vmapple_reset_cpu(HvVmapple *b) {
    b->m->cntvoff = hv_counter();
    for (int i = 0; i < b->ncpus; i++) {
        HvCpu *c = &b->cpu[i];
        hv_cpu_reset_index(c, b->m, (uint32_t)i);
        c->mpidr = 0x80000000u | (uint32_t)i; /* Aff0 = the config's cpu_ids[i], bit 31 RES1 */
        c->pc = VMAPPLE_FIRMWARE;
        c->off = i != 0; /* secondaries wait for PSCI CPU_ON */
    }
}

void hv_vmapple_destroy(HvVmapple *b) {
    if (b->prefault_started) pthread_join(b->prefault_thread, NULL);
    /* Device workers and GPU completions can still touch RAM and the GIC. */
    hv_virtio_blk_destroy(b->root_blk);
    hv_virtio_blk_destroy(b->aux_blk);
    hv_pvg_lite_destroy(b->pvg);
    if (b->vusb) {
        hv_vusb_set_online(b->vusb, 0);
        pthread_mutex_destroy(&b->vusb->mu);
        pthread_cond_destroy(&b->vusb->cv);
        free(b->vusb);
    }
    if (b->snd) { free(b->snd->ring); free(b->snd); }
    free(b->balloon);
    if (b->keyboard) { pthread_mutex_destroy(&b->keyboard->mu); free(b->keyboard); }
    if (b->mouse) { pthread_mutex_destroy(&b->mouse->mu); free(b->mouse); }
    if (b->usb) { pthread_mutex_destroy(&b->usb->mu); free(b->usb); }
    if (b->gic) { pthread_mutex_destroy(&b->gic->mu); free(b->gic); }
    free(b->net);
    free(b->pcie);
    free(b->uart);
    free(b->rtc);
    free(b->gpio);
    free(b->bdif);
    free(b->aes);
    free(b->ctrr);
    free(b->sealed);
    free(b->cfg);
    if (b->rom && b->rom != MAP_FAILED) munmap(b->rom, ROM_SIZE);
    if (b->ram && b->ram != MAP_FAILED) munmap(b->ram, b->ram_size);
    if (b->ram_fd >= 0) close(b->ram_fd);
    memset(b, 0, sizeof *b);
    b->ram_fd = -1;
}
