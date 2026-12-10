/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The driver test of the new GPU runtime (android/gpu/newrt/README.md): Device check runs
   libhenge_m2v_probe.so against one Vulkan driver, the system's (driver NULL) or one of the app's Turnips
   (opened as reims opens them, turnip_load.cpp), and gets its report back as text. */
#include <dlfcn.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../reims/turnip_load.h"

typedef int (*probe_fn)(const void *gipa, char *out, size_t len);
typedef const char *(*rev_fn)(void);

JNIEXPORT jstring JNICALL Java_dev_henge_android_GpuView_nativeNewRuntimeProbe(JNIEnv *env, jclass cls, jstring jprobe, jstring jdriver) {
    const char *probe = (*env)->GetStringUTFChars(env, jprobe, NULL);
    const char *driver = jdriver ? (*env)->GetStringUTFChars(env, jdriver, NULL) : NULL;
    size_t len = 32768;
    char *out = calloc(1, len);
    void *h = dlopen(probe, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        snprintf(out, len, "probe did not load: %s\n", dlerror());
    } else {
        probe_fn fn = (probe_fn)dlsym(h, "henge_m2v_probe");
        rev_fn rev = (rev_fn)dlsym(h, "henge_m2v_probe_rev");
        void *gipa = NULL;
        int ok = 1;
        if (driver) {
            char dir[512];
            const char *slash = strrchr(driver, '/');
            snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - driver) : 0, driver);
            gipa = reims_turnip_open(dir, slash ? slash + 1 : driver);
            if (!gipa) { snprintf(out, len, "driver did not open: %s\n", reims_turnip_error()); ok = 0; }
        }
        if (ok && !fn) snprintf(out, len, "probe has no henge_m2v_probe\n");
        else if (ok) {
            int n = snprintf(out, len, "metal2vulkan %s\n", rev ? rev() : "?");
            int r = fn(gipa, out + n, len - n);
            size_t used = strlen(out);
            snprintf(out + used, len - used, "answer %d\n", r);
        }
    }
    jstring s = (*env)->NewStringUTF(env, out);
    free(out);
    if (driver) (*env)->ReleaseStringUTFChars(env, jdriver, driver);
    (*env)->ReleaseStringUTFChars(env, jprobe, probe);
    return s;
}
