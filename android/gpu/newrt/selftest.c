/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The driver test's self-test (selftest.sh): loads libhenge_m2v_probe.so as the app does (probe_jni.c) and prints
   its report for the system's loader. */
#include <dlfcn.h>
#include <stdio.h>

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "libhenge_m2v_probe.so";
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "selftest: %s\n", dlerror()); return 2; }
    int (*probe)(const void *, char *, size_t) = (int (*)(const void *, char *, size_t))dlsym(h, "henge_m2v_probe");
    const char *(*rev)(void) = (const char *(*)(void))dlsym(h, "henge_m2v_probe_rev");
    if (!probe || !rev) { fprintf(stderr, "selftest: symbols missing\n"); return 2; }
    static char out[65536];
    int r = probe(NULL, out, sizeof out);
    printf("metal2vulkan %s\n%sanswer %d\n", rev(), out, r);
    return r == 1 ? 0 : 1;
}
