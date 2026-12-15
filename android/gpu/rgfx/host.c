/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Graphics: rgfx, the app's half: today's reims-vgpu (its own PCI GPU, reims-graphics 1234:5247) as the Mac's GPU,
   in libhenge_rgfx.so (android/gpu/rgfx/build.sh), loaded here with dlopen: its symbols are those of the older
   libreims_vgpu.a this library links (android/gpu/reims), so it cannot be linked beside it.

   The engine (android/pvg_reims.c, HV_REIMS_KIND_RGFX) keeps the PCI device and its MSI-X; through the link file
   (../reims_link.h) it forwards BAR 0's registers and BAR 4's doorbells here, and raises the vector when the library
   asks. BAR 2, the region, is the RAM's file past the Mac's RAM: the library maps it itself (HENGE_RGFX_REGION_FD,
   region_fd.py). No window: the display is headless, read back (rvg_graphics_device_read_display) into the screen's
   own memory at the screen's pace. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../reims_link.h"
#include "../ram_fd.h"
#include "../replay/replay.h"
#include "rgfx_vgpu.h"
#include "rgfx_host.h"

#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

/* The library's functions, looked up once. */
#define RGFX_FUNCS(X)                                   \
    X(rvg_status_message)                               \
    X(rvg_graphics_device_create)                       \
    X(rvg_graphics_device_release)                      \
    X(rvg_graphics_device_region)                       \
    X(rvg_graphics_device_mmio_read)                    \
    X(rvg_graphics_device_mmio_write_taking)            \
    X(rvg_graphics_device_doorbell_write)               \
    X(rvg_graphics_device_read_display)                 \
    X(rvg_graphics_device_cursor_position)
#define DECL(n) static __typeof__(n) *p_##n;
RGFX_FUNCS(DECL)
#undef DECL

typedef struct {
    char path[1024], log[1024], home[1024];
    HvReimsHeader *h;
    int ram_fd;
    uint8_t *ram;
    RvgGraphicsDevice *dev;
    volatile int stop, ready;
    pthread_t attach, beat, render, slot[HV_REIMS_SLOTS];
    int nslots;
    pthread_mutex_t show_lock;
    Replay *sink;
    uint32_t mode_w, mode_h;
    uint8_t *frame;
    size_t frame_cap;
    uint64_t mmio, doorbells, frames, failed_reads;
} Host;

static Host *H;

/* The log: the engine's log file is the process's stderr (rgfx_host_start), where the library writes its own lines. */
static void hlog(const char *fmt, ...) {
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "henge-rgfx", "%s", line);
    dprintf(2, "%s\n", line);
}

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

static long futex(uint32_t *word, int op, uint32_t val, const struct timespec *t) {
    return syscall(SYS_futex, word, op, val, t, NULL, 0);
}

/* libhenge_rgfx.so, from the folder this library was loaded from (the APK's native libraries). */
static int load_library(void) {
    if (p_rvg_graphics_device_create) return 0;
    Dl_info info;
    char path[1100] = "libhenge_rgfx.so";
    if (dladdr((void *)load_library, &info) && info.dli_fname) {
        const char *slash = strrchr(info.dli_fname, '/');
        if (slash) snprintf(path, sizeof path, "%.*s/libhenge_rgfx.so", (int)(slash - info.dli_fname), info.dli_fname);
    }
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) lib = dlopen("libhenge_rgfx.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { hlog("rgfx: today's reims-vgpu is not in this build (%s)", dlerror()); return -1; }
#define LOOK(n)                                                                     \
    if (!(p_##n = (__typeof__(p_##n))dlsym(lib, #n))) {                             \
        hlog("rgfx: libhenge_rgfx.so has no %s", #n);                               \
        return -1;                                                                  \
    }
    RGFX_FUNCS(LOOK)
#undef LOOK
    hlog("rgfx: today's reims-vgpu loaded (%s)", path);
    return 0;
}

static void raise_irq(void *ctx, uint32_t vector) {
    Host *h = ctx;
    (void)vector;
    __atomic_fetch_or(&h->h->irq_bits, HV_REIMS_IRQ_GFX, __ATOMIC_ACQ_REL);
    __atomic_fetch_add(&h->h->irq_seq, 1, __ATOMIC_ACQ_REL);
    futex(&h->h->irq_seq, FUTEX_WAKE, 1, NULL);
}

/* ------ the registers and doorbells ------ */
#if defined(__aarch64__)
#define cpu_relax() __asm__ volatile("yield")
#else
#define cpu_relax() ((void)0)
#endif

static void *slot_loop(void *arg) {
    HvReimsSlot *s = arg;
    Host *h = H;
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), -10);
    uint64_t idle_since = now_ns();
    while (!h->stop) {
        if (__atomic_load_n(&s->state, __ATOMIC_ACQUIRE) != HV_REIMS_REQUEST) {
            if (now_ns() - idle_since < 150000) { cpu_relax(); continue; }
            struct timespec t = {0, 200 * 1000000};
            futex(&s->state, FUTEX_WAIT, HV_REIMS_IDLE, &t);
            idle_since = now_ns() - 150000;
            continue;
        }
        uint32_t write = s->write, device = s->device, size = s->size;
        uint64_t off = s->offset, value = s->value, v = 0;
        if (device == HV_REIMS_DOORBELLS) {
            if (write) p_rvg_graphics_device_doorbell_write(h->dev, off, (uint32_t)value), h->doorbells++;
        } else if (write) {
            p_rvg_graphics_device_mmio_write_taking(h->dev, off, (uint32_t)value);
            if (size == 8) p_rvg_graphics_device_mmio_write_taking(h->dev, off + 4, (uint32_t)(value >> 32));
        } else {
            v = p_rvg_graphics_device_mmio_read(h->dev, off);
            if (size == 8) v |= (uint64_t)p_rvg_graphics_device_mmio_read(h->dev, off + 4) << 32;
        }
        h->mmio++;
        s->value = v;
        __atomic_store_n(&s->state, write ? HV_REIMS_IDLE : HV_REIMS_REPLY, __ATOMIC_RELEASE);
        futex(&s->state, FUTEX_WAKE, 1, NULL);
        idle_since = now_ns();
    }
    return NULL;
}

/* ------ the screen ------ */

/* The display read back at the screen's pace, BGRA from the library, RGBA for the screen. */
static void *render_loop(void *arg) {
    Host *h = arg;
    uint64_t said_fail = 0;
    while (!h->stop) {
        usleep(33000);
        if (!h->ready) continue;
        uint32_t w = 0, hgt = 0;
        p_rvg_graphics_device_read_display(h->dev, NULL, 0, &w, &hgt);
        if (!w || !hgt) continue;
        if (w != h->mode_w || hgt != h->mode_h) {
            hlog("rgfx: the display is %ux%u", w, hgt);
            h->mode_w = w, h->mode_h = hgt;
            __atomic_store_n(&h->h->mode_w, w, __ATOMIC_RELEASE);
            __atomic_store_n(&h->h->mode_h, hgt, __ATOMIC_RELEASE);
        }
        size_t need = (size_t)w * hgt * 4;
        if (need > h->frame_cap) {
            free(h->frame);
            h->frame = malloc(need);
            h->frame_cap = h->frame ? need : 0;
            if (!h->frame) continue;
        }
        RvgStatus st = p_rvg_graphics_device_read_display(h->dev, h->frame, need, &w, &hgt);
        if (st != RVG_OK) {
            if (h->failed_reads++ == said_fail) hlog("rgfx: reading the display: %s", p_rvg_status_message(st)), said_fail = said_fail * 2 + 1;
            continue;
        }
        pthread_mutex_lock(&h->show_lock);
        int kept = 0;
        uint8_t *px = h->sink ? replay_frame_begin(h->sink, w, hgt, &kept) : NULL;
        if (px) {
            const uint8_t *src = h->frame;
            for (size_t i = 0; i < need; i += 4) px[i] = src[i + 2], px[i + 1] = src[i + 1], px[i + 2] = src[i], px[i + 3] = 255;
            replay_frame_end(h->sink, 1);
            h->frames++;
        }
        pthread_mutex_unlock(&h->show_lock);
    }
    return NULL;
}

static void *beat_loop(void *arg) {
    Host *h = arg;
    uint64_t last = now_ns();
    while (!h->stop) {
        __atomic_store_n(&h->h->app_heartbeat, now_ns(), __ATOMIC_RELEASE);
        if (h->ready) __atomic_store_n(&h->h->app_ready, 1, __ATOMIC_RELEASE);
        usleep(250000);
        if (h->ready && now_ns() - last > 10000000000ull) {
            hlog("rgfx: %llu register accesses, %llu doorbells, %llu interrupts; %llu frames shown (%ux%u)",
                 (unsigned long long)h->mmio, (unsigned long long)h->doorbells, (unsigned long long)h->h->irqs,
                 (unsigned long long)h->frames, h->mode_w, h->mode_h);
            last = now_ns();
        }
    }
    return NULL;
}

/* ------ bring-up ------ */

static uint8_t *map_ram_aligned(int fd, uint64_t size) {
    const uint64_t align = 2ull << 20;
    uint8_t *reserved = mmap(NULL, size + align, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (reserved == MAP_FAILED) return mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    uint8_t *at = (uint8_t *)(((uintptr_t)reserved + align - 1) & ~(uintptr_t)(align - 1));
    uint8_t *ram = mmap(at, size, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
    if (ram == MAP_FAILED) { munmap(reserved, size + align); return MAP_FAILED; }
    if (at > reserved) munmap(reserved, (size_t)(at - reserved));
    uint8_t *end = at + size, *reserved_end = reserved + size + align;
    if (reserved_end > end) munmap(end, (size_t)(reserved_end - end));
    return ram;
}

static int bring_up(Host *h) {
    HvReimsHeader *x = h->h;
    if (x->version != HV_REIMS_VERSION || x->kind != HV_REIMS_KIND_RGFX) {
        hlog("rgfx: the engine's file is version %u, kind %u: not today's runtime's GPU", x->version, x->kind);
        return -1;
    }
    if (load_library() != 0) return -1;
    for (int i = 0; !h->stop; i++) {
        h->ram_fd = x->ram_file[0] == '@' ? hv_ram_fd_take(x->ram_file) : open(x->ram_file, O_RDWR | O_CLOEXEC);
        if (h->ram_fd >= 0) break;
        if (i == 0 || i == 300) hlog("rgfx: guest RAM %s: %s%s", x->ram_file, strerror(errno), i ? "; giving up" : "; retrying");
        if (i == 300) return -1;
        usleep(100000);
    }
    if (h->ram_fd < 0) return -1;
    struct stat st;
    if (fstat(h->ram_fd, &st) != 0 || (uint64_t)st.st_size < x->region_off + x->region_size) {
        hlog("rgfx: the RAM's file holds %lld MB, not the region's end at %llu MB", (long long)(st.st_size >> 20),
             (unsigned long long)((x->region_off + x->region_size) >> 20));
        return -1;
    }
    h->ram = map_ram_aligned(h->ram_fd, x->ram_size);
    if (h->ram == MAP_FAILED) { h->ram = NULL; hlog("rgfx: mapping guest RAM: %s", strerror(errno)); return -1; }

    char region[64];
    snprintf(region, sizeof region, "%d:%llu", h->ram_fd, (unsigned long long)x->region_off);
    setenv("HENGE_RGFX_REGION_FD", region, 1);
    if (h->home[0]) {
        mkdir(h->home, 0700);
        setenv("HOME", h->home, 1);
        setenv("XDG_CACHE_HOME", h->home, 0);
    }

    RvgMemoryRange range = {x->ram_pa, x->ram_size, h->ram};
    RvgMemoryMap map = {&range, 1};
    RvgMemoryRangeFile file = {h->ram_fd, 0, 0};
    RvgGraphicsCallbacks cb;
    memset(&cb, 0, sizeof cb);
    cb.struct_size = sizeof cb;
    cb.ctx = h;
    cb.raise_interrupt = raise_irq;
    RvgGraphicsDeviceConfig c;
    memset(&c, 0, sizeof c);
    c.struct_size = sizeof c;
    c.callbacks = &cb;
    c.window = NULL;
    c.memory_map = &map;
    c.memory_files = &file;
    c.guest_arch = RVG_GUEST_ARCH_ARM64;
    c.doorbell_pages = 1;
    c.display_count = 1;
    c.headless_mode_width = (uint16_t)x->display_w;
    c.headless_mode_height = (uint16_t)x->display_h;
    hlog("rgfx: making the GPU device: the Mac's %llu MB of RAM at %#llx, the region %llu MB at +%llu MB of the RAM's file, "
         "%ux%u headless", (unsigned long long)(x->ram_size >> 20), (unsigned long long)x->ram_pa,
         (unsigned long long)(x->region_size >> 20), (unsigned long long)(x->region_off >> 20), x->display_w, x->display_h);
    RvgStatus s = p_rvg_graphics_device_create(&c, &h->dev);
    if (s != RVG_OK) { hlog("rgfx: the GPU device: %s", p_rvg_status_message(s)); h->dev = NULL; return -1; }
    uint64_t size = 0;
    void *base = p_rvg_graphics_device_region(h->dev, &size);
    hlog("rgfx: the GPU device is up; its region is %llu MB at %p%s", (unsigned long long)(size >> 20), base,
         size == x->region_size ? "" : " (NOT the engine's size: the guest's BAR 2 and the region differ)");
    for (int i = 0; i < HV_REIMS_SLOTS; i++)
        if (pthread_create(&h->slot[i], NULL, slot_loop, &x->slot[i]) == 0) h->nslots++;
    pthread_create(&h->render, NULL, render_loop, h);
    h->ready = 1;
    __atomic_store_n(&x->app_ready, 1, __ATOMIC_RELEASE);
    x->app_pid = (uint32_t)getpid();
    return 0;
}

static void *attach_loop(void *arg) {
    Host *h = arg;
    hlog("rgfx: waiting for the engine's file %s", h->path);
    while (!h->stop) {
        int fd = open(h->path, O_RDWR | O_CLOEXEC);
        if (fd >= 0) {
            void *m = mmap(NULL, HV_REIMS_FILE_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            close(fd);
            if (m != MAP_FAILED) {
                HvReimsHeader *x = m;
                if (__atomic_load_n(&x->magic, __ATOMIC_ACQUIRE) == HV_REIMS_MAGIC && x->engine_alive) {
                    h->h = x;
                    pthread_create(&h->beat, NULL, beat_loop, h);
                    if (bring_up(h) != 0) hlog("rgfx: no GPU device: the engine boots with its own after its wait");
                    return NULL;
                }
                munmap(m, HV_REIMS_FILE_BYTES);
            }
        }
        usleep(100000);
    }
    return NULL;
}

int rgfx_host_start(const char *path, const char *log_path, const char *home) {
    if (H) return 0;
    Host *h = calloc(1, sizeof *h);
    if (!h) return -1;
    snprintf(h->path, sizeof h->path, "%s", path);
    if (home) snprintf(h->home, sizeof h->home, "%s", home);
    if (log_path && *log_path) {
        int fd = open(log_path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0) dup2(fd, 2), close(fd);
    }
    h->ram_fd = -1;
    pthread_mutex_init(&h->show_lock, NULL);
    H = h;
    if (pthread_create(&h->attach, NULL, attach_loop, h) != 0) { H = NULL; free(h); return -1; }
    return 0;
}

/* The device and its threads stay until the process ends: the library's release waits for the GPU, and the engine
   may still forward an access. The screen goes. */
void rgfx_host_stop(void) {
    Host *h = H;
    if (!h) return;
    pthread_mutex_lock(&h->show_lock);
    h->sink = NULL;
    pthread_mutex_unlock(&h->show_lock);
}

int rgfx_host_running(void) { return H != NULL; }

void rgfx_host_set_sink(Replay *r) {
    Host *h = H;
    if (!h) return;
    pthread_mutex_lock(&h->show_lock);
    h->sink = r;
    pthread_mutex_unlock(&h->show_lock);
}

void rgfx_host_mode(int wh[2]) {
    Host *h = H;
    wh[0] = h ? (int)h->mode_w : 0, wh[1] = h ? (int)h->mode_h : 0;
}
