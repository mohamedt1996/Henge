/* The app's own iPadOS machine (host/droidvm.c) behind the emulator's memory map */
#include "qemu/osdep.h"
#include "qemu/main-loop.h"
#include "exec/memory.h"
#include "exec/address-spaces.h"
#include "hw/irq.h"
#include "sysemu/reset.h"
void henge_dv_create(uint8_t *ram80000000, uint64_t mb, int cpus, qemu_irq *spi);
int dv_open(const char *dir, uint8_t *r, uint64_t mb, int cpus, int *fds);
void dv_load(const char *dir);
uint64_t dv_mmio(uint64_t pa, uint64_t v, int wr, unsigned len);
uint32_t dv_isr(int spi);
int dv_spi(uint64_t pa);
static qemu_irq irqs[32];
static int fds[32];
static MemoryRegion mr[3];
static uint64_t rd(void *o, hwaddr a, unsigned s) { return dv_mmio((uintptr_t)o + a, 0, 0, s); }
static void wr(void *o, hwaddr a, uint64_t v, unsigned s) {
    uint64_t pa = (uintptr_t)o + a;
    dv_mmio(pa, v, 1, s);
    int n = dv_spi(pa);
    if (n >= 0 && !dv_isr(n)) qemu_set_irq(irqs[n], 0);
}
static const MemoryRegionOps ops = {.read = rd, .write = wr, .endianness = DEVICE_LITTLE_ENDIAN,
    .valid = {.min_access_size = 1, .max_access_size = 8}, .impl = {.min_access_size = 1, .max_access_size = 8}};
static void ring(void *o) {
    int n = (int)(intptr_t)o; uint64_t v;
    if (read(fds[n], &v, 8) == 8) { if (dv_isr(n)) qemu_set_irq(irqs[n], 1); }
}
static void load(void *o) { dv_load(getenv("DV_DIR")); }
void henge_dv_create(uint8_t *ram, uint64_t mb, int cpus, qemu_irq *spi) {
    static const uint64_t win[3][2] = {{0, 0x8000}, {0x0a000000, 0x1005000}, {0x30200000, 0x20000}};
    memcpy(irqs, spi, sizeof irqs);
    if (dv_open(getenv("DV_DIR"), ram, mb, cpus, fds)) exit(1);
    for (int i = 0; i < 3; i++) {
        memory_region_init_io(&mr[i], NULL, &ops, (void *)(uintptr_t)win[i][0], "henge-dv", win[i][1]);
        memory_region_add_subregion_overlap(get_system_memory(), win[i][0], &mr[i], 10);
    }
    for (int i = 0; i < 32; i++) if (fds[i] >= 0) qemu_set_fd_handler(fds[i], ring, NULL, (void *)(intptr_t)i);
    qemu_register_reset(load, NULL);
}
