package dev.henge.android;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Environment;
import android.os.IBinder;
import android.os.PowerManager;

import java.io.File;
import java.io.FileOutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;

/** Runs the engine (libhengevm.so, an executable) in the foreground so Android keeps it alive. */
public class VmService extends Service {
    public static final String EXTRA_MODE = "mode"; // "install" or "run"
    public static final String EXTRA_RAM = "ram";
    public static final String EXTRA_CPUS = "cpus";
    public static final String EXTRA_RELEASE = "release";
    private static final String CHANNEL = "vm";

    /** "idle", "installing", "running", or how the last run ended. */
    public static volatile String state = "idle";
    private static volatile Process process;
    private PowerManager.WakeLock wake;

    public static File macDir(Context c) { return new File(c.getFilesDir(), "mac"); }
    /** The folder the Mac shares with the tablet (host/share.c), and in it what Settings > Mac apps brings in. */
    /** iPadOS (experimental, docs/IPADOS.md): its own folder, apart from the Mac's: the release's files and its Data disk. */
    public static File ipadosDir(Context c) { return new File(c.getFilesDir(), "ipados"); }
    /** The files iPadOS runs on, in ipadosDir. Install iPadOS fetches os.img and systemos.img from Apple's restore image
     *  on the tablet and copies edk2-gunyah.fd from the APK (built from open source); droidvm-disk.img (UniXNU's
     *  boot disk, made from Apple's files for one tablet) is picked by the user. */
    public static final String[] IPADOS_FILES = {"edk2-gunyah.fd", "droidvm-disk.img", "os.img", "systemos.img"};
    public static boolean ipadosInstalled(Context c) {
        for (String n : IPADOS_FILES) if (!new File(ipadosDir(c), n).isFile()) return false;
        return true;
    }
    /** Which system the engine runs: "mac" or "ipados" (one at a time). */
    public static volatile String machine = "mac";
    public static boolean ipadosRunning() { return busy() && "ipados".equals(machine); }
    public static boolean ipadosInstalling() { return ipadosRunning() && "installing-ipados".equals(state); }
    /** Build the Data seed (android/ipados_data.c): the engine, as the app, writes data-seed.dbr and seed.json in
     *  ipadosDir from os.img's /private/var; under a second, nothing runs. */
    public static boolean ipadosBuildingData() { return ipadosRunning() && "building-ipados-data".equals(state); }
    public static final String EXTRA_DATA_UUID = "dataUuid";
    /** The files Install iPadOS gets by itself (the rest is the boot disk, which the user picks). */
    public static final String[] IPADOS_FETCHED = {"edk2-gunyah.fd", "os.img", "systemos.img"};
    public static boolean ipadosFetched(Context c) {
        for (String n : IPADOS_FETCHED) if (!new File(ipadosDir(c), n).isFile()) return false;
        return true;
    }
    public static File shareDir(Context c) { return new File(c.getFilesDir(), "share"); }
    public static File macAppsDir(Context c) { return new File(shareDir(c), "Mac Apps"); }
    /** The Mac's crash reports, sent by the script at /.henge/reports (host/share.c); saved to Downloads with the log. */
    public static File macReportsDir(Context c) { return new File(shareDir(c), "Mac Reports"); }
    /** Shader captures go where a computer can copy them over USB: Android/data/dev.henge.android/files/shaders. */
    public static File shaderDir(Context c) {
        File ext = c.getExternalFilesDir(null);
        return new File(ext != null ? ext : c.getFilesDir(), "shaders");
    }
    public static File logFile(Context c) { return new File(c.getFilesDir(), "henge.log"); }
    /** Graphics: reims: HOME for reims-vgpu in this process; its shader cache is $HOME/.cache/reims-vgpu-vulkan. */
    /** Settings > Mac screen: Half. The panel's own resolution halved, landscape, each side even: 1600x1068 on the
     *  Mi Pad 7's 3200x2136, so the Mac's pixels are exactly 2x2 of the tablet's (Screen scaling: Sharp). */
    public static String halfScreen(Context c) {
        int w = 0, h = 0;
        // The window the Mac's screen was last shown in (ScreenActivity), where it was a full-screen one: a
        // navigation bar or a cutout makes it smaller than the panel (0.3.58's log: 3200x2067), and only half
        // the window fits it a whole number of times (Screen scaling: Sharp).
        android.content.SharedPreferences p = c.getSharedPreferences("henge", Context.MODE_PRIVATE);
        int ww = p.getInt("screenWinW", 0), wh = p.getInt("screenWinH", 0);
        if (ww >= 1280 && wh >= 960) return (ww / 2 & ~1) + "x" + (wh / 2 & ~1);
        try {
            android.hardware.display.DisplayManager dm = c.getSystemService(android.hardware.display.DisplayManager.class);
            android.view.Display.Mode m = dm.getDisplay(android.view.Display.DEFAULT_DISPLAY).getMode();
            w = Math.max(m.getPhysicalWidth(), m.getPhysicalHeight());
            h = Math.min(m.getPhysicalWidth(), m.getPhysicalHeight());
        } catch (Exception ignored) { }
        if (w < 1280 || h < 960) return "1600x1000";   // no panel size, or too small to halve: the nearest fixed mode
        return (w / 2 & ~1) + "x" + (h / 2 & ~1);
    }

    public static File reimsHomeDir(Context c) {
        File d = new File(c.getFilesDir(), "reims-home");
        d.mkdirs();
        return d;
    }

    /** The verbose log where a computer sees it over USB: Android/data/dev.henge.android/files/verbose.log. */
    static void exportLog(Context c) {
        File ext = c.getExternalFilesDir(null), log = logFile(c);
        if (ext == null || !log.exists()) return;
        try { Files.copy(log.toPath(), new File(ext, "verbose.log").toPath(), java.nio.file.StandardCopyOption.REPLACE_EXISTING); }
        catch (Exception ignored) { }
    }

    /** Copies a file, or a folder as a zip, into the tablet's Download folder (MediaStore: no permission needed).
     *  Returns the name it got, or null if there was nothing to copy or it failed. */
    static String toDownloads(Context c, File src, String name, String mime) {
        if (src == null || !src.exists()) return null;
        android.content.ContentValues v = new android.content.ContentValues();
        v.put(android.provider.MediaStore.Downloads.DISPLAY_NAME, name);
        v.put(android.provider.MediaStore.Downloads.MIME_TYPE, mime);
        v.put(android.provider.MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/Henge");
        android.net.Uri uri = c.getContentResolver().insert(android.provider.MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
        if (uri == null) return null;
        try (java.io.OutputStream out = c.getContentResolver().openOutputStream(uri)) {
            if (src.isDirectory()) {
                try (java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(out)) { zipInto(z, src, ""); }
            } else {
                Files.copy(src.toPath(), out);
            }
            return name;
        } catch (Exception e) {
            c.getContentResolver().delete(uri, null, null);
            return null;
        }
    }

    private static void zipInto(java.util.zip.ZipOutputStream z, File dir, String prefix) throws java.io.IOException {
        File[] fs = dir.listFiles();
        if (fs == null) return;
        for (File f : fs) {
            String n = prefix + f.getName();
            if (f.isDirectory()) { zipInto(z, f, n + "/"); continue; }
            z.putNextEntry(new java.util.zip.ZipEntry(n));
            Files.copy(f.toPath(), z);
            z.closeEntry();
        }
    }

    /** Where downloads are kept (restore images, the boot ROM): Henge/ on the tablet's storage when the app has
     *  all-files access, so they outlive an uninstall; else the app's own folder, which outlives updates. */
    public static File libraryDir(Context c) {
        File d = sharedLibrary() != null ? sharedLibrary() : appLibrary(c);
        d.mkdirs();
        return d;
    }
    static File sharedLibrary() {
        return android.os.Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager() ? new File(Environment.getExternalStorageDirectory(), "Henge") : null;
    }
    static File appLibrary(Context c) {
        File ext = c.getExternalFilesDir("downloads");
        return ext != null ? ext : new File(c.getFilesDir(), "downloads");
    }
    /** Every place a download may be, newest home first (older builds kept it inside the Mac). */
    static List<File> imageDirs(Context c) {
        List<File> l = new ArrayList<>();
        if (sharedLibrary() != null) l.add(sharedLibrary());
        l.add(appLibrary(c));
        l.add(macDir(c));
        return l;
    }
    /** A complete restore image of this release (its name holds the version, as Apple's and Henge's do). */
    public static File findImage(Context c, String release) {
        File best = null;
        for (File d : imageDirs(c)) {
            File[] f = d.listFiles((x, n) -> n.endsWith(".ipsw") && n.contains(release));
            if (f != null) for (File x : f) if (x.length() > (1L << 30) && (best == null || x.length() > best.length())) best = x;
        }
        return best;
    }
    /** Moves downloads from older homes into the library (a rename: same storage, so instant), else leaves them. */
    static void gatherImages(Context c) {
        File lib = libraryDir(c);
        for (File d : imageDirs(c)) {
            if (d.equals(lib)) continue;
            File[] f = d.listFiles((x, n) -> n.endsWith(".ipsw") || n.endsWith(".ipsw.part") || n.equals("AVPBooter.vmapple2.bin"));
            if (f == null) continue;
            for (File x : f) {
                if (d.equals(macDir(c)) && x.getName().equals("AVPBooter.vmapple2.bin")) continue; // the Mac's own copy stays
                File to = new File(lib, x.getName());
                if (!to.exists()) x.renameTo(to);
            }
        }
    }
    public static boolean installed(Context c) {
        return new File(macDir(c), "machine.json").exists() && new File(c.getFilesDir(), "installed").exists();
    }
    public static boolean busy() { Process p = process; return (p != null && p.isAlive()) || adoptedPid > 0; }

    /** 0.3.111: an engine still running from before this process of the app started, taken back (adopt): 0 for none.
     *  The GPU's crash (a lost Vulkan device ends reims-vgpu with abort) takes the app's process down, but the engine
     *  is root's (su) and goes on with the Mac: 0.3.110's run showed "Start" over a Mac still running, and a second
     *  start would have put a second Mac on the same reserved memory. */
    static volatile int adoptedPid;
    private static volatile String adoptedCmdline = "";

    /** The pid of a Henge engine still running (engine.pid, asked of root: the engine may be root's); 0 if none. */
    static int liveEngine(Context c) {
        try {
            String pid = new String(Files.readAllBytes(new File(c.getFilesDir(), "engine.pid").toPath()), StandardCharsets.UTF_8).trim();
            if (!pid.matches("[0-9]+")) return 0;
            String out = DeviceCheck.sh(true, "kill -0 " + pid + " 2>/dev/null && tr '\\0' ' ' < /proc/" + pid + "/cmdline", 5);
            if (!out.contains("libhengevm")) return 0;
            adoptedCmdline = out;
            return Integer.parseInt(pid);
        } catch (Exception e) { return 0; }
    }

    /** From the app's first screen: a Mac still running is taken back by the service (in the background: one su call). */
    static void adoptIfRunning(Context c) {
        if (busy()) return;
        if (!new File(c.getFilesDir(), "run.active").exists() && !new File(c.getFilesDir(), "engine.root").exists()) return;
        int pid = liveEngine(c);
        if (pid == 0 || busy()) return;
        Intent i = new Intent(c, VmService.class).putExtra(EXTRA_MODE, "adopt").putExtra("pid", pid);
        try { c.startForegroundService(i); } catch (Exception ignored) { }
    }

    @Override public IBinder onBind(Intent i) { return null; }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent == null || busy()) return START_NOT_STICKY;
        String mode = intent.getStringExtra(EXTRA_MODE);
        int ram = intent.getIntExtra(EXTRA_RAM, 4096), cpus = intent.getIntExtra(EXTRA_CPUS, 2);
        String release = intent.getStringExtra(EXTRA_RELEASE);
        startForeground(1, notification("install".equals(mode) ? "Installing macOS" : "ipados-install".equals(mode) ? "Installing iPadOS"
                : "ipados-data".equals(mode) ? "Building iPadOS's Data seed" : "ipados".equals(mode) ? "iPadOS running" : "Mac running"),
                ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
        wake = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "henge:vm");
        wake.acquire();
        if ("adopt".equals(mode)) {
            int pid = intent.getIntExtra("pid", 0);
            new Thread(() -> adopt(pid), "engine").start();
            return START_NOT_STICKY;
        }
        if ("ipados-install".equals(mode)) {
            machine = "ipados";
            state = "installing-ipados"; // not "installing": that is the Mac's install (MainActivity.installing)
            new Thread(this::installIpados, "engine").start();
            return START_NOT_STICKY;
        }
        if ("ipados-data".equals(mode)) {
            machine = "ipados";
            state = "building-ipados-data";
            String uuid = intent.getStringExtra(EXTRA_DATA_UUID);
            new Thread(() -> buildIpadosData(uuid), "engine").start();
            return START_NOT_STICKY;
        }
        if ("ipados".equals(mode)) {
            machine = "ipados";
            engineMode = "gunyah";
            new Thread(() -> {
                int live = liveEngine(this);
                if (live > 0) adopt(live);
                else runIpados(ram, cpus);
            }, "engine").start();
            return START_NOT_STICKY;
        }
        machine = "mac";
        boolean deleteImage = intent.getBooleanExtra("deleteImage", false);
        String gpu = intent.getStringExtra("gpu");
        engineMode = "gunyah".equals(intent.getStringExtra("engine")) ? "gunyah" : "jit";
        new Thread(() -> {
            // A Mac still running from before (the app's process ended under it): taken back, never a second one.
            int live = "install".equals(mode) ? 0 : liveEngine(this);
            if (live > 0) adopt(live);
            else run(mode, ram, cpus, release == null ? "15.6.1" : release, deleteImage, gpu == null ? "on" : gpu);
        }, "engine").start();
        return START_NOT_STICKY;
    }

    /** 0.3.110: when macOS restarts, the engine exits 3 and the Mac is started again (a Mac restarts); at most 3 times in
     *  10 minutes, so a panic that restarts the Mac each boot does not go round for ever. */
    private static final java.util.ArrayDeque<Long> restarts = new java.util.ArrayDeque<>();
    private static synchronized boolean restartAllowed() {
        long now = System.currentTimeMillis();
        while (!restarts.isEmpty() && now - restarts.peekFirst() > 10 * 60 * 1000L) restarts.pollFirst();
        if (restarts.size() >= 3) return false;
        restarts.addLast(now);
        return true;
    }

    private void run(String mode, int ram, int cpus, String release, boolean deleteImage, String gpuAsked) {
        String gpu = gpuAsked;
        boolean install = "install".equals(mode);
        // 0.3.131, Settings > Boot firmware: Ambrosia. 0.3.137: Henge's Ambrosia keeps Apple's paravirtual display in
        // the device tree, so the Graphics setting holds as on Apple's boot.
        final boolean ambrosia = !install && ambrosiaChosen(this);
        ambrosiaRun = ambrosia;
        if (!install && !ambrosia && "ambrosia".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("bootFirmware", "apple")))
            appendLog(logFile(this), "henge app: Boot firmware: Ambrosia is set, but " + "it is not in this build" + ": this start uses Apple's boot ROM");
        state = install ? "installing" : "running";
        File files = getFilesDir(), mac = macDir(this), log = logFile(this), pidFile = new File(files, "engine.pid");
        gatherImages(this);
        // A run whose app process died (native crash, low-memory kill) writes no exit line, and the next start
        // must not walk into the same crash: "run.active" holds the GPU mode of a run still going.
        // The file holds "<mode>@<versionCode>": a new build of the app may well have fixed the crash, so only a
        // crash of this same build sends the run to Graphics: GPU (the first start after an update otherwise
        // fell back silently, and the fix went untested).
        File active = new File(files, "run.active");
        String build = Integer.toString(buildNumber(this));
        // Graphics: reims on Turnip: asked for, bundled, and not the driver that took this build down before.
        // Two Turnips may be bundled: Henge's own build (I/O-coherent dma-buf imports: the Mac's memory in place,
        // GpuView.turnipHenge) and the stock one. Henge's first; if it took this build down, the stock one; if
        // that did too, the system's driver.
        android.content.SharedPreferences prefs = getSharedPreferences("henge", MODE_PRIVATE);
        boolean turnipAsked = "reims".equals(gpu) && !install && "turnip".equals(prefs.getString("reimsDriver", "turnip"));
        boolean ours = turnipAsked && GpuView.turnipHenge(this) != null && !"stock".equals(prefs.getString("turnipBuild", "henge"))
                && !build.equals(prefs.getString("turnipHengeCrashed", ""));
        boolean turnip = ours || (turnipAsked && GpuView.turnip(this) != null && !build.equals(prefs.getString("turnipCrashed", "")));
        if (active.exists()) {
            int[] death = logLastCrash(log);
            // Android ending the app (memory short, the user, an update) is no fault of the GPU's: only a death
            // Android records as a crash, or one it has no record of, changes what the next run uses. A SIGKILL
            // (status 9) is the low-memory killer's on a device that reports it as "signalled".
            boolean crashed = death == null || death[0] == android.app.ApplicationExitInfo.REASON_CRASH_NATIVE
                    || death[0] == android.app.ApplicationExitInfo.REASON_CRASH
                    || death[0] == android.app.ApplicationExitInfo.REASON_INITIALIZATION_FAILURE
                    || (death[0] == android.app.ApplicationExitInfo.REASON_SIGNALED && death[1] != 9);
            String last = "";
            try { last = new String(Files.readAllBytes(active.toPath()), StandardCharsets.UTF_8).trim(); } catch (Exception ignored) { }
            String lastMode = last.contains("@") ? last.substring(0, last.indexOf('@')) : last;
            String lastBuild = last.contains("@") ? last.substring(last.indexOf('@') + 1) : "";
            appendLog(log, "henge app: the last run ended with this app killed (a crash or Android's low-memory killer) "
                    + "and the engine with it; no exit code was seen");
            // A run on Gunyah that ended so: the tablet reset. What the kernel said last (host/gunyah.c kept it).
            File kmsg = new File(files, "gunyah-kmsg.txt");
            if (kmsg.exists()) {
                String tail = DeviceCheck.sh(true, "tail -n 80 " + sq(kmsg.getPath()) + "; true");
                appendLog(log, "henge app: that run was on Gunyah; the kernel's last messages in it:\n"
                        + (tail.trim().isEmpty() ? "  (none were kept)" : tail));
                File ext = getExternalFilesDir(null);
                if (ext != null) DeviceCheck.sh(true, "cp " + sq(kmsg.getPath()) + " " + sq(new File(ext, "gunyah-kmsg-last.txt").getPath())
                        + "; rm -f " + sq(kmsg.getPath()) + "; true");
            }
            if (!crashed && lastMode.startsWith("reims") && "reims".equals(gpu) && !"install".equals(mode)) {
                appendLog(log, "henge app: Android ended the app (" + exitReason(death[0]) + "), which is not a crash of the "
                        + "GPU's: reims and its Vulkan driver are used as before. If it was memory, close other apps or lower "
                        + "the Mac's memory or the JIT cache (Settings)");
            } else if ("reims-turnip-henge".equals(lastMode) && "reims".equals(gpu) && !"install".equals(mode)
                    && "on".equals(prefs.getString("zerocopy", "off"))
                    && !new File(reimsHomeDir(this), "render-in-place-off").exists()
                    && !new File(reimsHomeDir(this), "in-place-off").exists()) {
                // The run that died drew the Mac's framebuffer in place (on by default since 0.3.54, after one good
                // run on the tablet): the first suspect, and the driver keeps its place. Off until Settings says On.
                try { new File(reimsHomeDir(this), "render-in-place-off").createNewFile(); } catch (Exception ignored) { }
                appendLog(log, "henge app: the run that took the app down drew the Mac's screen in place (Settings > "
                        + "Framebuffer in place): it is off now, and Henge's Turnip is used as before. Its \"reims:\" and "
                        + "\"metal2vulkan:\" lines above say where it died. If the next crash comes with it off, the "
                        + "driver is what changes");
            } else if ("reims-turnip-henge".equals(lastMode) && "reims".equals(gpu) && !"install".equals(mode) && build.equals(lastBuild)) {
                // Henge's own Turnip died: the stock one next, on copies, until the app is updated.
                prefs.edit().putString("turnipHengeCrashed", build).apply();
                ours = false;
                turnip = turnipAsked && GpuView.turnip(this) != null && !build.equals(prefs.getString("turnipCrashed", ""));
                appendLog(log, "henge app: reims on Henge's Turnip took the app down last time (its \"reims:\" lines above say "
                        + "where); this build uses " + (turnip ? "the stock Turnip" : "the system's Vulkan driver")
                        + " from now on. An update of the app tries Henge's Turnip again");
            } else if ("reims-turnip".equals(lastMode) && "reims".equals(gpu) && !"install".equals(mode) && build.equals(lastBuild)) {
                // Turnip's death is not reims's: the same screen on the system's driver, until the app is updated.
                prefs.edit().putString("turnipCrashed", build).apply();
                turnip = ours;
                appendLog(log, "henge app: reims on Turnip took the app down last time (its \"reims:\" lines above say where); "
                        + "this build uses the system's Vulkan driver from now on. An update of the app tries Turnip again");
            } else if (lastMode.startsWith("reims") && "reims".equals(gpu) && !"install".equals(mode)) {
                if (build.equals(lastBuild)) {
                    gpu = "on";
                    appendLog(log, "henge app: reims took the app down last time (its \"reims:\" lines above say where); "
                            + "this run uses Graphics: GPU. The next start tries reims again");
                } else {
                    appendLog(log, "henge app: that was build " + (lastBuild.isEmpty() ? "?" : lastBuild) + "; this is build "
                            + build + ", so reims is tried again");
                }
            }
        }
        // 0.3.138, Settings > GPU device: Today's runtime (Ambrosia + Graphics: reims): today's reims-vgpu
        // (android/gpu/rgfx) is a PCI GPU on the Mac's bus, in this process; Apple's display stays the engine's own.
        final boolean rgfx = "reims".equals(gpu) && !"install".equals(mode) && ambrosia
                && "rgfx".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("gpuDevice", "apple")) && GpuView.rgfxBundled(this);
        try (FileOutputStream o = new FileOutputStream(active)) {
            o.write((("install".equals(mode) ? "install" : rgfx ? "reims-rgfx" : turnip && "reims".equals(gpu) ? (ours ? "reims-turnip-henge" : "reims-turnip") : gpu)
                    + "@" + build).getBytes(StandardCharsets.UTF_8));
        } catch (Exception ignored) { }
        File lib = libraryDir(this), image = findImage(this, release);
        String engine = getApplicationInfo().nativeLibraryDir + "/libhengevm.so";
        List<String> cmd = new ArrayList<>();
        // sh: a bigger stack (each guest CPU keeps a large structure on it) and the engine's pid for Stop.
        cmd.add("/system/bin/sh");
        cmd.add("-c");
        cmd.add("ulimit -s 65520 2>/dev/null; echo $$ > \"$HENGE_PID\"; exec \"$0\" \"$@\"");
        cmd.add(engine);
        if (install) {
            cmd.add("--install"); cmd.add(mac.getPath());
            cmd.add("--release"); cmd.add(release);
            if (image != null) { cmd.add("--ipsw"); cmd.add(image.getPath()); }
            cmd.add("--cache"); cmd.add(lib.getPath());
            cmd.add("--vnc"); cmd.add("5900");
        } else {
            cmd.add("--mac"); cmd.add(mac.getPath());
            cmd.add("--vnc"); cmd.add("5900");
            cmd.add("--gpu"); cmd.add(gpu);
            cmd.add("--cache"); cmd.add(lib.getPath()); // a missing boot ROM comes back from here
            if ("capture".equals(gpu)) { cmd.add("--shader-dir"); cmd.add(shaderDir(this).getPath()); }
        }
        boolean sound = !install && !"off".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("sound", "on"));
        cmd.add("--sound"); cmd.add(sound ? "1" : "0");
        soundDeviceOff = !install && !sound; // 0.3.118: Sound: Off leaves the Mac without a sound device (HV_NO_SOUND, below)
        cmd.add("--ram"); cmd.add(Integer.toString(gunyah() ? Math.min(ram, 3072) : ram));
        cmd.add("--cpus"); cmd.add(Integer.toString(cpus));
        // Settings > JIT cache: the translated code's room; 0.3.62: 512 MB where nothing is set. The cache is in four
        // parts now and only the oldest is dropped when it fills, so it stays nearly full: 512 holds about what 768
        // did on average, and keeps three quarters of it at each drop.
        int jitMb = prefs.getInt("jitMb", 0);
        if (jitMb == 0) jitMb = 768; // 0.3.63: 768 again (0.3.62's 512 in parts kept code a shorter time and translated more)
        if (!install && !gunyah() && jitMb >= 64) { cmd.add("--jit-mb"); cmd.add(Integer.toString(jitMb)); }
        // Settings > JIT cache memory: Keep. The cache's pages stay the engine's when it drops its translations
        // (host/jit_region.c gives them back otherwise): to compare, with the heartbeat's swap figures.
        final boolean jitKeep = !install && !gunyah() && "keep".equals(prefs.getString("jitMemory", "give"));
        // Settings > Engine statistics: the JIT's own report every minute, in the log (core/dispatch.c print_stats).
        if (!install && !gunyah() && "on".equals(prefs.getString("engineStats", "off"))) { cmd.add("--stats"); cmd.add("60"); }
        if (gunyah()) { cmd.add("--engine"); cmd.add("gunyah"); }
        // Graphics: reims: the GPU device runs in this process (libhengegpu.so), up before the engine needs it.
        boolean reims = !install && "reims".equals(gpu);
        // reims-vgpu views guest memory a 4 KB mapping at a time where Android has no /dev/udmabuf: at the default
        // vm.max_map_count (65530) that covers ~190 MB of the Mac's RAM. Raise it where root is there (best effort).
        if (reims) {
            try {
                Process p = new ProcessBuilder("su", "-c", "sysctl -w vm.max_map_count=2097152").redirectErrorStream(true).start();
                StringBuilder sb = new StringBuilder();
                try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(p.getInputStream(), StandardCharsets.UTF_8))) {
                    for (String l; (l = r.readLine()) != null; ) sb.append(l).append(' ');
                }
                String out = sb.toString().trim();
                appendLog(log, "henge app: " + (p.waitFor() == 0 ? out : "could not raise vm.max_map_count (no root?): " + out));
            } catch (Exception e) { appendLog(log, "henge app: could not raise vm.max_map_count: " + e); }
        }
        if (reims) udmabuf(log, "on".equals(prefs.getString("zerocopy", "off")));
        // The last run's gpu.reims is stale: the app must attach only to the one this engine is about to make.
        if (reims) new File(mac, "gpu.reims").delete();

        // reims-vgpu's shader cache (translated Metal shaders and the driver's pipelines) lives under HOME, which this
        // process does not have: give it a folder that outlives the process, so a second boot finds the first's work.
        // The Vulkan driver reims-vgpu runs on: the system's, or Turnip where the build bundles it and the setting asks.
        String vulkanLib = null;
        if (reims) {
            File lib2 = ours ? GpuView.turnipHenge(this) : GpuView.turnip(this);
            if (turnip && lib2 != null) {
                vulkanLib = lib2.getPath();
                if (!ours && GpuView.turnipHenge(this) != null)
                    appendLog(log, "henge app: the stock Turnip is used (" + ("stock".equals(prefs.getString("turnipBuild", "henge"))
                            ? "Settings" : "Henge's own took this build of the app down before") + "): the GPU works on copies of the Mac's memory");
                else if (!ours)
                    appendLog(log, "henge app: this build has no Turnip of Henge's own (its CI step failed): the stock one, on copies of the Mac's memory");
            }
            else if (turnipAsked && lib2 == null) appendLog(log, "henge app: this build has no Turnip; the system's Vulkan driver is used");
            else if (turnipAsked) appendLog(log, "henge app: Turnip took this build of the app down before; the system's Vulkan driver is used");
        }
        if (rgfx) {
            if (!(GpuView.loaded && GpuView.nativeRgfxStart(new File(mac, "gpu.reims").getPath(), log.getPath(), reimsHomeDir(this).getPath())))
                appendLog(log, "henge app: today's runtime could not start in the app; its GPU device will not answer");
        } else if (reims && !(GpuView.loaded && GpuView.nativeReimsStart(new File(mac, "gpu.reims").getPath(), log.getPath(),
                reimsHomeDir(this).getPath(), vulkanLib)))
            appendLog(log, "henge app: this build has no reims-vgpu; the GPU will not answer");
        int code = -1;
        try {
            // Gunyah: /dev/gunyah is closed to apps, so the engine runs as root through su; afterwards everything it
            // made in the app's folder is handed back to the app.
            List<String> launch = cmd;
            if (gunyah()) {
                StringBuilder q = new StringBuilder();
                q.append("export HOME=").append(sq(files.getPath())).append(" TMPDIR=").append(sq(getCacheDir().getPath()))
                 .append(" HENGE_PID=").append(sq(pidFile.getPath()))
                 .append(" HENGE_APP_UID=").append(android.os.Process.myUid()) // files the renderer opens while it runs
                 .append(" HV_GUNYAH_KMSG=").append(sq(new File(files, "gunyah-kmsg.txt").getPath())) // host/gunyah.c
                 .append(gunyahFound()) // what the Gunyah test found this tablet's resource manager takes
                 .append(" GLIBC_TUNABLES=glibc.pthread.rseq=0; cd ")
                 .append(sq(files.getPath())).append(" && ulimit -s 65520 2>/dev/null; touch engine.root; ");
                for (String a : cmd.subList(3, cmd.size())) q.append(sq(a)).append(' ');
                int uid = android.os.Process.myUid();
                // In the background so the shell can tidy up after it; the pid file names the engine itself.
                q.append("& echo $! > \"$HENGE_PID\"; wait $!; code=$?; chown -R ").append(uid).append(':').append(uid).append(' ').append(sq(files.getPath()))
                 .append(' ').append(sq(getCacheDir().getPath())).append("; restorecon -RF ").append(sq(files.getPath()))
                 .append(" 2>/dev/null; rm -f engine.root; exit $code");
                launch = new ArrayList<>();
                launch.add("su"); launch.add("-c"); launch.add(q.toString());
            }
            ProcessBuilder pb = new ProcessBuilder(launch);
            pb.directory(files);
            pb.environment().put("HOME", files.getPath());
            pb.environment().put("TMPDIR", getCacheDir().getPath());
            pb.environment().put("HENGE_PID", pidFile.getPath());
            // Android's seccomp filter kills glibc's per-thread rseq registration on many devices.
            pb.environment().put("GLIBC_TUNABLES", "glibc.pthread.rseq=0");
            // The Mac's RAM in memory, not in a file on the tablet's storage (devices/vmapple.c): unless Settings
            // asks for storage, or the app could not open it on this build (the GPU's note, android/gpu/reims/host.c).
            File memfdNote = new File(reimsHomeDir(this), "ram-memfd-failed");
            // 0.3.77: a run on Gunyah (the engine root) leaves that note too, for another reason (the app may not take a
            // root process's memory); it says nothing of the JIT's runs, so it is dropped.
            if (memfdNote.exists() && (gunyah() || "gunyah".equals(prefs.getString("lastEngine", "")))) memfdNote.delete();
            if (memfdNote.exists()) { prefs.edit().putString("ramFileBuild", build).apply(); memfdNote.delete(); }
            prefs.edit().putString("lastEngine", gunyah() ? "gunyah" : "jit").apply();
            boolean ramInMemory = !install && !"storage".equals(prefs.getString("ram", "memory"))
                    && !build.equals(prefs.getString("ramFileBuild", ""));
            if (ramInMemory) pb.environment().put("HV_RAM_MEMFD", "1");
            if (jitKeep) pb.environment().put("HV_JIT_KEEP", "1");
            // Settings > JIT drops: Whole (the default, as up to 0.3.61) or In parts (0.3.62's four parts).
            pb.environment().put("HV_JIT_PARTS", "parts".equals(prefs.getString("jitParts", "whole")) ? "4" : "1");
            // Settings > Longer blocks: a conditional branch does not end a translated block (the engine's HV_SUPERBLOCKS).
            if ("on".equals(prefs.getString("longBlocks", "off"))) pb.environment().put("HV_SUPERBLOCKS", "1");
            // Settings > Compact code: Off puts the translator's slow paths and exits back as they were before 0.3.66.
            if ("off".equals(prefs.getString("compactCode", "on"))) pb.environment().put("HV_NO_TRAMPS", "1");
            // Huge pages: On asks for them as the Mac touches its memory; Eager also touches all of it at the start,
            // while the tablet still has 2 MB runs of free memory to give (devices/vmapple.c).
            String huge = prefs.getString("hugepages", "off");
            if (!install && hugePages(log, ramInMemory && !gunyah() && !"off".equals(huge)))
                pb.environment().put("HV_RAM_THP", "eager".equals(huge) ? "2" : "1");
            // Settings > Cores for the Mac: a fast core of its own for each of the Mac's CPUs (the engine binds them),
            // Android's other groups kept off those cores, the fast cores kept out of deep idle states (coreTuning).
            boolean coresOn = !install && !gunyah() && !"off".equals(prefs.getString("coreTuning", "on"));
            // 0.3.64: off unless asked. With it (the 0.3.62 and 0.3.63 runs) the tablet held its cores to 1.9 GHz by
            // 3.5 minutes; without (0.3.61's run) by 7.5. The engine's waits rest in WFE now, which wakes at once.
            boolean awakeOn = coresOn && "on".equals(prefs.getString("coreAwake", "off"));
            pb.environment().put("HV_CPU_PIN", coresOn ? "1" : "0");
            // 0.3.125, Gunyah: the engine's threads that are not the Mac's CPUs keep to the slow cores (android/runner.c);
            // Settings > Cores for the Mac: Off leaves them where Android puts them, as before.
            if (!install && gunyah() && !"off".equals(prefs.getString("coreTuning", "on")))
                pb.environment().put("HV_CPU_HELPERS_SLOW", "1");
            // 0.3.128, Gunyah: the app's threads that answer the Mac's GPU registers keep off the Mac's CPUs' cores
            // (android/pvg_reims.c, android/gpu/reims/host.c), and the engine's own memory stays out of swap (host/gunyah.c).
            if (!install && gunyah() && !"off".equals(prefs.getString("coreTuning", "on")))
                pb.environment().put("HV_REIMS_OFF_MAC_CORES", "1");
            if (!install && gunyah()) pb.environment().put("HV_GUNYAH_MLOCK", "1");
            // Settings > Big core: Leave out (the default) keeps the Mac's CPUs off a core faster than all the others.
            pb.environment().put("HV_CPU_PRIME", "use".equals(prefs.getString("bigCore", "avoid")) ? "1" : "0");
            String coreKept = "";
            try { coreKept = install ? "" : coreTuning(log, coresOn, awakeOn, cpus); }
            catch (Exception e) { appendLog(log, "henge app: cores: left as they are: " + e); }
            final String coreKeptNow = coreKept;
            // The Mac's disk: the data is flushed at each of macOS's flushes (fdatasync), not the file's times too.
            pb.environment().put("HV_FLUSH", "2");
            // Settings > Instant resume: Shut Down saves the running Mac (SIGUSR1, android/runner.c) and the next Start
            // goes on from it. Valid for this build, this Mac, its RAM and CPUs; the engine checks the disk too.
            // Settings > Give memory back: the memory balloon (devices/virtio_balloon.c), asking for nothing at start;
            // the screen's 🎈 sets how much (VNC message 254).
            if (!install && !gunyah() && "on".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("balloon", "off")))
                pb.environment().put("HV_BALLOON", "0");
            // 0.3.118: with Sound: Off the Mac gets no sound device at all (devices/vmapple.c), where it had one whose
            // sound went nowhere. Safari's GPU process dies on its sound thread; with no device it has none.
            if (soundDeviceOff) pb.environment().put("HV_NO_SOUND", "1");
            if (!install) { // the shared folder, at http://10.0.2.4 in macOS (android/runner.c)
                macAppsDir(this).mkdirs();
                macReportsDir(this).mkdirs(); // 0.3.113: where "curl -s http://10.0.2.4/.henge/reports | sh" puts crash reports
                pb.environment().put("HV_SHARE_DIR", shareDir(this).getPath());
                pb.environment().put("HV_SHARE_SOCKET", new File(files, "share.sock").getPath());
            }
            if (ambrosia) {
                // A Mac saved for instant resume holds RAM that goes with its disk as it was; once this boot has used the
                // disk the saved Mac no longer fits it, so it is dropped (a normal start drops a file it does not resume too).
                if (resumeFile(this).delete()) appendLog(log, "henge app: Boot firmware: Ambrosia: the Mac saved for instant resume is dropped");
                File[] fw = ambrosiaFiles(this, log);
                if (fw != null) {
                    pb.environment().put("HV_AMBROSIA", fw[0].getPath());
                    if (fw[1] != null) pb.environment().put("HV_AMBROSIA_BUNDLE", fw[1].getPath());
                    appendLog(log, "henge app: Boot firmware: Ambrosia (" + fw[0].getPath() + (fw[1] != null ? ", bundle " + fw[1].getName() : "") + ")");
                }
            }
            if (!install && !gunyah() && !ambrosia && instantResume(this)) {
                pb.environment().put("HV_RESUME_FILE", resumeFile(this).getPath());
                pb.environment().put("HV_RESUME_IDENT", "henge-android " + build);
            }
            // Graphics: reims: the Mac's screen size (Settings), every pixel of which is copied on this driver.
            // Settings > Mouse: Android's pointer: the Mac gets a USB absolute pointer beside its keyboard
            // (devices/xhci.c), which Android's pointer drives (ScreenActivity, message 251).
            pb.environment().put("HV_USB_TABLET",
                    "capture".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("mouse", "android")) ? "0" : "1");
            if (rgfx) pb.environment().put("HV_GPU_RGFX", "1");
            if (reims) {
                String macScreen = getSharedPreferences("henge", MODE_PRIVATE).getString("reimsMode", "1280x800");
                pb.environment().put("HV_REIMS_MODE", "half".equals(macScreen) ? halfScreen(this) : macScreen);
            }
            pb.redirectErrorStream(true);
            pb.redirectOutput(ProcessBuilder.Redirect.appendTo(log));
            try (FileOutputStream o = new FileOutputStream(log, true)) {
                o.write(("\n=== " + String.join(" ", cmd.subList(3, cmd.size())) + "\n").getBytes(StandardCharsets.UTF_8));
            }
            process = pb.start();
            if (!install) StallWatch.start(this);
            if (sound) new Thread(() -> playSound(log), "sound").start();
            if (!install) new Thread(() -> favourEngine(pidFile, log), "favour").start();
            if (!coreKeptNow.isEmpty()) new Thread(() -> coreWatch(pidFile, log, coreKeptNow), "core-watch").start();
            if (!install) fullSpeed(log, "on".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("fullspeed", "off")));
            code = process.waitFor();
        } catch (Exception e) {
            appendLog(log, "henge app: could not start the engine: " + e);
        }
        if (install) {
            // The restore tools' own log sits in the app's private files; put a copy where a computer
            // sees it over USB: Android/data/dev.henge.android/files/install.log.
            File rlog = new File(mac, "restore/install.log"), ext = getExternalFilesDir(null);
            if (rlog.exists() && ext != null) {
                try { Files.copy(rlog.toPath(), new File(ext, "install.log").toPath(),
                        java.nio.file.StandardCopyOption.REPLACE_EXISTING); } catch (Exception ignored) { }
            }
        }
        if (!install) fullSpeed(log, false);
        if (!install) hugePages(log, false);
        if (!install) coreTuningBack(log, getSharedPreferences("henge", MODE_PRIVATE));
        if (gunyah()) DeviceCheck.sh(true, "rm -f " + sq(new File(files, "gunyah-kmsg.txt").getPath()) + "; true"); // it ended: no reset
        if (reims && GpuView.loaded) { if (rgfx) GpuView.nativeRgfxStop(); else GpuView.nativeReimsStop(); }
        active.delete();
        if (!install) appendLog(log, "henge app: the engine exited (" + code + ")");
        exportLog(this);
        if (install && code == 0) {
            try { new File(files, "installed").createNewFile(); } catch (Exception ignored) { }
            // The restore image is 17 GB; kept by default so a reinstall needs no download.
            File done = findImage(this, release);
            if (deleteImage && done != null) done.delete();
        }
        // Graphics: Vulkan keeps guest RAM as a named file for the renderer, which removes the name once it
        // has it mapped; if it never attached, the file (as big as the Mac's memory) goes now.
        new File(mac, "disk.img.ram").delete();
        if (code > 128) appendLog(log, "henge app: the engine was killed by " + signalName(code - 128)
                + (code - 128 == 31 ? " (a syscall Android's seccomp filter does not allow)" : ""));
        if (!install && code == 3) {
            if (restartAllowed()) {
                appendLog(log, "henge app: macOS restarted: starting the Mac again");
                process = null;
                new Thread(() -> run(mode, ram, cpus, release, deleteImage, gpuAsked), "engine").start();
                return;
            }
            appendLog(log, "henge app: macOS restarted a fourth time in 10 minutes: not started again (start it yourself)");
        }
        state = install ? (code == 0 ? "installed" : "install failed (" + code + ")")
                        : (code == 0 ? "stopped" : "stopped (" + code + ")");
        process = null;
        shutdownAsked = 0;
        if (wake != null && wake.isHeld()) wake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    /** 0.3.111: takes back an engine that outlived the app's last process: the Mac shows as running (Stop works, Start
     *  makes no second one), the GPU starts again in this process (the engine waits for it: "waiting for the app's GPU"),
     *  and when the engine ends, what its shell would have done after it (files handed back, settings restored). */
    /** Install iPadOS: the firmware from the APK's assets, then the engine (as the app, no root) fetches os.img and
     *  systemos.img from Apple's restore image (android/ipados_fetch.c), resumable; progress goes to the log. */
    private void installIpados() {
        File files = getFilesDir(), dir = ipadosDir(this), log = logFile(this), pidFile = new File(files, "engine.pid");
        dir.mkdirs();
        appendLog(log, "\n=== iPadOS: install");
        int code = -1;
        File fw = new File(dir, "edk2-gunyah.fd"), part = new File(dir, "edk2-gunyah.fd.part");
        try (java.io.InputStream in = getAssets().open("ipados/edk2-gunyah.fd"); FileOutputStream out = new FileOutputStream(part)) {
            byte[] buf = new byte[1 << 16];
            for (int r; (r = in.read(buf)) > 0; ) out.write(buf, 0, r);
            out.getFD().sync();
        } catch (Exception e) {
            part.delete();
            appendLog(log, "henge app: this build of Henge carries no iPadOS firmware (" + e.getMessage() + "); pick one by hand");
        }
        if (part.isFile() && !part.renameTo(fw)) appendLog(log, "henge app: could not save " + fw.getPath());
        if (part.isFile() || fw.isFile()) appendLog(log, "henge: iPadOS firmware (edk2-gunyah, open source) in place");
        try {
            String engine = getApplicationInfo().nativeLibraryDir + "/libhengevm.so";
            ProcessBuilder pb = new ProcessBuilder("/system/bin/sh", "-c", "echo $$ > \"$HENGE_PID\"; exec \"$0\" \"$@\"",
                    engine, "--machine", "ipados", "--install-ipados", dir.getPath());
            pb.directory(files);
            pb.environment().put("HOME", files.getPath());
            pb.environment().put("TMPDIR", getCacheDir().getPath());
            pb.environment().put("HENGE_PID", pidFile.getPath());
            pb.environment().put("GLIBC_TUNABLES", "glibc.pthread.rseq=0");
            pb.redirectErrorStream(true);
            pb.redirectOutput(ProcessBuilder.Redirect.appendTo(log));
            process = pb.start();
            code = process.waitFor();
        } catch (Exception e) {
            appendLog(log, "henge app: could not start the engine: " + e);
        }
        appendLog(log, "henge app: iPadOS install: the engine exited (" + code + ")");
        exportLog(this);
        state = code == 0 ? "stopped" : "install stopped (" + code + ")";
        process = null;
        machine = "mac";
        if (wake != null && wake.isHeld()) wake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    /** Build iPadOS's Data seed: the engine (as the app, no root) reads os.img and writes data-seed.dbr and seed.json in
     *  ipadosDir for the kernel's owner Data volume UUID (runner.c --build-ipados-data); its lines go to the log. */
    private void buildIpadosData(String uuid) {
        File files = getFilesDir(), dir = ipadosDir(this), log = logFile(this), pidFile = new File(files, "engine.pid");
        appendLog(log, "\n=== iPadOS: Data seed for " + uuid);
        int code = -1;
        try {
            String engine = getApplicationInfo().nativeLibraryDir + "/libhengevm.so";
            ProcessBuilder pb = new ProcessBuilder("/system/bin/sh", "-c", "echo $$ > \"$HENGE_PID\"; exec \"$0\" \"$@\"",
                    engine, "--machine", "ipados", "--build-ipados-data", dir.getPath(), "--data-uuid", uuid == null ? "" : uuid);
            pb.directory(files);
            pb.environment().put("HOME", files.getPath());
            pb.environment().put("TMPDIR", getCacheDir().getPath());
            pb.environment().put("HENGE_PID", pidFile.getPath());
            pb.environment().put("GLIBC_TUNABLES", "glibc.pthread.rseq=0");
            pb.redirectErrorStream(true);
            pb.redirectOutput(ProcessBuilder.Redirect.appendTo(log));
            process = pb.start();
            code = process.waitFor();
        } catch (Exception e) {
            appendLog(log, "henge app: could not start the engine: " + e);
        }
        appendLog(log, "henge app: iPadOS Data seed: the engine exited (" + code + ")");
        exportLog(this);
        state = code == 0 ? "stopped" : "data seed stopped (" + code + ")";
        process = null;
        machine = "mac";
        if (wake != null && wake.isHeld()) wake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    /** iPad > Graphics: 3D (experimental): Apple's paravirtual GPU, answered by reims-vgpu in this process as the Mac's
     *  (Graphics: reims). It needs a boot disk with Apple's GPU drivers (ipados/linux/gpu). */
    public static boolean ipadosGpu3d(Context c) {
        return GpuView.loaded && "reims".equals(c.getSharedPreferences("henge", MODE_PRIVATE).getString("ipadosGpu", "none"));
    }

    /** reims-vgpu up for the iPad before the engine asks for it; false: this run draws in software. */
    private boolean startIpadosGpu(File dir, File log) {
        File link = new File(dir, "gpu.reims");
        link.delete(); // the last run's: the app attaches only to the one this engine is about to make
        android.content.SharedPreferences prefs = getSharedPreferences("henge", MODE_PRIVATE);
        DeviceCheck.sh(true, "sysctl -w vm.max_map_count=2097152; true"); // as the Mac's (runMac)
        udmabuf(log, "on".equals(prefs.getString("zerocopy", "off")));
        File driver = !"turnip".equals(prefs.getString("reimsDriver", "turnip")) ? null
                : !"stock".equals(prefs.getString("turnipBuild", "henge")) && GpuView.turnipHenge(this) != null ? GpuView.turnipHenge(this)
                : GpuView.turnip(this);
        if (GpuView.nativeReimsStart(link.getPath(), log.getPath(), reimsHomeDir(this).getPath(), driver == null ? null : driver.getPath())) return true;
        appendLog(log, "henge app: this build has no reims-vgpu; the iPad draws in software");
        return false;
    }

    /** iPadOS: the engine as root (Gunyah), on the files in ipadosDir; its serial console goes to the log. */
    private void runIpados(int ram, int cpus) {
        state = "running";
        File files = getFilesDir(), dir = ipadosDir(this), log = logFile(this), pidFile = new File(files, "engine.pid");
        String engine = getApplicationInfo().nativeLibraryDir + "/libhengevm.so";
        int uid = android.os.Process.myUid();
        android.content.SharedPreferences prefs = getSharedPreferences("henge", MODE_PRIVATE);
        // iPadOS, its GPU side and Android share what is left of the tablet: Android's idle apps give theirs back first
        // (what Android itself does when it runs short, and it ended Henge first in 0.3.146).
        DeviceCheck.sh(true, "am kill-all; true", 15);
        boolean gpu = ipadosGpu3d(this) && startIpadosGpu(dir, log);
        String coreKept = "";
        try { coreKept = coreTuning(log, !"off".equals(prefs.getString("coreTuning", "on")), false, cpus); }
        catch (Exception e) { appendLog(log, "henge app: cores: left as they are: " + e); }
        final String kept = coreKept;
        pidFile.delete(); // the last engine's: favourEngine and coreWatch wait for this one's
        StringBuilder q = new StringBuilder();
        q.append("export HOME=").append(sq(files.getPath())).append(" TMPDIR=").append(sq(getCacheDir().getPath()))
         .append(" HENGE_PID=").append(sq(pidFile.getPath()))
         .append(" HENGE_APP_UID=").append(uid) // gpu.reims, made by root, becomes the app's (hv_android_share_with_app)
         .append(" GLIBC_TUNABLES=glibc.pthread.rseq=0; cd ").append(sq(files.getPath()))
         .append(" && ulimit -s 65520 2>/dev/null; touch engine.root; ")
         .append(sq(engine)).append(" --machine ipados --ipados-dir ").append(sq(dir.getPath()))
         .append(" --ram ").append(ram).append(" --cpus ").append(cpus).append(gpu ? " --gpu reims" : "")
         .append(" & echo $! > \"$HENGE_PID\"; wait $!; code=$?; chown -R ").append(uid).append(':').append(uid).append(' ')
         .append(sq(dir.getPath())).append("; restorecon -RF ").append(sq(dir.getPath()))
         .append(" 2>/dev/null; rm -f engine.root; exit $code");
        int code = -1;
        try {
            ProcessBuilder pb = new ProcessBuilder("su", "-c", q.toString());
            pb.directory(files);
            pb.redirectErrorStream(true);
            pb.redirectOutput(ProcessBuilder.Redirect.appendTo(log));
            try (FileOutputStream o = new FileOutputStream(log, true)) {
                o.write(("\n=== iPadOS: --machine ipados --ipados-dir " + dir.getPath() + " --ram " + ram + " --cpus " + cpus + "\n")
                        .getBytes(StandardCharsets.UTF_8));
            }
            process = pb.start();
            StallWatch.start(this);
            new Thread(() -> favourEngine(pidFile, log), "favour").start();
            if (!kept.isEmpty()) new Thread(() -> coreWatch(pidFile, log, kept), "core-watch").start();
            fullSpeed(log, "on".equals(prefs.getString("fullspeed", "off")));
            code = process.waitFor();
        } catch (Exception e) {
            appendLog(log, "henge app: could not start the engine: " + e);
        }
        fullSpeed(log, false);
        coreTuningBack(log, prefs);
        if (gpu) GpuView.nativeReimsStop();
        appendLog(log, "henge app: iPadOS: the engine exited (" + code + ")");
        exportLog(this);
        state = code == 0 ? "stopped" : "stopped (" + code + ")";
        process = null;
        machine = "mac";
        if (wake != null && wake.isHeld()) wake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    private void adopt(int pid) {
        File files = getFilesDir(), mac = macDir(this), log = logFile(this), active = new File(files, "run.active");
        android.content.SharedPreferences prefs = getSharedPreferences("henge", MODE_PRIVATE);
        if (pid <= 0 || liveEngine(this) != pid) { stopForeground(STOP_FOREGROUND_REMOVE); stopSelf(); return; }
        adoptedPid = pid;
        state = "running";
        String cmdline = adoptedCmdline;
        if (cmdline.contains("--engine gunyah")) engineMode = "gunyah";
        if (cmdline.contains("--machine ipados")) { engineMode = "gunyah"; machine = "ipados"; }
        String last = "";
        try { last = new String(Files.readAllBytes(active.toPath()), StandardCharsets.UTF_8).trim(); } catch (Exception ignored) { }
        String lastMode = last.contains("@") ? last.substring(0, last.indexOf('@')) : last;
        boolean ipados = "ipados".equals(machine);
        boolean reims = !ipados && (lastMode.startsWith("reims") || cmdline.contains("--gpu reims"));
        long logFrom = log.length();
        logLastCrash(log);
        appendLog(log, "henge app: " + (ipados ? "iPadOS" : "the Mac") + " was still running (engine " + pid + ") after the app's process ended: taken back");
        if (!ipados && "reims-rgfx".equals(lastMode) && GpuView.loaded) {
            if (!GpuView.nativeRgfxStart(new File(mac, "gpu.reims").getPath(), log.getPath(), reimsHomeDir(this).getPath()))
                appendLog(log, "henge app: today's runtime could not start again; Stop the Mac and start it");
        } else if (reims && GpuView.loaded) {
            String vulkanLib = null;
            File t = "reims-turnip-henge".equals(lastMode) ? GpuView.turnipHenge(this)
                    : "reims-turnip".equals(lastMode) ? GpuView.turnip(this) : null;
            if (t != null) vulkanLib = t.getPath();
            if (!GpuView.nativeReimsStart(new File(mac, "gpu.reims").getPath(), log.getPath(), reimsHomeDir(this).getPath(), vulkanLib))
                appendLog(log, "henge app: the GPU could not start again; Stop the Mac and start it");
        }
        if (ipados && cmdline.contains("--gpu reims"))
            appendLog(log, "henge app: the iPad's screen cannot come back (its GPU's state was in the app's last process): Stop it and run it again");
        // 0.3.112: the sound too (0.3.111 took the Mac back silent).
        if (!ipados && !"off".equals(prefs.getString("sound", "on"))) new Thread(() -> playSound(log), "sound").start();
        // 0.3.112: the Mac's screen cannot come back: its GPU's objects (FIFOs, root page) lived in the app's last
        // process, and a new reims device has none of them (0.3.111's run: "resumed FIFO 1 is not below the FIFO count
        // 0" at every restart macOS tried, no frame after). So macOS is asked to shut down cleanly (the engine presses
        // its power button and confirms), not left running blind until a Stop ends it uncleanly.
        if (reims) {
            if (knowsShutDown(this)) {
                try {
                    Thread.sleep(3000); // the GPU up first: macOS's shut down draws through it
                    signal(this, pid, 12);
                    askedShutDown(this, pid, "the Mac's screen cannot come back after the GPU's crash (its GPU's state "
                            + "was in the app's last process): macOS asked to shut down cleanly; start it again after");
                } catch (Exception ignored) { }
            } else {
                appendLog(log, "henge app: the Mac's screen cannot come back after the GPU's crash, and its engine is of an "
                        + "earlier build: Shut Down ends it");
            }
        }
        while (liveEngine(this) == pid) {
            try { Thread.sleep(2000); } catch (InterruptedException ignored) { }
        }
        if (reims && GpuView.loaded) { if ("reims-rgfx".equals(lastMode)) GpuView.nativeRgfxStop(); else GpuView.nativeReimsStop(); }
        int uid = android.os.Process.myUid();
        DeviceCheck.sh(true, "chown -R " + uid + ":" + uid + " " + sq(files.getPath()) + " " + sq(getCacheDir().getPath())
                + "; restorecon -RF " + sq(files.getPath()) + " 2>/dev/null; rm -f " + sq(new File(files, "engine.root").getPath())
                + " " + sq(new File(files, "gunyah-kmsg.txt").getPath()) + "; true", 60);
        fullSpeed(log, false);
        hugePages(log, false);
        coreTuningBack(log, prefs);
        active.delete();
        String said = "";
        try (java.io.RandomAccessFile f = new java.io.RandomAccessFile(log, "r")) {
            long from = Math.max(logFrom, f.length() - 65536);
            byte[] b = new byte[(int) (f.length() - from)];
            f.seek(from);
            f.readFully(b);
            said = new String(b, StandardCharsets.UTF_8);
        } catch (Exception ignored) { }
        appendLog(log, "henge app: the engine exited" + (said.contains("hengevm: stopped: macOS restarted")
                ? " (macOS restarted: start the Mac again)" : ""));
        exportLog(this);
        adoptedPid = 0;
        machine = "mac";
        state = "stopped";
        shutdownAsked = 0;
        process = null;
        if (wake != null && wake.isHeld()) wake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    /** Android's record of this app's last death (ApplicationExitInfo, Android 11+), with the tombstone's
     *  backtrace from Android 12: the native crash the app's own handler may not have caught. Answers its reason
     *  and status, or null where Android keeps no record. */
    private int[] logLastCrash(File log) {
        if (android.os.Build.VERSION.SDK_INT < 30) return null;
        int[] death = null;
        try {
            android.app.ActivityManager am = (android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE);
            java.util.List<android.app.ApplicationExitInfo> exits = am.getHistoricalProcessExitReasons(null, 0, 1);
            if (exits.isEmpty()) return null;
            android.app.ApplicationExitInfo e = exits.get(0);
            death = new int[]{e.getReason(), e.getStatus()};
            appendLog(log, "henge app: Android's record of the last death: reason " + e.getReason() + " (" + exitReason(e.getReason())
                    + "), status " + e.getStatus() + ", " + e.getDescription() + ", at " + new java.util.Date(e.getTimestamp()));
            if (android.os.Build.VERSION.SDK_INT >= 31 && e.getReason() == android.app.ApplicationExitInfo.REASON_CRASH_NATIVE) {
                try (java.io.InputStream in = e.getTraceInputStream()) {
                    if (in == null) { appendLog(log, "henge app: no tombstone kept"); return death; }
                    java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(in, StandardCharsets.UTF_8));
                    StringBuilder sb = new StringBuilder("henge app: tombstone:\n");
                    int lines = 0;
                    boolean inFrames = false;
                    for (String l; (l = r.readLine()) != null && lines < 120; ) {
                        // The header (signal, fault address, abort message), the registers' first lines and the backtrace.
                        if (l.startsWith("signal ") || l.startsWith("Abort message") || l.startsWith("Cause") || l.startsWith("pid:"))
                            { sb.append("  ").append(l).append('\n'); lines++; }
                        if (l.startsWith("backtrace:")) inFrames = true;
                        else if (inFrames && l.trim().startsWith("#")) { sb.append("  ").append(l.trim()).append('\n'); lines++; }
                        else if (inFrames && l.trim().isEmpty()) inFrames = false;
                    }
                    appendLog(log, sb.toString());
                }
            }
        } catch (Exception ex) {
            appendLog(log, "henge app: could not read Android's record of the last death: " + ex);
        }
        return death;
    }

    private static String exitReason(int r) {
        switch (r) {
            case android.app.ApplicationExitInfo.REASON_CRASH_NATIVE: return "native crash";
            case android.app.ApplicationExitInfo.REASON_CRASH: return "Java crash";
            case android.app.ApplicationExitInfo.REASON_LOW_MEMORY: return "low memory";
            case android.app.ApplicationExitInfo.REASON_ANR: return "ANR";
            case android.app.ApplicationExitInfo.REASON_SIGNALED: return "signalled";
            case android.app.ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE: return "excessive resource usage";
            case android.app.ApplicationExitInfo.REASON_USER_REQUESTED: return "user requested";
            case android.app.ApplicationExitInfo.REASON_OTHER: return "other";
            case android.app.ApplicationExitInfo.REASON_USER_STOPPED: return "stopped by the user";
            case android.app.ApplicationExitInfo.REASON_DEPENDENCY_DIED: return "a process it depends on died";
            case android.app.ApplicationExitInfo.REASON_PERMISSION_CHANGE: return "a permission changed";
            case android.app.ApplicationExitInfo.REASON_EXIT_SELF: return "it exited by itself";
            case android.app.ApplicationExitInfo.REASON_INITIALIZATION_FAILURE: return "it failed to start";
            case 14: return "frozen too long";   // REASON_FREEZER, API 34
            case 15: return "its package changed state"; // REASON_PACKAGE_STATE_CHANGE, API 34
            case 16: return "the app was updated";       // REASON_PACKAGE_UPDATED, API 34
            default: return "?";
        }
    }

    /**
     * The engine among Android's foreground work. Android schedules by group: a process outside "top-app"
     * may be kept off the fastest cores and held to lower CPU frequencies, and the engine is a child process
     * Android knows nothing about. With root, it is put into the top-app groups (which cores it may use, and
     * how eagerly the CPU speeds up for it); without root nothing changes, and the log says so.
     */
    private void favourEngine(File pidFile, File log) {
        try {
            String pid = "";
            for (int i = 0; i < 20 && pid.isEmpty(); i++) {
                Thread.sleep(500);
                try { pid = new String(Files.readAllBytes(pidFile.toPath()), StandardCharsets.UTF_8).trim(); } catch (Exception ignored) { }
            }
            if (!pid.matches("[0-9]+") || !busy()) return;
            String sh = "n=0; for d in /dev/cpuset/top-app /dev/cpuctl/top-app /dev/stune/top-app; do "
                    + "[ -e $d/cgroup.procs ] && echo " + pid + " > $d/cgroup.procs && n=$((n+1)); done; echo $n";
            Process p = new ProcessBuilder("su", "-c", sh).redirectErrorStream(true).start();
            StringBuilder sb = new StringBuilder();
            try (java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(p.getInputStream(), StandardCharsets.UTF_8))) {
                for (String l; (l = r.readLine()) != null; ) sb.append(l).append(' ');
            }
            String out = sb.toString().trim();
            appendLog(log, p.waitFor() == 0 && out.matches("[1-9]")
                    ? "henge app: the engine runs among Android's foreground work (top-app, " + out + " groups)"
                    : "henge app: could not put the engine among Android's foreground work (no root?): " + out);
        } catch (Exception e) {
            appendLog(log, "henge app: could not put the engine among Android's foreground work: " + e);
        }
    }

    /** The tablet's cores by kind, as the engine reckons them (android/runner.c hv_host_cpu_thread, the same rule). */
    private static final class Cores {
        final java.util.List<Integer> slow = new ArrayList<>();  // the slowest kind
        final java.util.List<Integer> mac = new ArrayList<>();   // one per Mac CPU: the fastest first, of a speed the highest number first
        final java.util.List<Integer> spare = new ArrayList<>(); // fast cores no Mac CPU has
        final java.util.List<Integer> fast = new ArrayList<>();  // mac + spare
    }

    /** null where the cores' speeds cannot be read, are all one speed, or there are fewer fast cores than Mac CPUs. */
    private static Cores cores(int macCpus, boolean leaveBig) {
        java.util.List<long[]> all = new ArrayList<>(); // {core, kHz}
        for (int i = 0; i < 64; i++) {
            try {
                String t = new String(Files.readAllBytes(new File("/sys/devices/system/cpu/cpu" + i + "/cpufreq/cpuinfo_max_freq").toPath()),
                        StandardCharsets.UTF_8).trim();
                all.add(new long[]{i, Long.parseLong(t)});
            } catch (Exception e) { break; }
        }
        if (all.isEmpty()) return null;
        long lo = Long.MAX_VALUE, hi = 0;
        for (long[] c : all) { lo = Math.min(lo, c[1]); hi = Math.max(hi, c[1]); }
        if (lo == hi) return null;
        Cores k = new Cores();
        java.util.List<long[]> fast = new ArrayList<>();
        for (long[] c : all) { if (c[1] > lo) fast.add(c); else k.slow.add((int) c[0]); }
        final java.util.Comparator<long[]> order = (a, b) -> a[1] != b[1] ? Long.compare(b[1], a[1]) : Long.compare(b[0], a[0]);
        java.util.Collections.sort(fast, order);
        if (macCpus < 1 || macCpus > fast.size()) return null;
        // As the engine: a core faster than all the others goes last where the rest are enough (Settings > Big core).
        if (leaveBig && fast.size() >= 2 && fast.get(0)[1] > fast.get(1)[1] && fast.size() - 1 >= macCpus) fast.add(fast.remove(0));
        for (int i = 0; i < fast.size(); i++) {
            int core = (int) fast.get(i)[0];
            k.fast.add(core);
            if (i < macCpus) k.mac.add(core); else k.spare.add(core);
        }
        return k;
    }

    private static String list(java.util.Collection<Integer> cores) {
        java.util.List<Integer> sorted = new ArrayList<>(cores);
        java.util.Collections.sort(sorted);
        StringBuilder sb = new StringBuilder();
        for (int c : sorted) sb.append(sb.length() > 0 ? "," : "").append(c);
        return sb.toString();
    }

    /** A kernel list of cores ("0-3,7") as a set; null where it is not one. */
    private static java.util.Set<Integer> parseCores(String text) {
        java.util.Set<Integer> set = new java.util.TreeSet<>();
        try {
            for (String part : text.trim().split(",")) {
                if (part.isEmpty()) continue;
                String[] ends = part.split("-");
                int a = Integer.parseInt(ends[0].trim()), b = ends.length > 1 ? Integer.parseInt(ends[1].trim()) : a;
                if (a < 0 || b < a || b > 255) return null;
                for (int c = a; c <= b; c++) set.add(c);
            }
        } catch (Exception e) { return null; }
        return set.isEmpty() ? null : set;
    }

    /** The files coreTuning may write and put back, and what may be written to them: nothing else reaches a root shell. */
    private static boolean tunable(String file, String value) {
        return (file.matches("/dev/cpuset/[a-z-]+/cpus") || file.matches("/sys/devices/system/cpu/cpu[0-9]+/power/pm_qos_resume_latency_us")
                || file.matches("/sys/devices/system/cpu/cpu[0-9]+/cpufreq/scaling_max_freq")
                || file.equals("/proc/sys/vm/page-cluster") || file.equals("/sys/kernel/mm/lru_gen/enabled"))
                && value.matches("[0-9a-zA-Z,/-]{1,40}");
    }

    private static String restoreScript(String kept) {
        StringBuilder sh = new StringBuilder();
        for (String line : kept.split("\n")) {
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            String f = line.substring(0, eq), v = line.substring(eq + 1);
            if (tunable(f, v)) sh.append("echo ").append(v).append(" > ").append(f).append("; ");
        }
        return sh.toString();
    }

    /**
     * Settings > Cores for the Mac, and > Fast cores awake (root; 0.3.56). While the Mac runs, each put back
     * when it stops, by a root shell that waits for the engine to go where the app itself is killed
     * ({@link #coreWatch}), or else at the next start:
     *
     * - Android's other groups are kept off the Mac's cores. The engine gives each of the Mac's CPUs a fast
     *   core of its own (android/runner.c); the log had those threads standing ready without a core 3 to 10%
     *   of the time. `background`, `system-background` and `restricted` go to the slow cores. A group is only
     *   ever narrowed, never given a core it did not have. `foreground` (Android's own services, the
     *   compositor, touch input) and `top-app` (the engine and this app's GPU threads) keep what they have:
     *   narrowing the first would trade the Mac's speed for the screen's and the touch's.
     * - Swap: the log gets what the tablet swaps to and how (zram's compressor and how well it packs, any swap
     *   on storage, swappiness), since a page that comes back is unpacked on the Mac's cores. Two settings
     *   that cost nothing are set: `vm.page-cluster` 0 (no read-ahead from swap: with zram each page read ahead
     *   is unpacked for nothing), and the kernel's newer page reclaim (`lru_gen`) on where the kernel has it
     *   and it is off. The compressor itself cannot be changed while swap is in use.
     * - Fast cores awake (its own setting): the fast cores take no idle state that needs more than 100 us to
     *   leave (`pm_qos_resume_latency_us`). The Mac's CPUs and the app's GPU threads hand work to each other
     *   thousands of times a second, each hand-over waking a sleeping core. Costs a little power.
     *
     * Answers what was changed, as lines of file=value-as-it-was, "" where nothing was.
     */
    private String coreTuning(File log, boolean groups, boolean awake, int macCpus) {
        android.content.SharedPreferences p = getSharedPreferences("henge", MODE_PRIVATE);
        coreTuningBack(log, p);
        // Settings > Steady speed: the Mac's cores capped at 85% of their top clock, so they hold it and do not
        // climb to the tablet's heat limit and get cut to two thirds (1.7 of 2.6 GHz in the logs).
        boolean steady = groups && "on".equals(p.getString("steadySpeed", "off"));
        if (!groups && !awake) return "";
        Cores k = cores(macCpus, !"use".equals(p.getString("bigCore", "avoid")));
        if (k == null) {
            appendLog(log, "henge app: cores: the tablet's cores are of one speed, or fewer fast ones than the Mac has CPUs: nothing is set");
            return "";
        }
        java.util.Map<String, String> want = new java.util.LinkedHashMap<>();
        StringBuilder read = new StringBuilder();
        java.util.List<String> files = new ArrayList<>();
        if (groups) {
            for (String g : new String[]{"background", "system-background", "restricted"}) files.add("/dev/cpuset/" + g + "/cpus");
            files.add("/proc/sys/vm/page-cluster");
            files.add("/sys/kernel/mm/lru_gen/enabled");
        }
        // Kept out of deep idle: the Mac's cores only (0.3.61); a spare core sleeps as deep as it likes.
        if (awake) for (int c : k.mac) files.add("/sys/devices/system/cpu/cpu" + c + "/power/pm_qos_resume_latency_us");
        if (steady && k != null) for (int c : k.mac) {
            files.add("/sys/devices/system/cpu/cpu" + c + "/cpufreq/scaling_max_freq");
            files.add("/sys/devices/system/cpu/cpu" + c + "/cpufreq/cpuinfo_max_freq");
        }
        for (String f : files) read.append("echo \"").append(f).append("=$(cat ").append(f).append(" 2>/dev/null)\"; ");
        java.util.Map<String, String> now = new java.util.LinkedHashMap<>();
        for (String line : DeviceCheck.sh(true, read + "true").split("\n")) {
            int eq = line.indexOf('=');
            if (eq > 0 && !line.substring(eq + 1).trim().isEmpty()) now.put(line.substring(0, eq).trim(), line.substring(eq + 1).trim());
        }
        if (now.isEmpty()) {
            appendLog(log, "henge app: cores: no root, or nothing to read: nothing is set");
            return "";
        }
        StringBuilder said = new StringBuilder();
        if (groups) {
            java.util.Set<Integer> slow = new java.util.TreeSet<>(k.slow);
            for (String g : new String[]{"background", "system-background", "restricted"}) {
                String f = "/dev/cpuset/" + g + "/cpus";
                java.util.Set<Integer> has = now.containsKey(f) ? parseCores(now.get(f)) : null;
                if (has == null) continue;
                java.util.Set<Integer> to = new java.util.TreeSet<>(has);
                to.retainAll(slow);
                if (to.isEmpty() || to.equals(has)) continue;
                want.put(f, list(to));
                said.append(said.length() > 0 ? ", " : "").append(g).append(' ').append(now.get(f)).append(" -> ").append(list(to));
            }
            String cluster = now.get("/proc/sys/vm/page-cluster");
            if (cluster != null && cluster.matches("[1-9][0-9]*")) {
                want.put("/proc/sys/vm/page-cluster", "0");
                said.append(said.length() > 0 ? ", " : "").append("page-cluster ").append(cluster).append(" -> 0");
            }
            String gen = now.get("/sys/kernel/mm/lru_gen/enabled");
            if (gen != null && gen.matches("0x0+")) {
                want.put("/sys/kernel/mm/lru_gen/enabled", "y");
                said.append(said.length() > 0 ? ", " : "").append("lru_gen ").append(gen).append(" -> on");
            }
        }
        if (steady) {
            String capped = "";
            for (int c : k.mac) {
                String f = "/sys/devices/system/cpu/cpu" + c + "/cpufreq/scaling_max_freq";
                String was = now.get(f), top = now.get("/sys/devices/system/cpu/cpu" + c + "/cpufreq/cpuinfo_max_freq");
                if (was == null || top == null || !was.matches("[0-9]+") || !top.matches("[0-9]+")) continue;
                long cap = Long.parseLong(top) * 85 / 100;
                if (Long.parseLong(was) <= cap) continue; // lower already (the tablet's own limit): left alone
                want.put(f, Long.toString(cap));
                capped = String.format(java.util.Locale.US, "%.1f GHz", cap / 1e6);
            }
            if (!capped.isEmpty()) said.append(said.length() > 0 ? ", " : "").append("the Mac's cores capped at ").append(capped);
        }
        int woken = 0;
        if (awake) {
            for (int c : k.mac) {
                String f = "/sys/devices/system/cpu/cpu" + c + "/power/pm_qos_resume_latency_us";
                String was = now.get(f);
                // "0" is the kernel's "any latency"; a limit already at or under ours is left alone.
                if (was == null || !was.matches("[0-9]+") || (!was.equals("0") && Long.parseLong(was) <= 100)) continue;
                want.put(f, "100");
                woken++;
            }
            if (woken > 0) said.append(said.length() > 0 ? ", " : "").append("idle states over 100 us off on cores ").append(list(k.mac));
        }
        StringBuilder keep = new StringBuilder(), write = new StringBuilder();
        for (java.util.Map.Entry<String, String> e : want.entrySet()) {
            String was = now.get(e.getKey());
            if (was == null || !tunable(e.getKey(), was) || !tunable(e.getKey(), e.getValue())) continue; // not something this could put back
            keep.append(e.getKey()).append('=').append(was).append('\n');
            write.append("echo ").append(e.getValue()).append(" > ").append(e.getKey()).append("; ");
        }
        if (keep.length() > 0) {
            p.edit().putString("coreKnobs", keep.toString()).commit(); // before the writes: a kill between them still puts them back
            DeviceCheck.sh(true, write + "true", 20);
        }
        appendLog(log, "henge app: cores: the Mac's CPUs have cores " + list(k.mac) + " (the engine binds them), "
                + (k.spare.isEmpty() ? "no fast core is left over" : "core " + list(k.spare) + " is left to the GPU side and Android") + ", slow cores "
                + list(k.slow) + "; set while the Mac runs: " + (said.length() > 0 ? said : "nothing (all as wanted already)"));
        if (groups) {
            // What the tablet swaps to, for the log: nothing here is changed.
            String swap = DeviceCheck.sh(true, "echo \"swappiness $(cat /proc/sys/vm/swappiness 2>/dev/null)\"; "
                    + "for z in /sys/block/zram*; do [ -e $z/comp_algorithm ] && echo \"${z##*/}: compressor $(cat $z/comp_algorithm), "
                    + "mm_stat $(cat $z/mm_stat 2>/dev/null)\"; done; cat /proc/swaps 2>/dev/null; true").trim();
            appendLog(log, "henge app: swap: " + (swap.isEmpty() ? "nothing readable" : swap.replace("\n", " | "))
                    + " (mm_stat: bytes stored, bytes they take packed, memory used, ...; a swap that is not zram is on storage and slower: "
                    + "Xiaomi's Memory extension)");
        }
        if (awake) {
            int first = k.fast.get(0);
            String states = DeviceCheck.sh(true, "for s in /sys/devices/system/cpu/cpu" + first + "/cpuidle/state*; do "
                    + "[ -e $s/name ] && echo \"$(cat $s/name) $(cat $s/latency) us\"; done; true").trim();
            appendLog(log, "henge app: cores: core " + first + "'s idle states and what each takes to leave: "
                    + (states.isEmpty() ? "not readable" : states.replace("\n", ", ")));
        }
        return keep.toString();
    }

    /** Puts back what {@link #coreTuning} changed (when the Mac stops, or at the next start after a kill). */
    private void coreTuningBack(File log, android.content.SharedPreferences p) {
        String kept = p.getString("coreKnobs", "");
        if (kept.isEmpty()) return;
        String sh = restoreScript(kept);
        if (!sh.isEmpty()) DeviceCheck.sh(true, sh + "true", 20);
        p.edit().remove("coreKnobs").commit();
        appendLog(log, "henge app: cores: Android's groups, swap settings and idle states are as they were again");
    }

    /**
     * A root shell that puts {@link #coreTuning}'s changes back when the engine is gone, whatever became of this
     * app: Android may end the app for memory (it has), and the tablet's other apps would stay on the slow cores
     * until Henge was next opened. It waits on the engine's pid, which dies with the app.
     */
    private void coreWatch(File pidFile, File log, String kept) {
        try {
            String sh = restoreScript(kept);
            if (sh.isEmpty()) return;
            String pid = "";
            for (int i = 0; i < 20 && pid.isEmpty(); i++) {
                Thread.sleep(500);
                try { pid = new String(Files.readAllBytes(pidFile.toPath()), StandardCharsets.UTF_8).trim(); } catch (Exception ignored) { }
            }
            if (!pid.matches("[0-9]+")) return;
            // Not where a newer engine has started meanwhile (a quick stop and start): that run's settings are its own
            // to put back. The pid file still names this engine where nothing started after it.
            String mine = pidFile.getPath().matches("[A-Za-z0-9_./~-]+")
                    ? "[ \"$(cat " + pidFile.getPath() + " 2>/dev/null)\" = \"" + pid + "\" ] || exit 0; " : "";
            // The script holds only what restoreScript let through (paths and plain values): no quote can end it early.
            DeviceCheck.sh(true, "nohup sh -c 'while [ -d /proc/" + pid + " ]; do sleep 5; done; " + mine + sh + "true' >/dev/null 2>&1 &", 10);
            appendLog(log, "henge app: cores: a root shell puts them back when the engine (" + pid + ") is gone, also where Android ends this app");
        } catch (Exception e) {
            appendLog(log, "henge app: cores: no watch for the engine's end (" + e + "); they are put back when the Mac stops, or at the next start");
        }
    }

    /**
     * Settings > Full speed (root): every CPU's frequency governor set to `performance` while the Mac runs, so
     * the cores the JIT runs on stay at their highest frequency instead of climbing to it after each pause.
     * The governors as they were are kept in the preferences and put back when the Mac stops; a stop that
     * never got here (the app killed) is put right at the next start, on or off.
     */
    private void fullSpeed(File log, boolean on) {
        android.content.SharedPreferences p = getSharedPreferences("henge", MODE_PRIVATE);
        String saved = p.getString("governors", "");
        if (!saved.isEmpty()) {
            StringBuilder sh = new StringBuilder();
            for (String s : saved.split(" ")) {
                String[] kv = s.split("=");
                if (kv.length == 2 && kv[0].matches("policy[0-9]+") && kv[1].matches("[a-z_]+"))
                    sh.append("echo ").append(kv[1]).append(" > /sys/devices/system/cpu/cpufreq/").append(kv[0]).append("/scaling_governor; ");
            }
            DeviceCheck.sh(true, sh + "true");
            p.edit().remove("governors").commit();
            appendLog(log, "henge app: full speed off: the CPU governors are as they were (" + saved + ")");
        }
        if (!on) return;
        String was = DeviceCheck.sh(true, "for p in /sys/devices/system/cpu/cpufreq/policy*; do "
                + "grep -qw performance $p/scaling_available_governors || continue; "
                + "echo -n \"${p##*/}=$(cat $p/scaling_governor) \"; done; true").trim();
        if (was.isEmpty()) {
            appendLog(log, "henge app: full speed: no root, or this kernel has no `performance` governor");
            return;
        }
        p.edit().putString("governors", was).commit();
        DeviceCheck.sh(true, "for p in /sys/devices/system/cpu/cpufreq/policy*; do echo performance > $p/scaling_governor; done; true");
        appendLog(log, "henge app: full speed: CPU governors set to performance (were " + was + "); now "
                + DeviceCheck.sh(true, "cat /sys/devices/system/cpu/cpufreq/policy*/scaling_governor | tr '\\n' ' '; true").trim());
    }

    /**
     * Settings > Huge pages (root): the kernel's huge pages for shared memory set to `advise` while the Mac
     * runs, so the Mac's RAM (a memfd the engine asks huge pages for, devices/vmapple.c) is in 2 MB pages.
     * The setting as it was is kept and put back when the Mac stops, or at the next start. Answers whether
     * the kernel now gives them.
     *
     * 0.3.53: asking was not enough. On the tablet (build 57) On showed no huge pages in the log and Eager 14 to
     * 18 MB of 4096. The kernel hands one out only where 2 MB of memory lie free in one piece at that moment; the
     * likely cause (not measured until this build's log lines) is free memory in crumbs after hours of use, and
     * kernel settings that do not make room. So, while the Mac runs (each put back after): the free memory is
     * compacted once before the engine starts ({@link #hugeCompact}), and the kernel's own settings for huge
     * pages are set so that it tries for one when the Mac touches its memory and gathers the Mac's small pages
     * into huge ones in the background ({@link #hugeKnobs}). The log says what each step found.
     */
    private boolean hugePages(File log, boolean on) {
        android.content.SharedPreferences p = getSharedPreferences("henge", MODE_PRIVATE);
        final String file = THP + "shmem_enabled";
        String saved = p.getString("shmemHuge", "");
        if (saved.matches("[a-z_]+")) {
            DeviceCheck.sh(true, "echo " + saved + " > " + file + "; true");
            p.edit().remove("shmemHuge").commit();
            appendLog(log, "henge app: huge pages off: shared memory's are `" + saved + "` again");
        }
        hugeKnobsBack(log, p);
        if (!on) return false;
        // The file reads like "always within_size advise [never] deny force": the one in brackets is set.
        String now = DeviceCheck.sh(true, "cat " + file + "; true").trim();
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("\\[([a-z_]+)\\]").matcher(now);
        if (!m.find() || !now.contains("advise")) {
            appendLog(log, "henge app: huge pages: no root, or this kernel has none for shared memory (" + now + ")");
            return false;
        }
        String was = m.group(1);
        if (was.equals("never") || was.equals("deny")) {
            p.edit().putString("shmemHuge", was).commit();
            DeviceCheck.sh(true, "echo advise > " + file + "; true");
        }
        String after = DeviceCheck.sh(true, "cat " + file + "; true").trim();
        appendLog(log, "henge app: huge pages: shared memory's were `" + was + "`, now: " + after);
        boolean gives = after.contains("[advise]") || after.contains("[always]") || after.contains("[within_size]") || after.contains("[force]");
        if (gives) {
            try { hugeKnobs(log, p); } catch (Exception e) { appendLog(log, "henge app: huge pages: the kernel's settings were left as they are: " + e); }
            try { hugeCompact(log); } catch (Exception e) { appendLog(log, "henge app: huge pages: memory was not compacted: " + e); }
        }
        return gives;
    }

    private static final String THP = "/sys/kernel/mm/transparent_hugepage/";

    /** The value a sysfs file of the kernel's shows as set: the word in brackets, or the file's one word. */
    private static String setting(String text) {
        java.util.regex.Matcher m = java.util.regex.Pattern.compile("\\[([a-z+_]+)\\]").matcher(text);
        return m.find() ? m.group(1) : text.trim();
    }

    /**
     * The kernel's huge-page settings while the Mac runs (root), those that differ kept in the preference
     * `thpKnobs` (lines of file=value) for {@link #hugeKnobsBack}:
     * - `enabled` never -> madvise: khugepaged, the kernel thread that gathers small pages into huge ones, runs
     *   only while this is not `never` (as Linux 6.1's source reads; not checked on a tablet); `madvise` gives huge pages
     *   to memory that asks, as the Mac's RAM does, and to nothing else.
     * - `defrag` never -> madvise, defer -> defer+madvise: where memory that asked is first touched and no 2 MB
     *   piece is free, the kernel makes one (moves pages aside) instead of giving small pages at once.
     * - khugepaged: 16384 pages looked at every 2 s (the kernel's default, 4096 every 10 s, takes 43 minutes
     *   to pass over 4 GB once; this takes about 2), and a 2 MB range gathered only where at most 64 of its
     *   512 pages are untouched (default 511: one touched page makes 2 MB, which would grow the Mac's memory).
     * Its pause after a huge page it could not get stays the kernel's (a minute): where the tablet has no
     * memory for them, it does not keep trying.
     */
    private void hugeKnobs(File log, android.content.SharedPreferences p) {
        final String[] files = {"enabled", "defrag", "khugepaged/pages_to_scan", "khugepaged/scan_sleep_millisecs", "khugepaged/max_ptes_none"};
        StringBuilder read = new StringBuilder("cd " + THP + " || exit 0; ");
        for (String f : files) read.append("echo \"").append(f).append("=$(cat ").append(f).append(" 2>/dev/null)\"; ");
        java.util.Map<String, String> now = new java.util.LinkedHashMap<>();
        for (String line : DeviceCheck.sh(true, read + "true").split("\n")) {
            int eq = line.indexOf('=');
            if (eq > 0) now.put(line.substring(0, eq).trim(), setting(line.substring(eq + 1)));
        }
        java.util.Map<String, String> want = new java.util.LinkedHashMap<>();
        String enabled = now.get("enabled"), defrag = now.get("defrag");
        if ("never".equals(enabled)) want.put("enabled", "madvise");
        if ("never".equals(defrag)) want.put("defrag", "madvise");
        else if ("defer".equals(defrag)) want.put("defrag", "defer+madvise");
        long scan = number(now.get("khugepaged/pages_to_scan")), sleep = number(now.get("khugepaged/scan_sleep_millisecs")),
             none = number(now.get("khugepaged/max_ptes_none"));
        if (scan >= 0 && scan < 16384) want.put("khugepaged/pages_to_scan", "16384");
        if (sleep > 2000) want.put("khugepaged/scan_sleep_millisecs", "2000");
        if (none > 64) want.put("khugepaged/max_ptes_none", "64");
        StringBuilder keep = new StringBuilder(), write = new StringBuilder("cd " + THP + " || exit 0; "), said = new StringBuilder();
        for (java.util.Map.Entry<String, String> e : want.entrySet()) {
            String was = now.get(e.getKey());
            if (was == null || !was.matches("[a-z0-9+_]+")) continue; // not a value this could put back
            keep.append(e.getKey()).append('=').append(was).append('\n');
            write.append("echo ").append(e.getValue()).append(" > ").append(e.getKey()).append("; ");
            said.append(said.length() > 0 ? ", " : "").append(e.getKey()).append(' ').append(was).append(" -> ").append(e.getValue());
        }
        if (keep.length() > 0) {
            p.edit().putString("thpKnobs", keep.toString()).commit(); // before the writes: a kill between them still puts them back
            DeviceCheck.sh(true, write + "true");
        }
        appendLog(log, "henge app: huge pages: the kernel's settings while the Mac runs: "
                + (said.length() > 0 ? said : "left as they are") + " (they were: " + now + ")");
    }

    private static long number(String s) {
        try { return s == null ? -1 : Long.parseLong(s.trim()); } catch (NumberFormatException e) { return -1; }
    }

    /** Puts back what {@link #hugeKnobs} changed (when the Mac stops, or at the next start after a kill). */
    private void hugeKnobsBack(File log, android.content.SharedPreferences p) {
        String kept = p.getString("thpKnobs", "");
        if (kept.isEmpty()) return;
        StringBuilder write = new StringBuilder("cd " + THP + " || exit 0; ");
        int n = 0;
        for (String line : kept.split("\n")) {
            int eq = line.indexOf('=');
            if (eq <= 0) continue;
            String f = line.substring(0, eq), v = line.substring(eq + 1);
            if (!f.matches("[a-z_/]+") || !v.matches("[a-z0-9+_]+")) continue;
            write.append("echo ").append(v).append(" > ").append(f).append("; ");
            n++;
        }
        if (n > 0) DeviceCheck.sh(true, write + "true");
        p.edit().remove("thpKnobs").commit();
        appendLog(log, "henge app: huge pages off: " + n + " of the kernel's settings are as they were again");
    }

    /**
     * The tablet's free memory gathered into whole pieces before the engine takes the Mac's RAM (root:
     * /proc/sys/vm/compact_memory), with how much of it lay in pieces of 2 MB or more before and after
     * (/proc/buddyinfo): that figure is the most the Mac's first touches can get as huge pages.
     */
    private void hugeCompact(File log) {
        long before = freeInHugePieces();
        long t0 = android.os.SystemClock.elapsedRealtime();
        DeviceCheck.sh(true, "echo 1 > /proc/sys/vm/compact_memory; true", 30);
        long ms = android.os.SystemClock.elapsedRealtime() - t0, after = freeInHugePieces();
        appendLog(log, "henge app: huge pages: " + (before < 0 ? "?" : String.valueOf(before)) + " MB of the tablet's free memory lay in pieces of 2 MB or more; "
                + (after < 0 ? "?" : String.valueOf(after)) + " MB after compacting it (" + ms + " ms)");
    }

    /** Free memory in pieces of 2 MB or more, in MB, from /proc/buddyinfo (a count per order after each zone's name); -1 unread. */
    private static long freeInHugePieces() {
        String text = DeviceCheck.sh(true, "cat /proc/buddyinfo; true");
        long page = android.system.Os.sysconf(android.system.OsConstants._SC_PAGESIZE), bytes = 0;
        boolean any = false;
        for (String line : text.split("\n")) {
            int zone = line.indexOf("zone");
            if (zone < 0) continue;
            String[] t = line.substring(zone + 4).trim().split("\\s+");
            for (int order = 0; order + 1 < t.length; order++) { // t[0] is the zone's name
                long size = page << order, count = number(t[order + 1]);
                if (count > 0 && size >= (2L << 20)) bytes += count * size;
                any = true;
            }
        }
        return any ? bytes >> 20 : -1;
    }

    /**
     * Settings > Zero-copy (root, a kernel with /dev/udmabuf: android/kernel/README.md). The device is root's
     * and of a kind Android lets no app open, so with the setting on it is made this app's alone to open: a
     * SELinux type of its own that app domains may open and send requests to (live policy, until reboot), and
     * this app's UID as owner with mode 600, so every other app is still refused. Its limits are raised
     * (pieces and MB a dma-buf) so a view of the Mac's scattered pages is few dma-bufs. reims-vgpu then maps
     * views of the Mac's memory as dma-bufs, and a Vulkan driver that imports dma-bufs (Turnip) uses the Mac's
     * pages in place of copies. Off: the device is root's alone again (owner, mode and SELinux type), and
     * reims-vgpu works as without it.
     * reims-vgpu opens the device once a process, so a change takes hold when the app is started afresh.
     */
    private void udmabuf(File log, boolean on) {
        if (!new File("/dev/udmabuf").exists()) {
            if (on) appendLog(log, "henge app: zero-copy: this kernel has no /dev/udmabuf (android/kernel/README.md)");
            return;
        }
        if (!on) {
            DeviceCheck.sh(true, "chown 0:0 /dev/udmabuf; chmod 600 /dev/udmabuf; chcon u:object_r:device:s0 /dev/udmabuf; true");
            return;
        }
        int uid = android.os.Process.myUid();
        String out = DeviceCheck.sh(true, "magiskpolicy --live 'type henge_udmabuf' 'typeattribute henge_udmabuf dev_type' "
                + "'typeattribute henge_udmabuf mlstrustedobject' 'allow henge_udmabuf tmpfs filesystem associate' "
                + "'allow henge_udmabuf device filesystem associate' "
                + "'allow untrusted_app_all henge_udmabuf chr_file { getattr open read write ioctl map }' >/dev/null 2>&1 "
                + "&& chcon u:object_r:henge_udmabuf:s0 /dev/udmabuf || echo 'own SELinux type failed;'; "
                + "chown " + uid + ":" + uid + " /dev/udmabuf; chmod 600 /dev/udmabuf; "
                + "echo 65536 > /sys/module/udmabuf/parameters/list_limit; echo 256 > /sys/module/udmabuf/parameters/size_limit_mb; "
                + "ls -lZ /dev/udmabuf; echo limits $(cat /sys/module/udmabuf/parameters/list_limit) pieces, "
                + "$(cat /sys/module/udmabuf/parameters/size_limit_mb) MB; true").trim().replace('\n', ' ');
        // What it is set to, for reims-vgpu, which may not read it there (android/gpu/reims/reims_dma_buf_kept.py).
        java.util.regex.Matcher set = java.util.regex.Pattern.compile("limits ([0-9]+) pieces, ([0-9]+) MB").matcher(out);
        try { if (set.find()) android.system.Os.setenv("HENGE_UDMABUF_LIMITS", set.group(1) + "," + set.group(2), true); } catch (Exception ignored) { }
        String opens;
        try {
            java.io.FileDescriptor fd = android.system.Os.open("/dev/udmabuf", android.system.OsConstants.O_RDWR, 0);
            android.system.Os.close(fd);
            opens = "this app opens it";
        } catch (Exception e) {
            opens = "this app CANNOT open it (" + e.getMessage() + "): reims-vgpu will work as without it";
        }
        appendLog(log, "henge app: zero-copy: " + (out.isEmpty() ? "no root" : out) + "; " + opens);
    }

    private static int le32(byte[] b, int at) {
        return (b[at] & 0xff) | (b[at + 1] & 0xff) << 8 | (b[at + 2] & 0xff) << 16 | (b[at + 3] & 0xff) << 24;
    }

    /**
     * The Mac's sound. The engine has none of Android's audio libraries: it serves the guest's PCM on
     * 127.0.0.1:5901 (android/audio_android.c: messages of 'H','S',type,0,length; type 1 the format,
     * type 2 PCM), and this plays it. In the service, so the Mac is heard with its screen closed too.
     */
    private void playSound(File log) {
        byte[] head = new byte[8], body = new byte[1 << 16];
        java.nio.ByteBuffer out = java.nio.ByteBuffer.allocateDirect(1 << 16).order(java.nio.ByteOrder.nativeOrder());
        boolean said = false;
        while (busy()) {
            android.media.AudioTrack track = null;
            // 0.3.112: the track starts once a tenth of a second is in it (not at its first bytes), and every 30 s
            // the gaps (the Mac's sound came late: the track ran dry) and the drops (the track was full) are said.
            int frame = 4, rate = 48000, prefill = 0, lastUnder = 0;
            long written = 0, dropped = 0, gotBytes = 0, nextReport = System.currentTimeMillis() + 30000, lastData = 0;
            boolean started = false;
            try (java.net.Socket s = new java.net.Socket()) {
                s.connect(new java.net.InetSocketAddress("127.0.0.1", 5901), 1000);
                s.setTcpNoDelay(true);
                java.io.DataInputStream in = new java.io.DataInputStream(s.getInputStream());
                int format = 0;
                while (true) {
                    in.readFully(head);
                    int len = le32(head, 4);
                    if (head[0] != 'H' || head[1] != 'S' || len < 0 || len > body.length) throw new java.io.IOException("not the engine's sound");
                    in.readFully(body, 0, len);
                    if (head[2] == 1 && len >= 12) {
                        int channels = le32(body, 0);
                        rate = le32(body, 8);
                        format = le32(body, 4);
                        frame = channels * (format == 5 ? 2 : 4);
                        prefill = rate / 10 * frame;
                        written = 0;
                        started = false;
                        lastUnder = 0;
                        if (track != null) { track.release(); track = null; }
                        try {
                            track = soundTrack(channels, format, rate);
                            if (!said) appendLog(log, "henge app: sound: playing " + channels + " channels at " + rate + " Hz");
                        } catch (Exception e) {
                            if (!said) appendLog(log, "henge app: sound: Android refused " + channels + " channels, format " + format + ", " + rate + " Hz: " + e);
                            track = null;
                        }
                        said = true;
                    } else if (head[2] == 2 && track != null) {
                        // After a silence (macOS sends nothing while nothing plays) the track is filled again before
                        // it plays, and the dry spell is no gap.
                        long arrived = System.currentTimeMillis();
                        if (started && arrived - lastData > 500) {
                            track.pause();
                            track.flush();
                            started = false;
                            written = 0;
                        }
                        lastData = arrived;
                        out.clear();
                        if (format == 17) { // 32-bit integers: as floats, which every Android plays
                            for (int i = 0; i + 4 <= len; i += 4) out.putFloat(le32(body, i) / 2147483648f);
                        } else {
                            out.put(body, 0, len);
                        }
                        out.flip();
                        // Never waits: what the track has no room for is dropped, so the sound stays on time
                        // (the Mac's clock and the tablet's drift apart by a little, for ever).
                        int want = out.remaining();
                        int put = track.write(out, want, android.media.AudioTrack.WRITE_NON_BLOCKING);
                        gotBytes += want;
                        if (put > 0) written += put;
                        if (put >= 0 && put < want) dropped += want - put;
                        if (!started && written >= prefill) {
                            lastUnder = track.getUnderrunCount();
                            track.play();
                            started = true;
                        }
                        long now = System.currentTimeMillis();
                        if (now >= nextReport) {
                            int under = started ? track.getUnderrunCount() : 0;
                            int gaps = under - lastUnder;
                            lastUnder = under;
                            if (gaps > 0 || dropped > 0)
                                appendLog(log, "henge app: sound: last 30 s: " + gaps + " gap(s) (the Mac's sound came late), "
                                        + (dropped * 1000L / Math.max(1, (long) rate * frame)) + " ms dropped (the track was full) of "
                                        + (gotBytes * 1000L / Math.max(1, (long) rate * frame)) + " ms received");
                            dropped = 0;
                            gotBytes = 0;
                            nextReport = now + 30000;
                        }
                    }
                }
            } catch (Exception e) {
                // no engine yet, or it left: again in a moment, while there is one
            } finally {
                if (track != null) { try { track.release(); } catch (Exception ignored) { } }
            }
            try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
        }
    }

    /** format: virtio-snd's number (5: 16-bit, 17: 32-bit, 19: float). */
    private static android.media.AudioTrack soundTrack(int channels, int format, int rate) {
        int encoding = format == 5 ? android.media.AudioFormat.ENCODING_PCM_16BIT : android.media.AudioFormat.ENCODING_PCM_FLOAT;
        android.media.AudioFormat.Builder f = new android.media.AudioFormat.Builder().setEncoding(encoding).setSampleRate(rate);
        if (channels == 1) f.setChannelMask(android.media.AudioFormat.CHANNEL_OUT_MONO);
        else if (channels == 2) f.setChannelMask(android.media.AudioFormat.CHANNEL_OUT_STEREO);
        else f.setChannelIndexMask((1 << channels) - 1);
        int frame = channels * (format == 5 ? 2 : 4);
        int least = android.media.AudioTrack.getMinBufferSize(rate,
                channels == 1 ? android.media.AudioFormat.CHANNEL_OUT_MONO : android.media.AudioFormat.CHANNEL_OUT_STEREO, encoding);
        // 0.3.112: a quarter of a second (0.3.111: a tenth, so the Mac's sound arriving 0.1 s late was a gap; the
        // track starts once a tenth is in it, so the sound runs about that far behind), or what the device needs.
        int size = Math.max(least > 0 ? least : 0, rate / 4 * frame);
        return new android.media.AudioTrack.Builder()
                .setAudioAttributes(new android.media.AudioAttributes.Builder()
                        .setUsage(android.media.AudioAttributes.USAGE_MEDIA)
                        .setContentType(android.media.AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setAudioFormat(f.build())
                .setBufferSizeInBytes(size)
                .setTransferMode(android.media.AudioTrack.MODE_STREAM)
                .build();
    }

    static int buildNumber(Context c) {
        try { return (int) c.getPackageManager().getPackageInfo(c.getPackageName(), 0).getLongVersionCode(); }
        catch (Exception e) { return 0; }
    }

    static volatile String engineMode = "jit";
    private boolean soundDeviceOff;
    static boolean gunyah() { return "gunyah".equals(engineMode); }

    /**
     * How the engine gives its VM to Gunyah (host/gunyah.c), from what the Gunyah test found: the first region lent
     * if only a lent VM started, and the way of naming memory whose memory the guest could write. Nothing found:
     * the engine's own choices.
     */
    private String gunyahFound() {
        String layout = GunyahTest.layout(this), ram = GunyahTest.ram(this);
        StringBuilder b = new StringBuilder();
        if (layout != null && layout.contains("--lend")) b.append(" HV_GUNYAH_LEND_BOOT=1");
        if (ram != null && ram.contains("resmem")) b.append(" HV_GUNYAH_RAM=resmem");
        else if (ram != null && ram.contains("plain")) b.append(" HV_GUNYAH_RAM=plain");
        // 0.3.113: Settings > Mac's clock. Exact: the kernel is told the counter's own rate (19.2 MHz), as up to 0.3.112.
        // 0.3.116: Exact is the default again (Whole MHz made the Mac's sound clock reset once a second).
        // 0.3.119: 24 MHz: the counter scaled for the Mac, as every Apple Silicon Mac's is (host/gunyah.c).
        String clock = getSharedPreferences("henge", MODE_PRIVATE).getString("gunyahClock116", "exact");
        b.append("whole".equals(clock) ? " HV_GUNYAH_TIMEBASE=whole" : "24".equals(clock) ? " HV_GUNYAH_TIMEBASE=24" : " HV_GUNYAH_TIMEBASE=exact");
        return b.toString();
    }
    static String sq(String s) { return "'" + s.replace("'", "'\\''") + "'"; }

    /** Settings > Instant resume (off unless asked). */
    /** The last run booted through Ambrosia (Settings > Boot firmware). */
    static volatile boolean ambrosiaRun;

    /** Ambrosia's image (and its verbose-boot configuration bundle) as the build put them: assets/ambrosia/. */
    static boolean ambrosiaBundled(Context c) {
        try (java.io.InputStream in = c.getAssets().open("ambrosia/ambrosia.bin")) { return true; }
        catch (java.io.IOException e) { return false; }
    }

    /** 0.3.138, Settings > GPU device: Today's runtime, and it can be used: Ambrosia, Graphics: reims, the library in the build. */
    static boolean rgfxChosen(Context c) {
        android.content.SharedPreferences p = c.getSharedPreferences("henge", MODE_PRIVATE);
        return ambrosiaChosen(c) && "reims".equals(p.getString("gpu", "")) && "rgfx".equals(p.getString("gpuDevice", "apple"))
                && GpuView.rgfxBundled(c);
    }

    /** Settings > Boot firmware: Ambrosia, and it can be used: in this build (JIT, or Gunyah from 0.3.133). */
    static boolean ambrosiaChosen(Context c) {
        return "ambrosia".equals(c.getSharedPreferences("henge", MODE_PRIVATE).getString("bootFirmware", "apple"))
                && ambrosiaBundled(c);
    }

    /** Copies Ambrosia's files out of the APK into files/ambrosia (the engine reads them by path): {image, bundle or null}. */
    private static File[] ambrosiaFiles(Context c, File log) {
        File dir = new File(c.getFilesDir(), "ambrosia");
        dir.mkdirs();
        File[] out = new File[2];
        // 0.3.138, Settings > GPU device: Today's runtime: the bundle with today's reims-vgpu's module (android/ambrosia).
        boolean rgfx = rgfxChosen(c);
        String[] names = {"ambrosia.bin", rgfx ? "rgfx.cpio" : "verbose.cpio"};
        for (int i = 0; i < 2; i++) {
            if (i == 1 && rgfx) {
                try (java.io.InputStream in = c.getAssets().open("ambrosia/rgfx.cpio")) { }
                catch (java.io.IOException e) {
                    names[1] = "verbose.cpio";
                    appendLog(log, "henge app: this build has no Ambrosia module for today's runtime (its CI step failed): "
                            + "Ambrosia draws nothing on the new GPU");
                }
            }
            File f = new File(dir, names[i]);
            try (java.io.InputStream in = c.getAssets().open("ambrosia/" + names[i]);
                 java.io.OutputStream o = new java.io.FileOutputStream(f)) {
                byte[] b = new byte[1 << 16];
                for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n);
                out[i] = f;
            } catch (java.io.IOException e) {
                f.delete();
                if (i == 0) { appendLog(log, "henge app: Boot firmware: Ambrosia is not in this build (" + e + "): the usual boot ROM"); return null; }
            }
        }
        return out;
    }

    static boolean instantResume(Context c) {
        return "on".equals(c.getSharedPreferences("henge", MODE_PRIVATE).getString("instantResume", "off"));
    }

    /** Where a saved Mac waits for the next start: beside its disk (it is only good with that disk as it is). */
    static File resumeFile(Context c) { return new File(macDir(c), "instant-resume.henge"); }

    /** SIGTERM: the engine stops the Mac at the next block and flushes its disks. With Instant resume, SIGUSR1:
     *  it is paused and saved first (a few seconds for the RAM), then stops.
     *  0.3.112: Shut Down first asks macOS (SIGUSR2: the engine presses the Mac's power button and confirms its
     *  question), so the next start shows no "your computer was shut down because of a problem" (0.3.111's black box
     *  after a Stop). A second tap (Force Stop), or 90 s without the Mac going down, ends it as before. */
    public static void stop(Context c) {
        try {
            int pid = Integer.parseInt(new String(Files.readAllBytes(new File(c.getFilesDir(), "engine.pid").toPath())).trim());
            if (ipadosInstalling() || ipadosBuildingData()) { Process p = process; if (p != null) p.destroy(); return; } // resumes next time
            if ("ipados".equals(machine)) { signal(c, pid, 15); return; } // the engine ends the VM (android/runner.c)
            boolean save = !gunyah() && instantResume(c) && !ambrosiaRun && "running".equals(state);
            boolean ask = !save && "running".equals(state) && shutdownAsked == 0 && knowsShutDown(c);
            signal(c, pid, save ? 10 : ask ? 12 : 15);
            if (ask) askedShutDown(c, pid, "Shut Down: macOS asked to shut down (its power button); Force Stop ends it at once");
        } catch (Exception e) {
            Process p = process;
            if (p != null) p.destroy();
        }
    }

    /** 0.3.112: when macOS was asked to shut down (0 if not): Shut Down then reads Force Stop. */
    static volatile long shutdownAsked;
    static boolean shuttingDown() { return shutdownAsked > 0 && busy(); }

    /** Whether the running engine takes SIGUSR2 as "ask macOS to shut down": one of this build (an engine of an
     *  earlier build, taken back after an update, would die of it at once, its disks unflushed). */
    private static boolean knowsShutDown(Context c) {
        return adoptedPid == 0 || adoptedCmdline.contains(c.getApplicationInfo().nativeLibraryDir + "/");
    }

    /** The engine signalled (root's through su, the app's own directly). */
    private static void signal(Context c, int pid, int sig) throws Exception {
        if (gunyah() || adoptedPid > 0 || new File(c.getFilesDir(), "engine.root").exists()) // a root process: only root may signal it
            new ProcessBuilder("su", "-c", "kill -" + sig + " " + pid).start();
        else android.os.Process.sendSignal(pid, sig);
    }

    /** macOS was asked to shut down: said, and the engine ended if the Mac is still up 90 s later. */
    private static void askedShutDown(Context c, int pid, String why) {
        long at = System.currentTimeMillis();
        shutdownAsked = at;
        appendLog(logFile(c), "henge app: " + why);
        new Thread(() -> {
            for (int i = 0; i < 90 && busy() && shutdownAsked == at; i++) {
                try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
            }
            if (!busy() || shutdownAsked != at) return;
            appendLog(logFile(c), "henge app: macOS did not shut down within 90 s (an app asking to save? the question "
                    + "cancelled?): the Mac is ended");
            try { signal(c, pid, 15); } catch (Exception ignored) { }
        }, "shutdown-wait").start();
    }

    static String signalName(int sig) {
        switch (sig) {
            case 4: return "SIGILL"; case 6: return "SIGABRT"; case 7: return "SIGBUS"; case 9: return "SIGKILL";
            case 11: return "SIGSEGV"; case 15: return "SIGTERM"; case 31: return "SIGSYS";
            default: return "signal " + sig;
        }
    }

    static void appendLog(File log, String line) {
        try (FileOutputStream o = new FileOutputStream(log, true)) {
            o.write((line + "\n").getBytes(StandardCharsets.UTF_8));
        } catch (Exception ignored) { }
    }

    private Notification notification(String text) {
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.createNotificationChannel(new NotificationChannel(CHANNEL, "Virtual Mac", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class),
                PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this, CHANNEL)
                .setContentTitle("Henge")
                .setContentText(text)
                .setSmallIcon(android.R.drawable.ic_media_play)
                .setContentIntent(open)
                .setOngoing(true)
                .build();
    }
}
