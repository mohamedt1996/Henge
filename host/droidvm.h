#ifndef HENGEVM_DROIDVM_H
#define HENGEVM_DROIDVM_H

#include <stddef.h>
#include <stdint.h>

/* The iPadOS machine (experimental, Linux/Android with Gunyah only): DroidVM's crosvm layout, the board UniXNU-droidvm
   builds its iPadOS 27 payload for, run on Gunyah by Henge instead of crosvm. See docs/IPADOS.md.

   The folder holds the user's own release files (nothing of Apple's ships with Henge):
     edk2-gunyah.fd     DroidVM's UEFI firmware for Gunyah (open source, Droid-VM/edk2-gunyah)
     droidvm-disk.img   the payload disk: UniXNU.efi, DarwinBoot.efi, the kernel and its device tree (FAT)
     os.img             the OS image (read-only)
     systemos.img       the SystemOS image (read-only)
     data-store.img     the Data store's disk (writable; Henge makes it on first run when it is missing) */
typedef struct HvDroidvmConfig {
    const char *dir;
    uint64_t ram_mb;   /* the VM's RAM, the boot region and the window together (DroidVM's default 5120) */
    int ncpus;         /* 1..8 (DroidVM's default 4) */
    uint64_t data_gb;  /* the Data store's size when it is made (16) */
    int screen_w, screen_h; /* the screen offered, in pixels (0: 2048x2732) */
    /* The 3D GPU: Apple's paravirtual graphics, whose device runs elsewhere (android/pvg_reims.c; NULL: no 3D GPU, the
       iPad then draws in software on the 2D screen). gpu_create is called once the RAM (the memfd `fd`, `size` bytes
       at `pa`) is there and before the VM starts; it answers 1 with the device up, else 0. gpu_mmio takes the accesses
       to its two windows (device 0 the GPU, 1 the IOSurface mapper) from the vCPU threads; `raise` is their interrupt. */
    int (*gpu_create)(uint64_t pa, uint64_t size, int fd, void (*raise)(int device));
    uint64_t (*gpu_mmio)(int device, int write, uint64_t off, uint64_t v, unsigned len);
} HvDroidvmConfig;

/* Runs the machine until the guest powers off, the VM fails or hv_droidvm_stop(). 0 when it ended normally, else a
   negative number with the reason in the log. */
int hv_droidvm_run(const HvDroidvmConfig *cfg);
void hv_droidvm_stop(void);

/* The screen and its input, from any thread (android/vnc.c). */
int hv_droidvm_frame(uint8_t **buf, size_t *cap, uint32_t *w, uint32_t *h, uint64_t *gen);
void hv_droidvm_touch(int finger, int phase, int x, int y);
void hv_droidvm_touch_frame(void);
void hv_droidvm_key(int code, int down);

#endif
