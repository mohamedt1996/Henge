#ifndef HENGE_ANDROID_IPADOS_FETCH_H
#define HENGE_ANDROID_IPADOS_FETCH_H
/* Fetches os.img and systemos.img into dir from Apple's iPadOS 27.0.1 restore image (see ipados_fetch.c),
   resumable; 0 or -1. */
int hv_ipados_fetch(const char *dir);
#endif
