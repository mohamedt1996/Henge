/* Android: the iPadOS Data disk, made on the tablet from os.img. */
#ifndef HENGE_IPADOS_DATA_H
#define HENGE_IPADOS_DATA_H

#include <stdint.h>

typedef struct {
    const char *os_img;       /* decrypted iPadOS OS volume (from --install-ipados) */
    const char *out;          /* output: DBRDISK1 packed disk, or a raw image with raw */
    const char *build;        /* iPadOS build, e.g. 24A446 */
    const uint8_t *vol_uuid;  /* 16 bytes: the Data volume's UUID */
    int gib;                  /* container size in GiB */
    int raw;
} IpadosDataOptions;

typedef struct {
    int files, folders, symlinks;
    uint64_t used_blocks;
    char error[512];
} IpadosDataReport;

int hv_ipados_data(const IpadosDataOptions *opt, IpadosDataReport *rep);

#endif
