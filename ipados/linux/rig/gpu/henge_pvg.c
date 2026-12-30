/* Test rig only: Apple's paravirtual GPU on QEMU's virt machine, by Henge's own engine code (android/pvg_reims.c) and app
   half (android/gpu/reims/host.c). HENGE_PVG=<guest RAM file> turns it on. */
#include "qemu/osdep.h"
#include "hw/irq.h"
#include "hw/sysbus.h"
#include "qemu/main-loop.h"
#include "exec/address-spaces.h"
#include "hw/misc/henge_pvg.h"

int hv_reims_board_create(uint64_t pa, uint64_t size, int fd, void (*raise)(int device));
uint64_t hv_reims_board_mmio(int device, int write, uint64_t off, uint64_t v, unsigned size);

static qemu_irq line[2];
static MemoryRegion mr[2];
static int trace;

static void ring(int d) { qemu_mutex_lock_iothread(); qemu_irq_pulse(line[d]); qemu_mutex_unlock_iothread(); if (trace) fprintf(stderr, "pvg: irq %d\n", d); }
static uint64_t rd(void *o, hwaddr a, unsigned n)
{
    int d = (intptr_t)o;
    qemu_mutex_unlock_iothread();
    uint64_t v = hv_reims_board_mmio(d, 0, a, 0, n);
    qemu_mutex_lock_iothread();
    if (trace) fprintf(stderr, "pvg%d: read  %#x -> %#llx\n", d, (unsigned)a, (unsigned long long)v);
    return v;
}
static void wr(void *o, hwaddr a, uint64_t v, unsigned n)
{
    int d = (intptr_t)o;
    if (trace) fprintf(stderr, "pvg%d: write %#x <- %#llx\n", d, (unsigned)a, (unsigned long long)v);
    qemu_mutex_unlock_iothread();
    hv_reims_board_mmio(d, 1, a, v, n);
    qemu_mutex_lock_iothread();
}
static const MemoryRegionOps ops = { .read = rd, .write = wr, .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = { .min_access_size = 1, .max_access_size = 8 }, .impl = { .min_access_size = 1, .max_access_size = 8 } };

void henge_pvg_create(uint64_t ram_pa, uint64_t ram_size, qemu_irq gfx, qemu_irq iosfc)
{
    const char *file = getenv("HENGE_PVG");
    if (!file || !*file) return;
    trace = getenv("HENGE_PVG_TRACE") != NULL;
    int fd = open(file, O_RDWR);
    line[0] = gfx, line[1] = iosfc;
    if (!hv_reims_board_create(ram_pa, ram_size, fd, ring)) { fprintf(stderr, "pvg: no GPU\n"); exit(1); }
    for (intptr_t d = 0; d < 2; d++) {
        memory_region_init_io(&mr[d], NULL, &ops, (void *)d, d ? "henge-iosfc" : "henge-gfx", 0x10000);
        memory_region_add_subregion(get_system_memory(), 0x0b000000 + 0x10000 * d, &mr[d]);
    }
}
