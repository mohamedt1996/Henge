#ifndef HENGE_ANDROID_VNC_H
#define HENGE_ANDROID_VNC_H
#include <stddef.h>
#include <stdint.h>
/* Starts a VNC server thread on 127.0.0.1:port (all interfaces if HV_VNC_ANY is set). 0 or -1. */
int hv_vnc_start(int port);
/* Another system than the Mac behind the viewer (the iPadOS machine); set before hv_vnc_start. frame: BGRA rows copied to *buf
   when newer than *gen (1 copied, 0 no change, -1 none yet). Its fingers come as messages 252 (id from 1, places 0..32767)
   and 253. */
typedef struct {
    int (*frame)(uint8_t **buf, size_t *cap, uint32_t *w, uint32_t *h, uint64_t *gen);
    void (*touch)(int finger, int phase, int x, int y);
    void (*touch_frame)(void);
    void (*key)(int code, int down);
} HvVncGuest;
extern const HvVncGuest *hv_vnc_guest;
#endif
