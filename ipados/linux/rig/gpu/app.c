/* The app, without Android: host.c on this machine's Vulkan; each second's newest frame goes to DIR/frame.ppm.
   app gpu.reims DIR */
#include "/home/user/Henge/android/gpu/reims_link.h"
#include "/home/user/Henge/android/gpu/reims/reims_host.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static uint8_t *px; static uint32_t W, H; static volatile int frames; static pthread_mutex_t L = PTHREAD_MUTEX_INITIALIZER;
uint8_t *replay_frame_begin(Replay *r, uint32_t w, uint32_t h, int *kept) {
    pthread_mutex_lock(&L);
    int same = px && W == w && H == h;
    if (!same) { free(px); px = calloc((size_t)w * h, 4); W = w; H = h; }
    if (kept) *kept = same;
    return px;
}
void replay_frame_end(Replay *r, int changed) { if (changed) frames++; pthread_mutex_unlock(&L); }
void replay_present_stats(Replay *r, uint64_t *p, uint64_t *ns) { *p = 0, *ns = 0; }
void replay_screen_words(Replay *r, char *o, size_t n) { snprintf(o, n, "a file"); }
int main(int c, char **v) {
    char out[600], tmp[600]; snprintf(out, sizeof out, "%s/frame.ppm", v[2]); snprintf(tmp, sizeof tmp, "%s/.frame", v[2]);
    if (reims_host_start(v[1], NULL, v[2], NULL)) return 1;
    reims_host_set_sink((Replay *)1);
    for (int last = 0;; sleep(1)) {
        if (frames == last) continue;
        pthread_mutex_lock(&L);
        last = frames;
        FILE *f = fopen(tmp, "wb"); fprintf(f, "P6 %u %u 255\n", W, H);
        uint8_t *row = malloc(W * 3);
        for (uint32_t y = 0; y < H; y++) { for (uint32_t x = 0; x < W; x++) memcpy(row + x * 3, px + ((size_t)y * W + x) * 4, 3); fwrite(row, 3, W, f); }
        free(row); fclose(f); rename(tmp, out);
        pthread_mutex_unlock(&L);
        fprintf(stderr, "app: frame %d %ux%u\n", last, W, H);
    }
}
