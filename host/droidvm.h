#ifndef HENGEVM_DROIDVM_H
#define HENGEVM_DROIDVM_H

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
} HvDroidvmConfig;

/* Runs the machine until the guest powers off, the VM fails or hv_droidvm_stop(). 0 when it ended normally, else a
   negative number with the reason in the log. */
int hv_droidvm_run(const HvDroidvmConfig *cfg);
void hv_droidvm_stop(void);

#endif
