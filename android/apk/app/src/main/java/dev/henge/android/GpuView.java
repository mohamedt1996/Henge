package dev.henge.android;

import android.content.Context;
import android.view.SurfaceHolder;
import android.view.SurfaceView;

import java.io.File;

/**
 * The Mac's screen drawn by the app's own Vulkan renderer (libhengegpu.so, android/gpu/replay), which
 * takes macOS's GPU commands from the engine through gpu.link (Graphics: Vulkan). Touch and keys still
 * go over VNC, through the RfbView laid over this one.
 */
public class GpuView extends SurfaceView implements SurfaceHolder.Callback {
    static boolean loaded;
    static {
        try { System.loadLibrary("hengegpu"); loaded = true; } catch (Throwable t) { loaded = false; }
    }

    private long handle;

    GpuView(Context c) {
        super(c);
        getHolder().addCallback(this);
    }

    /** Where macOS's shaders are kept once translated: Android/data/dev.henge.android/files/spirv. */
    static File cacheDir(Context c) {
        File ext = c.getExternalFilesDir(null);
        return new File(ext != null ? ext : c.getFilesDir(), "spirv");
    }

    void start() {
        if (!loaded || handle != 0) return;
        Context c = getContext();
        String link = new File(VmService.macDir(c), "gpu.link").getPath();
        String tool = c.getApplicationInfo().nativeLibraryDir + "/libair2spv.so";
        handle = nativeStart(link, tool, cacheDir(c).getPath());
        if (getHolder().getSurface() != null && getHolder().getSurface().isValid()) nativeSurface(handle, getHolder().getSurface());
    }

    void stop() {
        if (handle == 0) return;
        nativeStop(handle);
        handle = 0;
    }

    @Override public void surfaceCreated(SurfaceHolder h) { if (handle != 0) nativeSurface(handle, h.getSurface()); }
    @Override public void surfaceChanged(SurfaceHolder h, int format, int w, int hh) { if (handle != 0) nativeSurface(handle, h.getSurface()); }
    @Override public void surfaceDestroyed(SurfaceHolder h) { if (handle != 0) nativeSurface(handle, null); }

    static native long nativeStart(String linkPath, String air2spvPath, String cacheDir);
    static native void nativeSurface(long handle, Object surface);
    static native void nativeStop(long handle);
    /**
     * Graphics: reims: the paravirtual GPU device itself (reims-vgpu), for the VM VmService runs. homeDir is a
     * folder of the app's that becomes the process's HOME: metal2vulkan keeps its translated shaders in
     * $HOME/.cache and refuses to make a device without one (an app process has no HOME of its own).
     */
    static native boolean nativeReimsStart(String reimsPath, String logPath, String homeDir, String vulkanLib);
    /** Turnip, Mesa's open Adreno Vulkan driver, where this build bundles it (the CI's download step). */
    static java.io.File turnip(Context c) {
        java.io.File f = new java.io.File(c.getApplicationInfo().nativeLibraryDir, "libvulkan_freedreno.so");
        return f.exists() ? f : null;
    }
    /**
     * Henge's own build of Turnip (android/gpu/turnip): the stock one's source, with its import of a dma-buf
     * on KGSL made I/O-coherent, so it may use the Mac's memory in place (Settings > Zero-copy). Null where the
     * build has none (its CI step failed): the stock driver then, on copies.
     */
    static java.io.File turnipHenge(Context c) {
        java.io.File f = new java.io.File(c.getApplicationInfo().nativeLibraryDir, "libvulkan_freedreno_henge.so");
        return f.exists() ? f : null;
    }
    /**
     * The driver test of the new GPU runtime (android/gpu/newrt): runs libhenge_m2v_probe.so against one Vulkan
     * driver (driverPath null: the system's; else one of the app's Turnips) and answers its report.
     */
    static native String nativeNewRuntimeProbe(String probePath, String driverPath);
    static native void nativeReimsStop();
    /**
     * Graphics: today's runtime (0.3.138): today's reims-vgpu (libhenge_rgfx.so, android/gpu/rgfx) as a PCI GPU
     * for the VM VmService runs, over the same link file as Graphics: reims. False where the build has no
     * libhenge_rgfx.so or the link never came up; the log says which.
     */
    static native boolean nativeRgfxStart(String linkPath, String logPath, String homeDir);
    static native void nativeRgfxStop();
    static boolean rgfxBundled(Context c) {
        return new java.io.File(c.getApplicationInfo().nativeLibraryDir, "libhenge_rgfx.so").exists();
    }
    /** Settings > Mouse: Android's pointer: the Mac's pointer left out of the frames (Android draws it). */
    static native void nativeReimsNativePointer(boolean on);
    /** The Mac's screen size as the guest set it (two ints, 0s before it has). */
    static native void nativeReimsMode(int[] wh);
    /** The Mac's pointer glyph when it changed since knownSeq (premultiplied RGBA), else null; meta gets
     *  {seq, width, height, hot x, hot y, shown}. */
    static native byte[] nativeReimsCursor(int knownSeq, int[] meta);
}
