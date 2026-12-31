/* hengevm-android: boot an installed virtual Mac headless, serial console on stderr.
   The disk, aux and identity come from an install made by Henge on an iPhone or iPad
   (or hengevm on a Mac); copy them to the device and point this at them. */
#include "vm.h"
#include "vnc.h"
#include "fetch.h"
#include "install.h"
#include "gunyah.h"
#include "droidvm.h"
#include "ipados_data.h"
#include "ipados_fetch.h"
#include "machine.h"
#include "cpu.h"
#include "vmapple.h"
#include "virtio_usb.h"
#include "pvg_lite.h"
#include "snapshot.h"
#include "share.h"
#include "net_slirp.h"
#include <semaphore.h>
#include <sys/stat.h>
#include <curl/curl.h>
/* Graphics: reims (pvg_reims.c): what crossed to the app's GPU device. */
void hv_pvg_reims_activity(uint64_t *requests, uint64_t *irqs);
uint64_t hv_pvg_reims_wait_ns(void);
void hv_pvg_reims_wait_split(uint64_t v[9]);
int hv_pvg_reims_spin_us(void);

static void curl_global_init_all(void) { curl_global_init(CURL_GLOBAL_ALL); }

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void hv_android_share_with_app(const char *path); /* pvg_android.c */
int hv_reims_board_create(uint64_t ram_pa, uint64_t ram_size, int fd, void (*raise)(int device)); /* pvg_reims.c */
uint64_t hv_reims_board_mmio(int device, int write, uint64_t off, uint64_t v, unsigned size);

/* The tablet's own state in the heartbeat: when the whole Mac slows at once (0.3.27: frames from 10 ms to
   400 ms, the copies' comparisons twenty times slower, the Mac's CPUs a quarter as fast, all together) the
   cause is the tablet's, and the log had nothing to tell memory from heat. So: the memory Android can still
   give, how much swap (zram, or Xiaomi's "memory extension" on flash) is in use, the kernel's memory pressure
   (the share of the last 10 s in which something waited for memory), the hottest sensor, and whether the
   fastest core is being held below its top frequency. Each part is left out where the tablet does not let
   the app read it. */
static long long file_number(const char *path) {
    FILE *f = fopen(path, "r");
    long long v = -1;
    if (f) {
        if (fscanf(f, "%lld", &v) != 1) v = -1;
        fclose(f);
    }
    return v;
}

/* 0.3.65: where the memory is, once a minute, on a line of its own: this process (the Mac's RAM and the JIT
   cache are its shared memory, the engine's own tables its anonymous memory; what of them is in swap), and the
   tablet's as /proc/meminfo has it (everything else: Android, its apps, the app's GPU side, which says its own
   in "henge-gpu: memory:"). The 0.3.64 log: swap full at 6.1 GB with 0.4 GB free, and nothing said whose. */
static void memory_line(FILE *out) {
    long long rss = -1, anon = -1, file = -1, shm = -1, swap = -1, v;
    char line[160];
    FILE *f = fopen("/proc/self/status", "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "VmRSS: %lld kB", &v) == 1) rss = v;
            else if (sscanf(line, "RssAnon: %lld kB", &v) == 1) anon = v;
            else if (sscanf(line, "RssFile: %lld kB", &v) == 1) file = v;
            else if (sscanf(line, "RssShmem: %lld kB", &v) == 1) shm = v;
            else if (sscanf(line, "VmSwap: %lld kB", &v) == 1) swap = v;
        }
        fclose(f);
    }
    long long m_anon = -1, m_shm = -1, m_cache = -1, m_slab = -1, m_kgsl = -1, m_free = -1, m_zram = -1;
    f = fopen("/proc/meminfo", "r");
    if (f) {
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "AnonPages: %lld kB", &v) == 1) m_anon = v;
            else if (sscanf(line, "Shmem: %lld kB", &v) == 1) m_shm = v;
            else if (sscanf(line, "Cached: %lld kB", &v) == 1) m_cache = v;
            else if (sscanf(line, "Slab: %lld kB", &v) == 1) m_slab = v;
            else if (sscanf(line, "MemFree: %lld kB", &v) == 1) m_free = v;
            else if (sscanf(line, "KgslShmemUsage: %lld kB", &v) == 1 || sscanf(line, "GPUTotalUsed: %lld kB", &v) == 1) m_kgsl = v;
            else if (sscanf(line, "Zram: %lld kB", &v) == 1) m_zram = v;
        }
        fclose(f);
    }
    /* What the swap's contents take of the tablet's memory, where it may be read (root's, on most). */
    long long z_orig = -1, z_used = -1;
    f = fopen("/sys/block/zram0/mm_stat", "r");
    if (f) {
        long long o, c, u;
        if (fscanf(f, "%lld %lld %lld", &o, &c, &u) == 3) z_orig = o >> 20, z_used = u >> 20;
        fclose(f);
    }
    fprintf(out, "henge: memory: the engine holds %lld MB (the Mac's RAM and the JIT cache %lld, its own %lld, files %lld) and has %lld MB in swap",
            rss >> 10, shm >> 10, anon >> 10, file >> 10, swap >> 10);
    fprintf(out, "; the tablet: programs' own %lld MB, shared %lld, files cached %lld, kernel %lld, free %lld", m_anon >> 10, m_shm >> 10,
            m_cache >> 10, m_slab >> 10, m_free >> 10);
    if (m_kgsl >= 0) fprintf(out, ", the GPU's %lld", m_kgsl >> 10);
    if (z_used >= 0) fprintf(out, "; swap holds %lld MB in %lld MB of memory", z_orig, z_used);
    else if (m_zram >= 0) fprintf(out, "; swap takes %lld MB of memory", m_zram >> 10);
    fprintf(out, "\n");
}

static void host_state(FILE *out) {
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[160];
        long long total = -1, avail = -1, swap_total = -1, swap_free = -1, huge = -1, whole = -1, v;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "MemTotal: %lld kB", &v) == 1) total = v;
            else if (sscanf(line, "MemAvailable: %lld kB", &v) == 1) avail = v;
            else if (sscanf(line, "SwapTotal: %lld kB", &v) == 1) swap_total = v;
            else if (sscanf(line, "SwapFree: %lld kB", &v) == 1) swap_free = v;
            else if (sscanf(line, "ShmemHugePages: %lld kB", &v) == 1) huge = v;
            else if (sscanf(line, "ShmemPmdMapped: %lld kB", &v) == 1) whole = v;
        }
        fclose(f);
        if (total > 0 && avail >= 0) fprintf(out, " | tablet: %lld of %lld MB of memory available", avail >> 10, total >> 10);
        long back = hv_vm_balloon(-1);
        if (back >= 0) fprintf(out, ", %ld MB given back by the Mac (balloon)", back);
        /* Settings > Huge pages: how much shared memory (the Mac's RAM is nearly all of it) lies in 2 MB pages,
           and how much of that a process maps as such, which is what spares the TLB. Shown while asked for,
           0 included: "0 MB" is the answer where the kernel gave none (the tablet, build 57, On: no figure). */
        if (huge > 0 || (huge == 0 && getenv("HV_RAM_THP")))
            fprintf(out, ", %lld MB in huge pages (%lld MB mapped whole)", huge >> 10, whole > 0 ? whole >> 10 : 0);
        if (swap_total > 0 && swap_free >= 0) fprintf(out, ", %lld of %lld MB of swap used", (swap_total - swap_free) >> 10, swap_total >> 10);
    }
    /* The engine's own page faults since the last line, and those of them that had to wait for a page to come
       back from swap or storage (/proc/self/stat: minflt and majflt, the 10th and 12th fields). Android lets an
       app read these where it refuses /proc/vmstat (the tablet, 2026-11-13: no swap figures in the log). A fault
       that waits stops one of the Mac's CPUs for as long. */
    f = fopen("/proc/self/stat", "r");
    if (f) {
        static unsigned long long last_minor, last_major;
        static int have;
        char text[1024];
        size_t n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        text[n] = 0;
        const char *after = strrchr(text, ')'); /* the process's name may hold anything, spaces and brackets too */
        unsigned long long minor = 0, major = 0;
        if (after && sscanf(after + 1, " %*c %*d %*d %*d %*d %*d %*u %llu %*u %llu", &minor, &major) == 2) {
            if (have) fprintf(out, ", the engine took %llu page faults, %llu of them waiting for swap or storage", minor - last_minor, major - last_major);
            last_minor = minor, last_major = major, have = 1;
        }
    }
    /* What the tablet moved through swap since the last line (/proc/vmstat counts pages since boot), and the
       page faults that had to wait for it: on a tablet short of memory every page that comes back is unpacked
       on the same cores the Mac's CPUs run on, while one of them stands still. */
    f = fopen("/proc/vmstat", "r");
    if (f) {
        static long long last_in = -1, last_out, last_major;
        char line[160];
        long long in = -1, outp = -1, major = -1, v;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "pswpin %lld", &v) == 1) in = v;
            else if (sscanf(line, "pswpout %lld", &v) == 1) outp = v;
            else if (sscanf(line, "pgmajfault %lld", &v) == 1) major = v;
        }
        fclose(f);
        if (in >= 0 && outp >= 0) {
            long long page = sysconf(_SC_PAGESIZE);
            if (last_in >= 0)
                fprintf(out, " (%lld MB swapped in and %lld MB out since the last line, %lld page faults waited for storage or swap)",
                        (in - last_in) * page >> 20, (outp - last_out) * page >> 20, major >= 0 ? major - last_major : 0);
            last_in = in, last_out = outp, last_major = major;
        }
    }
    f = fopen("/proc/pressure/memory", "r");
    if (f) {
        char line[160];
        double some = -1, full = -1, v;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "some avg10=%lf", &v) == 1) some = v;
            else if (sscanf(line, "full avg10=%lf", &v) == 1) full = v;
        }
        fclose(f);
        if (some >= 0) fprintf(out, ", waiting for memory %.0f%% of the time (everything stalled %.0f%%)", some, full < 0 ? 0 : full);
    }
    long long hottest = -1;
    for (int z = 0; z < 120; z++) {
        char path[96];
        snprintf(path, sizeof path, "/sys/class/thermal/thermal_zone%d/temp", z);
        long long milli = file_number(path);
        if (milli > 1000 && milli < 130000 && milli > hottest) hottest = milli; /* millidegrees; skips unset and absurd ones */
    }
    if (hottest > 0) fprintf(out, ", hottest sensor %lld C", hottest / 1000);
    /* The last CPU is the fastest kind on these chips: its allowed top frequency against its real one. */
    long ncpu = sysconf(_SC_NPROCESSORS_CONF);
    if (ncpu > 0) {
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%ld/cpufreq/scaling_max_freq", ncpu - 1);
        long long allowed = file_number(path);
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%ld/cpufreq/cpuinfo_max_freq", ncpu - 1);
        long long top = file_number(path);
        if (allowed > 0 && top > 0) {
            if (allowed < top) fprintf(out, ", fastest core held to %.1f of %.1f GHz", allowed / 1e6, top / 1e6);
            else fprintf(out, ", fastest core not held back");
        }
    }
}

static void usage(void) {
    fprintf(stderr,
            "usage (both forms also take --engine jit|gunyah): hengevm-android --install FOLDER [--release 15.6.1] [--ipsw FILE] [--disk-gb 64] [--rom FILE] [--cache DIR] [--ram MB] [--cpus N]\n"
            "   or: hengevm-android --mac FOLDER (exported from Henge on iOS) [options]\n"
            "   or: hengevm-android --machine ipados --ipados-dir FOLDER [--ram MB (5120)] [--cpus N (4)] [--data-gb N (16)] [--screen WxH (2048x2732)] [--gpu none|reims] [--vnc PORT (5900)]\n"
            "                       (experimental: DroidVM's iPadOS board on Gunyah, see docs/IPADOS.md)\n"
            "   or: hengevm-android --machine ipados --install-ipados FOLDER   (os.img and systemos.img from Apple's restore image)\n"
            "   or: hengevm-android --machine ipados --build-ipados-data FOLDER --data-uuid UUID [--seed-gb N (2)]\n"
            "                       (the Data seed, FOLDER/data-seed.dbr, from FOLDER/os.img; UUID is the kernel's owner Data volume)\n"
            "   or: hengevm-android --rom AVPBooter.vmapple2.bin --disk Disk.img --aux AuxiliaryStorage\n"
            "                       --ecid N --seed N [--ram MB (4096)] [--cpus N (2)] [--log 0-3] [--jit-mb MB] [--net 0|1]\n"
            "                       [--vnc PORT (5900, 0 = off)] [--gpu on|off|capture|vulkan|reims|applegfx] [--shader-dir DIR]\n"
            "  --gpu off      no paravirtual GPU (experiment: macOS may fall back to a plain framebuffer)\n"
            "  --gpu capture  keep the GPU device and save every shader library and pipeline macOS uses\n"
            "                 (default DIR: shaders/ next to the disk), for building the Vulkan translation\n"
            "  --gpu vulkan   hand the GPU's commands to the Android app's Vulkan renderer through gpu.link\n"
            "                 next to the disk (HV_GPU_LINK overrides); guest RAM stays a named file it maps\n"
            "  --gpu reims    the GPU device is reims-vgpu in the Android app, on Vulkan, through gpu.reims next to\n"
            "                 the disk (HV_GPU_REIMS overrides); guest RAM stays a named file it maps\n"
            "  --gpu applegfx a second, independent GPU host (libapplegfx-vulkan) instead of reims, through\n"
            "                 gpu.applegfx next to the disk (HV_GPU_APPLEGFX overrides); falls back if not built in\n");
    exit(2);
}

/* A Mac exported from Henge on iOS: AVPBooter.vmapple2.bin, auxiliary.bin, disk.img, machine.json. */
static uint64_t json_u64(const char *js, const char *key) {
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *k = strstr(js, pat);
    if (!k || !(k = strchr(k + strlen(pat), ':'))) return 0;
    return strtoull(k + 1, NULL, 10);
}

static void load_mac(HvVmConfig *vc, const char *dir) {
    static char rom[1024], aux[1024], disk[1024], info[1024], js[4096];
    snprintf(rom, sizeof rom, "%s/AVPBooter.vmapple2.bin", dir);
    snprintf(aux, sizeof aux, "%s/auxiliary.bin", dir);
    snprintf(disk, sizeof disk, "%s/disk.img", dir);
    snprintf(info, sizeof info, "%s/machine.json", dir);
    vc->rom = rom, vc->aux = aux, vc->disk = disk;
    FILE *f = fopen(info, "r");
    if (!f) { fprintf(stderr, "hengevm: no %s\n", info); exit(1); }
    size_t n = fread(js, 1, sizeof js - 1, f);
    fclose(f);
    js[n] = 0;
    vc->ecid = json_u64(js, "ecid"), vc->seed = json_u64(js, "seed");
    uint64_t ram = json_u64(js, "ramMB");
    if (ram) vc->ram_mb = ram;
    fprintf(stderr, "hengevm: %s: ECID %llu, %llu MB\n", dir, (unsigned long long)vc->ecid, (unsigned long long)vc->ram_mb);
}

/* The boot ROM at path, from the download cache when it holds a genuine one, else from Apple; the
   cache keeps a copy so the next install or run needs no network. */
static int ensure_rom(const char *path, const char *cache) {
    char cached[1100], cmd[2400];
    if (cache) {
        snprintf(cached, sizeof cached, "%s/AVPBooter.vmapple2.bin", cache);
        if (hv_fetch_boot_rom(cached) != 0) return -1;
        if (strcmp(cached, path)) {
            snprintf(cmd, sizeof cmd, "cp '%s' '%s'", cached, path);
            if (system(cmd) != 0) return -1;
        }
        return 0;
    }
    return hv_fetch_boot_rom(path);
}

static volatile int install_done = -2;
/* A failed install leaves nothing worth flushing, and the engine must not linger as "Running"
   with the restore tools' last lines unwritten: if the Mac has not stopped in 20 s, leave. */
static void *install_watchdog(void *arg) {
    (void)arg;
    sleep(20);
    fprintf(stderr, "henge: the engine did not stop after the failed install; exiting\n");
    fflush(stdout);
    _exit(1);
}
/* Every 30 s (installing or booting), where each guest CPU is, what the disk and GPU did, and who owns the USB port.
   A boot that gives no serial output still shows here whether the kernel runs (EL1 PCs at 0xfffffe..., blocks
   climbing), spins in one place, sleeps (blocks flat), stopped (halted), and whether it does disk or GPU work.
   Idle is the same PC on every CPU with a few thousand blocks: that alone is not a hang. A hang is no CPU moving
   off its PC and no disk or GPU work for 2 minutes; then each CPU's registers go to the log, once per hang. */
static int heartbeat_no_cpus; /* Gunyah runs the CPU: its state is not ours to read */

/* The Mac's CPUs on the tablet's fast cores. A phone's cores are of two or three speeds (the Mi Pad 7: one
   at 2.8 GHz, four at 2.6, three at 1.9), and nothing kept a guest CPU's thread, which translates and runs
   the Mac's code flat out, off the slow ones. HV_CPU_ANY=1 leaves them where Android puts them. host/vm.c
   calls this (weak there).

   0.3.56: each of the Mac's CPUs has a fast core of its own, where there are as many (HV_CPU_PIN=0: any of the
   fast cores, as before). The four threads floated over the five fast cores: the log's "waited for a core" was
   3 to 10% of their time, and a thread that moves leaves its core's caches behind. The Mac's CPU 0 takes the
   fastest core (it is the one that polls the devices too), the others the next ones down, highest core number
   first, so what is left over is the lowest-numbered fast core: nothing of the engine's runs there, which
   leaves it to the app's GPU threads (the app keeps Android's other groups off the Mac's cores with root:
   VmService.coreTuning, which reckons the same cores by the same rule). The engine's other threads (disks,
   network, sound, VNC, the heartbeat) are kept to the slow cores: they wait more than they work. Not while
   installing, where the restore tools' threads do the work.

   0.3.61: the big core left out. Where one core is faster than all the others (the Mi Pad 7's 2.8 GHz X4) and
   the next ones are enough for the Mac's CPUs, it goes to the end of the order: the Mac's CPUs take the next
   speed down (2.6 GHz) and the big core is left to the app's GPU threads and Android. It heats fastest and
   the whole cluster throttles with it (the 0.3.59 log: 95-99 C in five minutes, 2.7 GHz down to 1.7), so a
   7% lower clock that holds beats one that falls. HV_CPU_PRIME=1 (Settings > Big core: Use): as before. */
static cpu_set_t fast_set, slow_set;
static int fast_count, fast_total, slow_count;
static int fast_order[64];              /* the fast cores, fastest first, of one speed the highest number first */
static long core_khz[64];
static pid_t fast_tids[HV_MAX_CPUS];
static cpu_set_t own_set[HV_MAX_CPUS];  /* what each of those threads is bound to */
static int fast_ntids;
static int pin_cores, pin_helpers;      /* a core of its own per CPU; the other threads on the slow cores */
int hv_runner_installing;               /* set by main before any thread is made */

/* The engine's threads that are not the Mac's CPUs, onto the slow cores. New ones are found at the next pass. */
static void helpers_to_slow(void) {
    if (!pin_helpers || !slow_count) return;
    DIR *d = opendir("/proc/self/task");
    if (!d) return;
    int n = __atomic_load_n(&fast_ntids, __ATOMIC_ACQUIRE);
    if (n > HV_MAX_CPUS) n = HV_MAX_CPUS;
    for (struct dirent *e; (e = readdir(d)) != NULL;) {
        pid_t tid = (pid_t)atoi(e->d_name);
        if (tid <= 0) continue;
        int cpu_thread = 0;
        for (int k = 0; k < n; k++) cpu_thread |= fast_tids[k] == tid;
        if (!cpu_thread) sched_setaffinity(tid, sizeof slow_set, &slow_set);
    }
    closedir(d);
}

/* Again, now and then: Android (or the app, moving the engine into the top-app group with root) may move
   the process between scheduling groups, and Linux 6.1 gives every thread the new group's cores when it does. */
static void *fast_again(void *unused) {
    (void)unused;
    for (int i = 0;; i++) {
        sleep(i < 4 ? 3 : 30);
        int n = __atomic_load_n(&fast_ntids, __ATOMIC_ACQUIRE);
        for (int k = 0; k < n && k < HV_MAX_CPUS; k++) sched_setaffinity(fast_tids[k], sizeof own_set[k], &own_set[k]);
        helpers_to_slow();
        if (i == 1 && pin_helpers && slow_count)
            fprintf(stderr, "hengevm: the engine's other threads (disks, network, sound) are kept to the %d slow cores\n", slow_count);
    }
    return NULL;
}
static pthread_once_t fast_once = PTHREAD_ONCE_INIT;
static void fast_find(void) {
    long lo = 0, hi = 0;
    int n = 0;
    for (; n < 64; n++) {
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", n);
        FILE *f = fopen(path, "r");
        if (!f) break;
        if (fscanf(f, "%ld", &core_khz[n]) != 1) core_khz[n] = 0;
        fclose(f);
        if (!n || core_khz[n] < lo) lo = core_khz[n];
        if (core_khz[n] > hi) hi = core_khz[n];
    }
    fast_total = n;
    CPU_ZERO(&fast_set);
    CPU_ZERO(&slow_set);
    if (!n || lo == hi) return; /* unreadable, or all of one speed: nothing to choose */
    for (int i = 0; i < n; i++) {
        if (core_khz[i] > lo) CPU_SET(i, &fast_set), fast_order[fast_count++] = i;
        else CPU_SET(i, &slow_set), slow_count++;
    }
    /* Fastest first; of one speed, the highest number first (insertion sort: a handful of cores). */
    for (int i = 1; i < fast_count; i++)
        for (int k = i; k > 0; k--) {
            int a = fast_order[k - 1], b = fast_order[k];
            if (core_khz[a] > core_khz[b] || (core_khz[a] == core_khz[b] && a > b)) break;
            fast_order[k - 1] = b, fast_order[k] = a;
        }
    const char *prime = getenv("HV_CPU_PRIME");
    if (!(prime && *prime == '1') && fast_count >= 2 && core_khz[fast_order[0]] > core_khz[fast_order[1]] &&
        fast_count - 1 >= hv_vm_ncpus()) {
        int big = fast_order[0];
        memmove(fast_order, fast_order + 1, (size_t)(fast_count - 1) * sizeof fast_order[0]);
        fast_order[fast_count - 1] = big;
        CPU_CLR(big, &fast_set); /* not for the Mac's CPUs even where they are not bound one by one */
        fprintf(stderr, "hengevm: the big core %d (%.1f GHz) is left out of the Mac's CPUs (Settings > Big core)\n", big, core_khz[big] / 1e6);
    }
    const char *pin = getenv("HV_CPU_PIN");
    pin_cores = !(pin && *pin == '0') && hv_vm_ncpus() <= fast_count;
    pin_helpers = pin_cores && !hv_runner_installing;
    /* 0.3.125, Gunyah (HV_CPU_HELPERS_SLOW=1): the Mac's CPUs float over the fast cores there, and the engine's
       other threads floated over them too; the logs' "waited for a core" is 11 to 20% of the CPUs' time. The other
       threads go to the slow cores as they do with the JIT's one core each. */
    const char *hs = getenv("HV_CPU_HELPERS_SLOW");
    if (hs && *hs == '1' && !hv_runner_installing && slow_count) pin_helpers = 1;
    pthread_t th;
    if (pthread_create(&th, NULL, fast_again, NULL) == 0) pthread_detach(th);
}
/* The cores the Mac's CPUs may run on, a bit each (0: no fast and slow cores to tell apart). */
uint64_t hv_runner_mac_cores(void) {
    if (getenv("HV_CPU_ANY")) return 0;
    pthread_once(&fast_once, fast_find);
    uint64_t m = 0;
    for (int i = 0; i < 64 && i < fast_total; i++)
        if (CPU_ISSET(i, &fast_set)) m |= 1ull << i;
    return m;
}

void hv_host_cpu_thread(void) {
    if (getenv("HV_CPU_ANY")) return;
    pthread_once(&fast_once, fast_find);
    if (!fast_count) return;
    static int said;
    int index = hv_vm_this_cpu();
    cpu_set_t own = fast_set;
    int core = -1;
    if (pin_cores && index >= 0 && index < fast_count) {
        core = fast_order[index];
        CPU_ZERO(&own);
        CPU_SET(core, &own);
    }
    int slot = __atomic_fetch_add(&fast_ntids, 1, __ATOMIC_ACQ_REL);
    if (slot < HV_MAX_CPUS) own_set[slot] = own, fast_tids[slot] = gettid();
    int rc = sched_setaffinity(0, sizeof own, &own);
    if (rc != 0 && core >= 0) { /* that core is not ours to have (offline, or not in Android's set for us): any fast one */
        fprintf(stderr, "hengevm: the Mac's CPU %d could not be given core %d (%s); it runs on any fast core\n", index, core, strerror(errno));
        own = fast_set, core = -1;
        if (slot < HV_MAX_CPUS) own_set[slot] = own;
        rc = sched_setaffinity(0, sizeof own, &own);
    }
    if (core >= 0) {
        fprintf(stderr, "hengevm: the Mac's CPU %d has core %d of its own (%.1f GHz)\n", index, core, core_khz[core] / 1e6);
        if (!__atomic_exchange_n(&said, 1, __ATOMIC_ACQ_REL)) {
            char left[160] = "";
            size_t m = 0;
            for (int k = hv_vm_ncpus(); k < fast_count && m < sizeof left - 8; k++)
                m += (size_t)snprintf(left + m, sizeof left - m, "%s%d", m ? ", " : "", fast_order[k]);
            fprintf(stderr, "hengevm: %d fast cores of %d for the Mac's %d CPUs, one each; %s%s\n", hv_vm_ncpus(), fast_total, hv_vm_ncpus(),
                    left[0] ? "left to the app's GPU threads: core " : "no fast core is left over", left);
        }
    } else if (!__atomic_exchange_n(&said, 1, __ATOMIC_ACQ_REL)) {
        if (rc == 0) fprintf(stderr, "hengevm: the Mac's CPUs run on the tablet's %d fast cores of %d, not one each (Settings > Cores for the Mac)\n",
                             CPU_COUNT(&fast_set), fast_total);
        else fprintf(stderr, "hengevm: could not keep the Mac's CPUs on the fast cores: %s\n", strerror(errno));
    }
}
static void dump_cpu(int i, HvCpu *c) {
    fprintf(stderr, "henge: stuck? cpu%d EL%u pc %llx sp %llx x29 %llx x30 %llx | elr %llx spsr %llx esr %llx far %llx | "
                    "x0 %llx x1 %llx x2 %llx x3 %llx daif %llx\n",
            i, c->el, (unsigned long long)c->pc, (unsigned long long)c->sp, (unsigned long long)c->x[29],
            (unsigned long long)c->x[30], (unsigned long long)c->elr_el1, (unsigned long long)c->spsr_el1,
            (unsigned long long)c->esr_el1, (unsigned long long)c->far_el1, (unsigned long long)c->x[0],
            (unsigned long long)c->x[1], (unsigned long long)c->x[2], (unsigned long long)c->x[3], (unsigned long long)c->daif);
}
/* How long the Mac's CPU threads ran and how long they stood ready with no core to run on, since the last line
   (/proc/self/task/<tid>/schedstat: run time and run-queue wait, in ns). A CPU thread that waits has lost its
   core to another thread: the app's GPU threads, Android. What is left of the interval it slept (the Mac idle,
   or a page fault). */
static void cpu_threads_state(FILE *out) {
    static uint64_t last_run[HV_MAX_CPUS], last_wait[HV_MAX_CPUS];
    static struct timespec last_t;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    double dt = last_t.tv_sec ? (double)(t.tv_sec - last_t.tv_sec) + (t.tv_nsec - last_t.tv_nsec) / 1e9 : 0;
    last_t = t;
    int n = __atomic_load_n(&fast_ntids, __ATOMIC_ACQUIRE), read = 0;
    if (n > HV_MAX_CPUS) n = HV_MAX_CPUS;
    double ran = 0, waited = 0;
    for (int k = 0; k < n; k++) {
        char path[64];
        snprintf(path, sizeof path, "/proc/self/task/%d/schedstat", (int)fast_tids[k]);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        unsigned long long run = 0, wait = 0;
        if (fscanf(f, "%llu %llu", &run, &wait) == 2) {
            if (last_run[k] || last_wait[k]) ran += (run - last_run[k]) / 1e9, waited += (wait - last_wait[k]) / 1e9, read++;
            last_run[k] = run, last_wait[k] = wait;
        }
        fclose(f);
    }
    if (read && dt > 0)
        fprintf(out, " | the Mac's %d CPU threads ran %.0f%% of the time and waited %.1f%% of it for a core", read,
                100.0 * ran / (dt * read), 100.0 * waited / (dt * read));
}

static void *install_heartbeat(void *arg) {
    (void)arg;
    uint64_t last[HV_MAX_CPUS] = {0}, last_pc[HV_MAX_CPUS] = {0};
    uint64_t last_disk = 0, last_gpu = 0, last_wait = 0;
    uint64_t last_busy = 0, last_fl = 0, last_flus = 0, last_spared = 0, last_tr = 0, last_full = 0, last_drop = 0, last_part = 0;
    int still = 0, reported = 0;
    for (int t = 30; install_done == -2; t += 30) {
        sleep(30);
        HvVmapple *b = hv_vm_board();
        HvVirtioUsb *u = b->vusb;
        int moved = 0;
        fprintf(stderr, "henge: guest %d s:", t);
        for (int i = 0; i < hv_vm_ncpus() && !heartbeat_no_cpus; i++) {
            HvCpu *c = hv_vm_cpu(i);
            uint64_t n = c->icount;
            if (c->halted) fprintf(stderr, " cpu%d stopped at %llx", i, (unsigned long long)c->pc);
            else if (c->off) fprintf(stderr, " cpu%d off", i);
            else {
                fprintf(stderr, " cpu%d EL%u %llx +%llu", i, c->el, (unsigned long long)c->pc,
                        (unsigned long long)(n - last[i]));
                if (c->pc != last_pc[i]) moved = 1;
            }
            last[i] = n, last_pc[i] = c->pc;
        }
        uint64_t disk = (b->root_blk ? b->root_blk->requests : 0) + (b->aux_blk ? b->aux_blk->requests : 0);
        uint64_t cmds = 0, swaps = 0;
        if (b->pvg) {
            hv_pvg_lite_activity(b->pvg, &cmds, &swaps);
            fprintf(stderr, " | disk +%llu | gpu +%llu cmds, %llu frames", (unsigned long long)(disk - last_disk),
                    (unsigned long long)(cmds - last_gpu), (unsigned long long)swaps);
        } else { /* Graphics: reims: the device is the app's; count what crosses to it */
            hv_pvg_reims_activity(&cmds, &swaps);
            /* How long the Mac's CPUs stood waiting for the app's GPU to answer a register, of this
               interval's 30 s per CPU: what the GPU costs the Mac, apart from the CPU's own slowness. */
            uint64_t wait = hv_pvg_reims_wait_ns();
            fprintf(stderr, " | disk +%llu | gpu (reims) +%llu register accesses, %llu interrupts, CPUs waited %.1f s on it (awake up to %d us)",
                    (unsigned long long)(disk - last_disk), (unsigned long long)(cmds - last_gpu), (unsigned long long)swaps,
                    (wait - last_wait) / 1e9, hv_pvg_reims_spin_us());
            last_wait = wait;
            {
                static uint64_t was[9];
                uint64_t v[9], d[9];
                hv_pvg_reims_wait_split(v);
                for (int i = 0; i < 9; i++) d[i] = v[i] - was[i], was[i] = v[i];
                fprintf(stderr, " [waits: %llu answered awake (%.0f us each), %llu slept for (%.0f us each); of them %llu for the "
                                "CPU's own write before (%.0f us each, %llu slept for)]",
                        (unsigned long long)d[0], d[0] ? d[1] / 1e3 / (double)d[0] : 0.0, (unsigned long long)d[2],
                        d[2] ? d[3] / 1e3 / (double)d[2] : 0.0, (unsigned long long)d[4], d[4] ? d[5] / 1e3 / (double)d[4] : 0.0,
                        (unsigned long long)d[6]);
                fprintf(stderr, " [posting an access took %.0f us each, %.1f s in all]", d[7] ? d[8] / 1e3 / (double)d[7] : 0.0, d[8] / 1e9);
            }
        }
        if (disk != last_disk || cmds != last_gpu) moved = 1;
        last_disk = disk, last_gpu = cmds;
        {
            /* The disk's time and the JIT's upkeep, of this 30 s: requests' time in the workers, syncs of flash
               (and those spared, nothing having been written), blocks translated, and translations thrown away
               (all of them: "full"). */
            uint64_t busy = 0, fl = 0, flus = 0, spared = 0;
            HvVirtioBlk *bl[2] = {b->root_blk, b->aux_blk};
            for (int i = 0; i < 2; i++) {
                if (!bl[i]) continue;
                busy += __atomic_load_n(&bl[i]->busy_us, __ATOMIC_RELAXED), fl += __atomic_load_n(&bl[i]->flushes, __ATOMIC_RELAXED);
                flus += __atomic_load_n(&bl[i]->flush_us, __ATOMIC_RELAXED);
                spared += __atomic_load_n(&bl[i]->disk->flushes_spared, __ATOMIC_RELAXED);
            }
            HvMachine *m = hv_vm_machine();
            fprintf(stderr, " | disk time %.1f s, %llu flushes (%.1f s, %llu spared) | jit +%llu blocks, %llu drops (%llu of one part of %d), %.0f MB in use (%.0f MB given back at flushes, %.0f MB of tables)",
                    (busy - last_busy) / 1e6, (unsigned long long)(fl - last_fl), (flus - last_flus) / 1e6,
                    (unsigned long long)(spared - last_spared), (unsigned long long)(m->stats.translations - last_tr),
                    (unsigned long long)(m->stats.block_flushes - last_drop), (unsigned long long)(m->stats.part_drops - last_part),
                    m->parts >= 2 ? m->parts : 1, (double)hv_jit_live_words(m) * 4 / (1 << 20), (double)m->jit.released / (1 << 20), (double)m->stats.tables_released / (1 << 20));
            /* What the translating costs and what it translates (0.3.54; the counters are core/dispatch.c's): the
               time in the translator of all CPUs together; how many of the blocks were in the cache before its
               last drop (the same code again: the cache is smaller than what the Mac runs) and how many of those
               at the same place in the Mac's memory (the rest moved: the Mac paged it out and in); a block's size
               in the Mac's instructions and in bytes of the cache; code pages the Mac wrote over (their blocks die
               at once and their space with them until the next drop), blocks two CPUs made at once, and how much
               of what the last drops threw away was dead already. */
            static HvStats was, now;
            now = m->stats;
            uint64_t tr = now.translations - was.translations;
            uint64_t words = (now.words_inline - was.words_inline) + (now.words_ool - was.words_ool) + (now.words_pool - was.words_pool);
            uint64_t sampled = now.drop_sampled - was.drop_sampled;
            if (tr)
                fprintf(stderr, "; translating took %.2f s of the CPUs' time; %.0f%% of the blocks were in the cache before its last drop (%.0f%% at the same "
                                "memory); a block is %.1f instructions, %.0f bytes; %llu code pages written over, %llu blocks made twice",
                        (now.translate_ticks - was.translate_ticks) / 24e6, 100.0 * (now.retrans_va - was.retrans_va) / tr,
                        100.0 * (now.retrans_vapa - was.retrans_vapa) / tr, (double)(now.translated_insns - was.translated_insns) / tr,
                        4.0 * words / tr, (unsigned long long)(now.flush_smc - was.flush_smc),
                        (unsigned long long)(now.dup_translations - was.dup_translations));
            if (sampled) fprintf(stderr, "; %.0f%% of what was dropped was dead already", 100.0 * (now.drop_stale - was.drop_stale) / sampled);
            was = now;
            last_busy = busy, last_fl = fl, last_flus = flus, last_spared = spared;
            last_tr = m->stats.translations, last_full = m->stats.flush_full, last_drop = m->stats.block_flushes, last_part = m->stats.part_drops;
        }
        cpu_threads_state(stderr);
        host_state(stderr);
        if (u) fprintf(stderr, " | usb: %s, kernel driver %s (status %#x)", u->rom_on ? "iBoot has it" : "iBoot let go",
                       u->pci_on ? "on" : "not started", u->vio.status);
        fputc('\n', stderr);
        static int beats;
        if (beats++ % 2 == 1) memory_line(stderr);
        if (heartbeat_no_cpus) continue;
        still = moved ? 0 : still + 1;
        if (moved) reported = 0;
        if (still >= 4 && !reported) { /* 2 minutes without anything moving */
            reported = 1;
            for (int i = 0; i < hv_vm_ncpus(); i++) {
                HvCpu *c = hv_vm_cpu(i);
                if (!c->halted && !c->off) dump_cpu(i, c);
            }
        }
    }
    return NULL;
}
static void on_install(int step, double p, void *user) {
    (void)user;
    static const char *names[] = {"detecting", "preparing", "sending the system", "verifying", "flashing firmware",
                                  "flashing", "updating", "finishing"};
    static int last = -1, lastpct = -1;
    if (step == HV_INSTALL_DONE || step == HV_INSTALL_FAILED) {
        install_done = step == HV_INSTALL_DONE ? 0 : -1;
        fprintf(stderr, "\nhenge: install %s\n", step == HV_INSTALL_DONE ? "finished" : "FAILED");
        fflush(stdout);
        if (step == HV_INSTALL_FAILED) {
            pthread_t t;
            if (pthread_create(&t, NULL, install_watchdog, NULL) == 0) pthread_detach(t);
        }
        hv_vm_stop();
        return;
    }
    int pct = (int)(p * 100);
    if (step != last || pct / 5 != lastpct / 5) {
        fprintf(stderr, "\rhenge: install: %s %d%%      ", step >= 0 && step < 8 ? names[step] : "working", pct);
        last = step, lastpct = pct;
    }
}

static volatile sig_atomic_t stopping;
static void on_signal(int sig) {
    (void)sig;
    if (stopping++) _exit(130);
    hv_vm_stop();
}

/* 0.3.112: Stop asks macOS to shut down (SIGUSR2) instead of ending it. A Mac ended by a kill shows "your computer
   was shut down because of a problem" at its next start (0.3.111's black box after a Stop). vmapple's power button
   (PL061 pin 3, where QEMU wires it) is pressed for 0.3 s: macOS asks "Are you sure you want to shut down your computer
   now?", whose default button is Shut Down, and Return is pressed 5 s later for a screen nobody sees (a Mac taken back
   without its GPU). macOS then shuts down as from its menu: apps quit, disks unmounted, "CPU halted". The app ends the
   engine itself if macOS has not shut down within 90 s (an app asking to save, the question cancelled), or at a second
   Stop. The pin is driven from this thread while the CPUs may read the GPIO block: a level the device's next update
   picks up, as a host input pin is. */
static sem_t power_asked;
static void on_power_signal(int sig) {
    (void)sig;
    sem_post(&power_asked); /* async-signal-safe: the presser does the work */
}

static void *power_thread(void *unused) {
    (void)unused;
    for (;;) {
        while (sem_wait(&power_asked) != 0) {}
        HvVmapple *b = hv_vm_board();
        if (stopping || !b || !b->gpio) continue;
        fprintf(stderr, "hengevm: the power button pressed: macOS asks to shut down (Shut Down is its default)\n");
        hv_pl061_set_input(b->gpio, 3, 1);
        usleep(300000);
        hv_pl061_set_input(b->gpio, 3, 0);
        sleep(5);
        if (stopping) continue;
        fprintf(stderr, "hengevm: Return pressed for macOS's shut down question\n");
        hv_vm_key_hid(0x28, 1); /* HID usage 0x28: Return */
        usleep(80000);
        hv_vm_key_hid(0x28, 0);
    }
    return NULL;
}

/* Settings > Instant resume (upstream's, host/snapshot.c). The app stops the Mac with SIGUSR1 instead of SIGTERM:
   it is paused at a block boundary, its disks flushed and idle, and the whole machine (CPUs, RAM, devices) written
   to HV_RESUME_FILE; the next start with the same Mac, settings and build of the engine picks it up from there
   instead of booting. A file is used once: the Mac's disk moves on past it as soon as it runs. */
static const char *resume_file, *resume_ident;
static sem_t save_asked, save_done;
static volatile int save_result = -1;
static volatile sig_atomic_t save_requested;

static void on_save_signal(int sig) {
    (void)sig;
    if (save_requested++ || stopping) return;
    sem_post(&save_asked); /* async-signal-safe: the saver does the work */
}

static void *saver_thread(void *unused) {
    (void)unused;
    sem_wait(&save_asked);
    char err[256] = "";
    fprintf(stderr, "hengevm: instant resume: pausing the Mac to save it\n");
    if (hv_vm_pause() != 0) {
        fprintf(stderr, "hengevm: instant resume: the Mac stopped by itself instead\n");
        save_result = -1;
    } else {
        save_result = hv_snapshot_save(resume_file, resume_ident, err, sizeof err);
        fprintf(stderr, "hengevm: instant resume: %s\n", save_result ? err : "saved");
    }
    sem_post(&save_done);
    return NULL;
}

/* The ident a file is valid for: the app's (its build, the Mac's folder) and this machine's shape. */
static void resume_setup(const HvVmConfig *vc) {
    const char *f = getenv("HV_RESUME_FILE");
    if (!f || !*f) return;
    static char ident[512];
    const char *app = getenv("HV_RESUME_IDENT");
    snprintf(ident, sizeof ident, "%s|%s|%llu MB|%d CPUs", app ? app : "", vc->disk ? vc->disk : "", (unsigned long long)vc->ram_mb,
             vc->ncpus);
    resume_file = f, resume_ident = ident;
    sem_init(&save_asked, 0, 0);
    sem_init(&save_done, 0, 0);
    pthread_t t;
    if (pthread_create(&t, NULL, saver_thread, NULL) == 0) pthread_detach(t);
}

/* 1 if the Mac was picked up from the file (removed either way: a file is good for one start). */
static int resume_restore(void) {
    if (!resume_file || access(resume_file, F_OK) != 0) return 0;
    uint64_t bytes = 0;
    int64_t saved_at = 0;
    char err[256] = "";
    int ok = hv_snapshot_check(resume_file, resume_ident, &bytes, &saved_at) == 0 &&
             hv_snapshot_restore(resume_file, resume_ident, err, sizeof err) == 0;
    if (!ok) fprintf(stderr, "hengevm: instant resume: not resumed (%s): booting\n", err[0] ? err : "a file from another Mac, setting or build");
    unlink(resume_file);
    return ok;
}

/* 0.3.90: a Gunyah engine runs as root, so it outlives the app when Android kills the app (an update, the low-memory
   killer): it keeps its VM, the reserved RAM shared into it, and the VNC and sound ports. The next start then could not
   share that RAM ("Invalid argument") or bind the ports. Any other engine still running is ended first (it holds a
   VM that is no use to anyone), and its VM's memory is given back once its descriptors close. */
static void end_stale_engines(void) {
    DIR *d = opendir("/proc");
    if (!d) return;
    pid_t me = getpid(), mine[16];
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < 16) {
        pid_t pid = (pid_t)atoi(e->d_name);
        if (pid <= 1 || pid == me) continue;
        char path[64], cmd[512];
        snprintf(path, sizeof path, "/proc/%d/cmdline", (int)pid);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        size_t len = fread(cmd, 1, sizeof cmd - 1, f);
        fclose(f);
        cmd[len] = 0;
        const char *base = strrchr(cmd, '/');
        base = base ? base + 1 : cmd;
        if (strcmp(base, "libhengevm.so") && strcmp(base, "hengevm") && strcmp(base, "hengevm-android")) continue;
        fprintf(stderr, "hengevm: an engine from an earlier start is still running (pid %d, %s): ending it\n", (int)pid, cmd);
        kill(pid, SIGTERM);
        mine[n++] = pid;
    }
    closedir(d);
    for (int i = 0; i < n; i++) {
        char path[32];
        snprintf(path, sizeof path, "/proc/%d", (int)mine[i]);
        for (int t = 0; t < 50 && access(path, F_OK) == 0; t++) usleep(100000);
        if (access(path, F_OK) == 0) {
            kill(mine[i], SIGKILL);
            for (int t = 0; t < 50 && access(path, F_OK) == 0; t++) usleep(100000);
        }
        fprintf(stderr, "hengevm: pid %d %s\n", (int)mine[i], access(path, F_OK) == 0 ? "did not end: reboot the tablet" : "ended");
    }
    if (n) sleep(1); /* its VM torn down, its memory reclaimed */
}

/* --machine ipados: the iPadOS machine (host/droidvm.c), its own VM on Gunyah. Nothing of the Mac's is set up. */
static volatile sig_atomic_t ipados_stopping;
static void on_ipados_signal(int sig) {
    (void)sig;
    if (ipados_stopping++) _exit(130);
    hv_droidvm_stop();
}
/* --build-ipados-data FOLDER: the Data seed from FOLDER/os.img (android/ipados_data.c), and seed.json beside it. */
static int build_ipados_data(int argc, char **argv, const char *dir) {
    const char *uuid_s = NULL;
    int gib = 2;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--data-uuid")) uuid_s = argv[i + 1];
        else if (!strcmp(argv[i], "--seed-gb")) gib = atoi(argv[i + 1]);
    }
    uint8_t uuid[16];
    if (!uuid_s || strlen(uuid_s) != 36 ||
        sscanf(uuid_s, "%2hhx%2hhx%2hhx%2hhx-%2hhx%2hhx-%2hhx%2hhx-%2hhx%2hhx-%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx", &uuid[0], &uuid[1],
               &uuid[2], &uuid[3], &uuid[4], &uuid[5], &uuid[6], &uuid[7], &uuid[8], &uuid[9], &uuid[10], &uuid[11], &uuid[12],
               &uuid[13], &uuid[14], &uuid[15]) != 16) {
        fprintf(stderr, "hengevm: --build-ipados-data needs --data-uuid UUID (the kernel's owner Data volume UUID)\n");
        return 2;
    }
    char os_img[4096], out[4096], rec[4096];
    snprintf(os_img, sizeof os_img, "%s/os.img", dir);
    snprintf(out, sizeof out, "%s/data-seed.dbr", dir);
    snprintf(rec, sizeof rec, "%s/seed.json", dir);
    IpadosDataOptions o = {os_img, out, HV_IPADOS_BUILD, uuid, gib, 0, 0};
    IpadosDataReport r;
    int rc = hv_ipados_data(&o, &r);
    if (!rc) {
        FILE *f = fopen(rec, "w");
        if (!f || fprintf(f, "{\n  \"build\": \"%s\",\n  \"volume_uuid\": \"%s\",\n  \"seed\": \"data-seed.dbr\",\n"
                             "  \"seed_gib\": %d,\n  \"expanded_records\": true,\n  \"files\": %d,\n  \"folders\": %d,\n  \"symlinks\": %d\n}\n",
                          HV_IPADOS_BUILD, uuid_s, gib, r.files, r.folders, r.symlinks) < 0 || fclose(f))
            rc = -1;
    }
    fprintf(stderr, "hengevm: exit %d\n", rc);
    return rc == 0 ? 0 : 1;
}

static int run_ipados(int argc, char **argv) {
    HvDroidvmConfig c = {.ram_mb = 5120, .ncpus = 4, .data_gb = 16};
    int port = 5900;
    const char *gpu = "none";
    for (int i = 1; i + 1 < argc; i += 2) {
        const char *a = argv[i], *v = argv[i + 1];
        if (!strcmp(a, "--ipados-dir")) c.dir = v;
        else if (!strcmp(a, "--install-ipados")) {
            curl_global_init_all();
            int rc = hv_ipados_fetch(v);
            fprintf(stderr, "hengevm: exit %d\n", rc);
            return rc == 0 ? 0 : 1;
        }
        else if (!strcmp(a, "--build-ipados-data")) return build_ipados_data(argc, argv, v);
        else if (!strcmp(a, "--ram")) c.ram_mb = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--cpus")) c.ncpus = atoi(v);
        else if (!strcmp(a, "--data-gb")) c.data_gb = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--vnc")) port = atoi(v);
        else if (!strcmp(a, "--gpu")) gpu = v;
        else if (!strcmp(a, "--screen")) { if (sscanf(v, "%dx%d", &c.screen_w, &c.screen_h) != 2) usage(); }
        else if (strcmp(a, "--machine") && strcmp(a, "--engine")) usage();
    }
    if (!c.dir) usage();
    /* The vCPUs float over the fast cores, as the Mac's do on Gunyah; with the app drawing (3D) the engine's other threads
       keep to the slow ones, and the app's GPU register threads off the vCPUs' cores. */
    setenv("HV_CPU_PIN", "0", 0);
    if (!strcmp(gpu, "reims")) setenv("HV_CPU_HELPERS_SLOW", "1", 0), setenv("HV_REIMS_OFF_MAC_CORES", "1", 0);
    end_stale_engines(); /* one system at a time: a Mac still running holds the RAM and the hypervisor's VM slots */
    signal(SIGINT, on_ipados_signal);
    signal(SIGTERM, on_ipados_signal);
    signal(SIGUSR2, on_ipados_signal);
    static const HvVncGuest guest = {hv_droidvm_frame, hv_droidvm_touch, hv_droidvm_touch_frame, hv_droidvm_key};
    hv_vnc_guest = &guest;
    if (port && hv_vnc_start(port) == 0) fprintf(stderr, "hengevm: display on vnc://127.0.0.1:%d\n", port);
    else if (port) fprintf(stderr, "hengevm: vnc port %d unavailable\n", port);
    if (!strcmp(gpu, "reims")) { /* the app's GPU, as the Mac's (main, below); its link file beside the iPad's disks */
        static char path[1100], mode[32];
        setenv("HV_RAM_FD_RELABEL", "1", 1);
        snprintf(path, sizeof path, "%s/gpu.reims", c.dir);
        setenv("HV_GPU_REIMS", path, 0);
        snprintf(mode, sizeof mode, "%dx%d", c.screen_w ? c.screen_w : 2048, c.screen_h ? c.screen_h : 2732);
        setenv("HV_REIMS_MODE", mode, 0);
        c.gpu_create = hv_reims_board_create, c.gpu_mmio = hv_reims_board_mmio;
    } else if (strcmp(gpu, "none")) usage();
    int rc = hv_droidvm_run(&c);
    fprintf(stderr, "hengevm: exit %d\n", rc);
    return rc == 0 ? 0 : 1;
}

int main(int argc, char **argv) {
    for (int i = 1; i + 1 < argc; i += 2)
        if (!strcmp(argv[i], "--machine")) {
            if (!strcmp(argv[i + 1], "ipados")) return run_ipados(argc, argv);
            if (strcmp(argv[i + 1], "mac")) usage();
        }
    int vnc_port = 5900;
    int stats_seconds = 0; /* --stats N: the engine's own statistics every N s (core/dispatch.c print_stats), as host/main.c has */
    const char *gpu = "on", *shader_dir = NULL, *engine = "jit";
    const char *install_dir = NULL, *release = "15.6.1", *ipsw = NULL, *cache = NULL;
    uint64_t disk_gb = 64;
    HvVmConfig vc = {.aux_offset = 16384, .ram_mb = 4096, .ncpus = 2, .log = 1, .no_net = 0, .no_sound = 0};
    for (int i = 1; i < argc; i++) {
        if (i + 1 >= argc) usage();
        const char *a = argv[i], *v = argv[++i];
        if (!strcmp(a, "--install")) install_dir = v;
        else if (!strcmp(a, "--release")) release = v;
        else if (!strcmp(a, "--ipsw")) ipsw = v;
        else if (!strcmp(a, "--cache")) cache = v;
        else if (!strcmp(a, "--disk-gb")) disk_gb = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--mac")) load_mac(&vc, v);
        else if (!strcmp(a, "--rom")) vc.rom = v;
        else if (!strcmp(a, "--disk")) vc.disk = v;
        else if (!strcmp(a, "--aux")) vc.aux = v;
        else if (!strcmp(a, "--aux-offset")) vc.aux_offset = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--ecid")) vc.ecid = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--seed")) vc.seed = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--ram")) vc.ram_mb = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--cpus")) vc.ncpus = atoi(v);
        else if (!strcmp(a, "--log")) vc.log = atoi(v);
        else if (!strcmp(a, "--vnc")) vnc_port = atoi(v);
        else if (!strcmp(a, "--gpu")) gpu = v;
        else if (!strcmp(a, "--engine")) engine = v;
        else if (!strcmp(a, "--shader-dir")) shader_dir = v;
        else if (!strcmp(a, "--net")) vc.no_net = !atoi(v);
        else if (!strcmp(a, "--sound")) vc.no_sound = !atoi(v);
        else if (!strcmp(a, "--jit-mb")) vc.jit_bytes = (size_t)atoi(v) << 20;
        else if (!strcmp(a, "--stats")) stats_seconds = atoi(v);
        else if (!strcmp(a, "--machine")) { /* mac: this path */ }
        else usage();
    }
    static char rom_path[1100], ipsw_path[1100], work[1100];
    hv_runner_installing = install_dir != NULL; /* the restore tools' threads keep every core (hv_host_cpu_thread) */
    if (install_dir) {
        curl_global_init_all();
        const HvRelease *r = hv_release_find(release);
        if (!ipsw && !r) {
            fprintf(stderr, "henge: unknown release %s; one of:\n", release);
            hv_release_list(stderr);
            return 2;
        }
        uint64_t ecid;
        struct stat st;
        char info[1100];
        snprintf(info, sizeof info, "%s/machine.json", install_dir);
        if (stat(info, &st) != 0 && hv_new_mac(install_dir, "Mac", vc.ram_mb, disk_gb, &ecid) != 0) {
            fprintf(stderr, "henge: cannot create %s\n", install_dir);
            return 1;
        }
        snprintf(rom_path, sizeof rom_path, "%s/AVPBooter.vmapple2.bin", install_dir);
        if (vc.rom) { /* --rom given: use that file instead of fetching */
            char cmd[2300];
            snprintf(cmd, sizeof cmd, "cp '%s' '%s'", vc.rom, rom_path);
            if (strcmp(vc.rom, rom_path) && system(cmd) != 0) return 1;
        } else if (ensure_rom(rom_path, cache) != 0) {
            return 1;
        }
        if (!ipsw) {
            /* In the cache when given, so a reinstall (or a new Mac) reuses the download. */
            snprintf(ipsw_path, sizeof ipsw_path, "%s/%s.ipsw", cache ? cache : install_dir, r->id);
            struct stat have;
            if (stat(ipsw_path, &have) == 0 && have.st_size > 0)
                fprintf(stderr, "henge: using the saved %s (%s)\n", r->name, ipsw_path);
            fprintf(stderr, "henge: %s\n", r->name);
            if (hv_download(r->url, ipsw_path) != 0) {
                fprintf(stderr, "henge: download failed; run again to resume\n");
                return 1;
            }
            ipsw = ipsw_path;
        }
        uint64_t ram = vc.ram_mb;
        load_mac(&vc, install_dir);
        vc.ram_mb = ram;
        vc.installer = 1;
        snprintf(work, sizeof work, "%s/restore", install_dir);
        mkdir(work, 0755);
        /* The guest runs under the JIT here, many times slower than a real Mac: iBoot alone can
           take over a minute between the kernelcache upload and dropping USB. Stretch the
           restore tools' waits so they don't give up on a machine that is still working. */
        setenv("HV_RESTORE_TIMEOUT_SCALE", "10", 0);
        /* The restore OS's kernel log on the serial console (this log): where a long boot is, or why it stopped. */
        setenv("HV_RESTORE_BOOT_ARGS", "serial=3 -v", 0);
        setenv("HV_PSCI_LOG", "1", 0);
        setenv("HV_INSTALL_LOG", "1", 0); /* the restore tools' debug lines too: the app's normal log view hides them */ /* CPUs started, stopped, the machine reset or powered off: all in the log */
    }
    if (!vc.rom || !vc.disk || !vc.aux) usage();
    int gunyah = !strcmp(engine, "gunyah");
    if (gunyah) end_stale_engines();
    if (!gunyah && strcmp(engine, "jit")) usage();
    /* 0.3.131, experimental: HV_AMBROSIA=<ambrosia.bin> boots the installed Mac through Ambrosia
       (github.com/steelbrain/ambrosia), the open boot firmware, in place of AVPBooter and iBoot: RAM at 4 GiB, the PCIe
       window up to it, no paravirtual display (Ambrosia takes it out of the device tree). HV_AMBROSIA_BUNDLE=<cpio>: its
       configuration bundle (config.plist: boot arguments, kexts, a graphics driver module). */
    const char *ambrosia = getenv("HV_AMBROSIA");
    if (ambrosia && *ambrosia) {
        if (install_dir) {
            fprintf(stderr, "hengevm: ambrosia: not for installing; installing with the usual boot ROM\n");
            ambrosia = NULL;
        } else if (access(ambrosia, R_OK) != 0) {
            fprintf(stderr, "hengevm: ambrosia: cannot read %s\n", ambrosia);
            return 1;
        }
    } else {
        ambrosia = NULL;
    }
    if (gunyah) {
        /* Henge's CPUs run the boot ROM and iBoot, Gunyah's the Mac from the jump into the kernel on (host/gunyah.c).
           The Mac's RAM must be a memfd in 2 MB pages that Gunyah can be given: henge-reserve's when it holds it
           (taken at boot, android/tools/henge_reserve.c), else a memfd of this run's mapped on 2 MB and touched
           ahead. A memfd is shmem, never written back to storage, which is what pinning a file's pages risked. Graphics
           that map a file on storage (Vulkan, applegfx) stay off; reims takes the memfd. */
        if (!strcmp(gpu, "vulkan") || !strcmp(gpu, "applegfx")) {
            fprintf(stderr, "hengevm: Graphics %s needs the JIT engine (it maps the Mac's RAM from storage); using GPU instead\n", gpu);
            gpu = "on";
        }
        setenv("HV_RAM_RESERVE", "1", 1);
        setenv("HV_RAM_MEMFD", "1", 1);
        setenv("HV_RAM_THP", "2", 1);
        setenv("HV_RAM_FD_RELABEL", "1", 1); /* root's memfd, relabelled for the app's GPU at hand-over (gpu/ram_fd.h) */
        if (!getenv("HV_RAM_FILE") || !*getenv("HV_RAM_FILE")) setenv("HV_RAM_FILE", "memfd", 1);
        fprintf(stderr, "hengevm: engine: Gunyah from the jump into the kernel (experimental), %d CPUs; Henge's CPUs until then\n", vc.ncpus);
    }
    if (!install_dir && access(vc.rom, R_OK) != 0) { /* a Mac whose boot ROM went missing: put it back */
        curl_global_init_all();
        fprintf(stderr, "henge: %s is missing; restoring it\n", vc.rom);
        if (ensure_rom(vc.rom, cache) != 0) return 1;
    }
    if (!strcmp(gpu, "off")) {
        setenv("HV_NO_GPU", "1", 1);
        fprintf(stderr, "hengevm: GPU off (experiment)\n");
    } else if (!strcmp(gpu, "capture") && !vc.installer) {
        static char dir[1100];
        if (!shader_dir) {
            snprintf(dir, sizeof dir, "%s", vc.disk);
            char *slash = strrchr(dir, '/');
            snprintf(slash ? slash + 1 : dir, sizeof dir - (slash ? (size_t)(slash + 1 - dir) : 0), "shaders");
            shader_dir = dir;
        }
        setenv("HV_SHADER_CAPTURE", shader_dir, 1);
    } else if (!strcmp(gpu, "vulkan") && !vc.installer) {
        static char link[1100];
        if (!getenv("HV_GPU_LINK")) {
            snprintf(link, sizeof link, "%s", vc.disk);
            char *slash = strrchr(link, '/');
            snprintf(slash ? slash + 1 : link, sizeof link - (slash ? (size_t)(slash + 1 - link) : 0), "gpu.link");
            setenv("HV_GPU_LINK", link, 1);
        }
        setenv("HV_RAM_KEEP", "1", 1);
    } else if (!strcmp(gpu, "reims") && !vc.installer) {
        /* The GPU device itself is reims-vgpu in the app (android/pvg_reims.c, android/gpu/reims). */
        static char path[1100];
        if (!getenv("HV_GPU_REIMS")) {
            snprintf(path, sizeof path, "%s", vc.disk);
            char *slash = strrchr(path, '/');
            snprintf(slash ? slash + 1 : path, sizeof path - (slash ? (size_t)(slash + 1 - path) : 0), "gpu.reims");
            setenv("HV_GPU_REIMS", path, 1);
        }
        setenv("HV_RAM_KEEP", "1", 1);
    } else if (!strcmp(gpu, "applegfx") && !vc.installer) {
        /* A second, independent GPU host (android/pvg_applegfx.c, libapplegfx-vulkan), chosen instead of reims. */
        static char path[1100];
        if (!getenv("HV_GPU_APPLEGFX")) {
            snprintf(path, sizeof path, "%s", vc.disk);
            char *slash = strrchr(path, '/');
            snprintf(slash ? slash + 1 : path, sizeof path - (slash ? (size_t)(slash + 1 - path) : 0), "gpu.applegfx");
            setenv("HV_GPU_APPLEGFX", path, 1);
        }
        setenv("HV_RAM_KEEP", "1", 1);
    } else if (strcmp(gpu, "on") && strcmp(gpu, "capture") && strcmp(gpu, "vulkan") && strcmp(gpu, "reims") &&
               strcmp(gpu, "applegfx")) {
        usage();
    }
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IOLBF, 0); /* the app's log is a file: block buffering held lines back until exit */
    /* Android has no swap to speak of: back guest RAM with a file unless told otherwise. */
    if (!getenv("HV_RAM_FILE")) {
        static char ram[1024];
        snprintf(ram, sizeof ram, "%s.ram", vc.disk);
        setenv("HV_RAM_FILE", ram, 0);
    }
    /* DNS for the guest's NAT: Android has no /etc/resolv.conf, so fall back to public resolvers. */
    if (!vc.no_net && !getenv("SLIRP_RESOLV_CONF") && access("/etc/resolv.conf", R_OK) != 0 &&
        access("/data/data/com.termux/files/usr/etc/resolv.conf", R_OK) != 0) {
        static char conf[1024];
        snprintf(conf, sizeof conf, "%s.resolv.conf", vc.disk);
        FILE *f = fopen(conf, "w");
        if (f) {
            fputs("nameserver 1.1.1.1\nnameserver 8.8.8.8\n", f);
            fclose(f);
            setenv("SLIRP_RESOLV_CONF", conf, 1);
        }
    }
    /* Settings > Mac apps: the folder the Mac and the tablet share (host/share.c, upstream's): a WebDAV server on a
       Unix socket that the network hands the guest's connections to 10.0.2.4:80. In macOS: Finder > Go > Connect to
       Server > http://10.0.2.4. What the app brings in (a .dmg, .pkg or .zip) lands there for macOS to open. */
    const char *share_dir = getenv("HV_SHARE_DIR"), *share_sock = getenv("HV_SHARE_SOCKET");
    if (!install_dir && share_dir && *share_dir && share_sock && *share_sock) {
        mkdir(share_dir, 0755);
        unlink(share_sock);
        if (hv_share_start(share_dir, share_sock, NULL) == 0) {
            hv_net_set_share_socket(share_sock);
            fprintf(stderr, "hengevm: shared folder %s, at http://%s in macOS (Finder > Go > Connect to Server)\n", share_dir, HV_SHARE_ADDR);
        } else {
            fprintf(stderr, "hengevm: shared folder: no socket at %s\n", share_sock);
        }
    }
    if (ambrosia) {
        vc.rom = ambrosia, vc.ambrosia = 1;
        const char *bundle = getenv("HV_AMBROSIA_BUNDLE");
        vc.ambrosia_bundle = bundle && *bundle ? bundle : NULL;
        unsetenv("HV_RESUME_FILE"); /* a saved Mac is a VZ-layout machine */
        fprintf(stderr, "hengevm: boot firmware: Ambrosia (experimental), with Apple's paravirtual display kept (gfx at 0x30200000); "
                        "the boot goes to this log\n");
    }
    char err[256];
    if (hv_vm_create(&vc, err, sizeof err) != 0) {
        fprintf(stderr, "hengevm: %s\n", err);
        return 1;
    }
    if (getenv("HV_RAM_KEEP")) hv_android_share_with_app(getenv("HV_RAM_FILE")); /* the renderer opens it by name */
    int resumed = 0;
    if (!install_dir && !gunyah) {
        resume_setup(&vc);
        resumed = resume_restore();
        if (resumed) fprintf(stderr, "hengevm: instant resume: the Mac goes on where it was saved\n");
    }
    if (stats_seconds > 0 && !gunyah) {
        /* Settings > Engine statistics: every N s, where the JIT's time goes (TLB misses, slow memory accesses,
           exceptions, interrupts, the Mac's idle share and thirty lines more). Set after the machine is made,
           which clears it. The counters cost a little on the paths they count. */
        hv_vm_machine()->stats_interval = stats_seconds;
        fprintf(stderr, "hengevm: engine statistics every %d s (Settings)\n", stats_seconds);
    }
    if (vnc_port) {
        if (hv_vnc_start(vnc_port) == 0) fprintf(stderr, "hengevm: display on vnc://127.0.0.1:%d\n", vnc_port);
        else fprintf(stderr, "hengevm: vnc port %d unavailable\n", vnc_port);
    }
    if (install_dir && hv_install_start(hv_vm_board()->vusb, ipsw, work, vc.ecid, on_install, NULL) != 0) {
        fprintf(stderr, "henge: the installer could not start\n");
        return 1;
    }
    heartbeat_no_cpus = gunyah;
    { /* installs and normal boots alike: a still screen says nothing about whether the CPUs still run */
        pthread_t hb;
        if (pthread_create(&hb, NULL, install_heartbeat, NULL) == 0) pthread_detach(hb);
    }
    if (install_dir) usleep(500000); /* usbmuxd installs its own handlers; take SIGINT and SIGTERM back */
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGUSR1, resume_file ? on_save_signal : on_signal); /* without Instant resume, a stop like SIGTERM's */
    if (!install_dir) {
        sem_init(&power_asked, 0, 0);
        pthread_t pt;
        if (pthread_create(&pt, NULL, power_thread, NULL) == 0) {
            pthread_detach(pt);
            signal(SIGUSR2, on_power_signal);
        }
    }
    fprintf(stderr, "hengevm: %d CPUs, %llu MB, network %s, sound %s\n", hv_vm_ncpus(),
            (unsigned long long)vc.ram_mb, vc.no_net ? "off" : "on (NAT)", vc.no_sound ? "off" : "on");
    /* CPUs 1 and up need their own threads (parked until PSCI CPU_ON) and the 1 ms kicker. Without them
       XNU's CPU_ON for cpu1 waits forever for a thread that was never started: cpu0 stuck, +0 blocks. */
    hv_vm_start(0, NULL);
    hv_vm_cpu_qos(); /* this thread runs CPU 0: its own signal stack, like the others */
    if (resumed) hv_vm_link_flap(); /* its network renewed, as after a Mac's sleep */
    if (gunyah) hv_vm_set_handover(getenv("HV_GUNYAH_AT") ? atoi(getenv("HV_GUNYAH_AT")) : 3);
    int reason = hv_vm_run_cpu0();
    while (gunyah && atomic_load(&hv_vm_cpu(0)->halted) == HV_HALT_HANDOVER) {
        hv_vm_end_jit();
        reason = hv_gunyah_run();
        if (reason != HV_GUNYAH_NOT_STARTED) break;
        fprintf(stderr, "hengevm: the Mac goes on with Henge's CPUs (the hand-over did not happen: see above)\n");
        hv_vm_resume_jit();
        reason = hv_vm_run_cpu0();
    }
    if (!gunyah && resume_file && atomic_load(&hv_vm_cpu(0)->halted) == HV_HALT_SAVE) {
        /* Stopped to be saved: CPU 0 is this thread, so the pause is finished here, then the saver writes it. */
        if (hv_vm_finish_pause() == 0) {
            sem_wait(&save_done);
            fprintf(stderr, "hengevm: stopped: %s\n", save_result == 0 ? "saved for instant resume" : "not saved (see above)");
            return save_result == 0 ? 0 : 1;
        }
    }
    hv_vm_flush_disks();
    /* 0.3.110: macOS restarted (a startup disk chosen in the Boot Picker, an update, a panic's restart): exit 3, and
       the app starts the Mac again, as a Mac restarts. On Gunyah the VM ends at the restart (HV_GUNYAH_RESTART). */
    if (!install_dir && (reason == HV_GUNYAH_RESTART || (!gunyah && atomic_load(&hv_vm_cpu(0)->halted) == HV_HALT_RESET))) {
        fprintf(stderr, "hengevm: stopped: macOS restarted; the app starts it again\n");
        return 3;
    }
    /* 0.3.112: named. On Gunyah a VM that ended by itself (status "exited", the kernel's last word not "MACH Reboot")
       is macOS shut down; 0.3.111 said "other" for that and for a Stop alike. */
    fprintf(stderr, "hengevm: stopped: %s\n", reason == HV_GUNYAH_RESTART ? "restart"
                                               : stopping                 ? "the app ended the Mac (Stop)"
                                               : gunyah && reason == 0    ? "macOS shut down"
                                                                          : hv_vm_reason_name(reason));
    if (install_dir) {
        if (install_done != 0) return 1;
        fprintf(stderr, "henge: macOS is installed. Start it with: hengevm-android --mac %s\n", install_dir);
        return 0;
    }
    return reason == 0 ? 0 : 1;
}
