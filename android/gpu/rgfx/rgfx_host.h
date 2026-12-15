/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Graphics: rgfx, the app's half (host.c): today's reims-vgpu's PCI GPU. One host per process. */
#ifndef HV_RGFX_HOST_H
#define HV_RGFX_HOST_H

typedef struct Replay Replay;

/* Waits for the engine's link file at path (gpu.reims) and brings the GPU device up on it; log_path becomes the
   process's stderr, home its HOME (the shader cache). 0 once the wait has started. */
int rgfx_host_start(const char *path, const char *log_path, const char *home);
void rgfx_host_stop(void);
int rgfx_host_running(void);
void rgfx_host_set_sink(Replay *r);
void rgfx_host_mode(int wh[2]);

#endif
