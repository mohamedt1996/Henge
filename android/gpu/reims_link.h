/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Graphics: reims. The paravirtual GPU's device itself runs in the app, on reims-vgpu
   (github.com/steelbrain/reims-vgpu): the host side of Apple's ParavirtualizedGraphics protocol, over
   metal2vulkan's Metal on Vulkan, on the tablet's Adreno. The engine (a static glibc process, which
   cannot load Android's Vulkan driver) keeps only the bus: it forwards each guest access to the GPU's
   two MMIO windows (vmapple's gfx at 0x200000000 and IOSurface mapper) through this file, and raises
   the interrupts the app posts back. Guest RAM is the RAM file both map (HV_RAM_FILE, kept).

     engine (vCPU thread)                         app (libhengegpu.so)
       MMIO read/write ── slot: state 1 ──▶  slot's thread: rvg_device_mmio_* / rvg_iosurface_device_mmio_*
       read: waits (spin, then futex)  ◀── state 2 ──  value
       write: goes on (posted); the thread's next access waits for state 0, which the app sets for a write
       irq thread  ◀── irq_bits, irq_seq (futex) ──  raise_interrupt callbacks

   One slot per engine thread that touches the GPU (each vCPU, the device thread), so vCPUs never wait
   for each other here; reims takes its own locks as QEMU's MMIO calls do. Futexes are shared (not
   FUTEX_PRIVATE): both processes map the file MAP_SHARED. */
#ifndef HV_REIMS_LINK_H
#define HV_REIMS_LINK_H

#include <stdint.h>

#define HV_REIMS_MAGIC 0x534d5248u /* "HRMS" */
#define HV_REIMS_VERSION 3 /* 2: cursor_x/y/seq; 3: kind, the region */
#define HV_REIMS_SLOTS 32
#define HV_REIMS_STALE_NS 3000000000ull
#define HV_REIMS_FILE_BYTES 16384u

enum { HV_REIMS_IDLE = 0, HV_REIMS_REQUEST = 1, HV_REIMS_REPLY = 2 };
/* HV_REIMS_KIND_RGFX: today's reims-vgpu, its own PCI GPU (reims-graphics, 1234:5247): HV_REIMS_GFX is then its
   BAR 0 registers (below the MSI-X table, which the engine keeps), HV_REIMS_DOORBELLS its BAR 4, HV_REIMS_IRQ_GFX its
   one MSI-X vector, and BAR 2, the region, is [region_off, region_off + region_size) of the RAM's file, at region_pa
   in the guest, memory both sides map (android/gpu/rgfx). */
enum { HV_REIMS_GFX = 0, HV_REIMS_IOSFC = 1, HV_REIMS_DOORBELLS = 2 };
enum { HV_REIMS_KIND_PVG = 0, HV_REIMS_KIND_RGFX = 1 };
enum { HV_REIMS_IRQ_GFX = 1u, HV_REIMS_IRQ_IOSFC = 2u };

typedef struct {
    uint32_t state;   /* HV_REIMS_*: the futex word */
    uint32_t device;  /* HV_REIMS_GFX or HV_REIMS_IOSFC */
    uint32_t write;   /* 1 write, 0 read */
    uint32_t size;    /* bytes: 4 or 8 */
    uint64_t offset;  /* in the device's window */
    uint64_t value;   /* the write's value, or the read's answer */
    uint64_t sent_ns; /* CLOCK_MONOTONIC when the engine posted the request: the app's log says how long it took to reach it */
    uint64_t pad[3];
} HvReimsSlot; /* 64 bytes: a cache line each */

typedef struct {
    uint32_t magic, version;
    /* Guest RAM: [ram_pa, ram_pa + ram_size) is ram_file from offset 0. */
    uint64_t ram_pa, ram_size;
    char ram_file[512];
    uint32_t display_w, display_h; /* the mode macOS is offered first */
    uint32_t engine_alive;
    uint32_t app_ready;            /* the app's device exists: MMIO is answered */
    uint64_t app_heartbeat;        /* CLOCK_MONOTONIC ns */
    uint32_t app_pid;
    uint32_t irq_seq;              /* futex word: bumped after irq_bits change */
    uint32_t irq_bits;             /* HV_REIMS_IRQ_*, taken by the engine */
    uint32_t pad0;
    uint64_t requests, irqs;       /* counts, for the log */
    /* The guest's cursor as reims-vgpu last placed it (rvg_display_cursor_position), in the display's
       pixels, written by the app at each move: the engine's pointer correction reads it (hv_vm_pointer),
       as it reads pvg_lite's display page. cursor_seq is odd while a write is under way. */
    uint32_t cursor_x, cursor_y, cursor_seq, cursor_valid;
    /* 0.3.125: the mode macOS set (0s before it has), written by the app: places on the Mac's screen are reckoned by
       it, not by the mode offered first (macOS keeps the resolution chosen in its Displays settings). */
    uint32_t mode_w, mode_h;
    /* 0.3.128: the tablet's cores the Mac's CPUs run on, one bit each (0: not told), written by the engine: the app
       keeps the threads that answer the Mac's GPU registers off them. */
    uint64_t mac_cores;
    /* 3: what the device is (HV_REIMS_KIND_*), and for RGFX its region (above). 32 bytes, as the pad they took. */
    uint32_t kind;
    uint32_t leaf_shift; /* the guest kernel's page, where it is not 16 KiB: 12 (iPadOS on UniXNU); 0: 16 KiB */
    uint64_t region_pa, region_size, region_off;
    HvReimsSlot slot[HV_REIMS_SLOTS];
} HvReimsHeader;

_Static_assert(sizeof(HvReimsSlot) == 64, "slot is a cache line");
_Static_assert(sizeof(HvReimsHeader) <= HV_REIMS_FILE_BYTES, "header fits the file");

#endif
