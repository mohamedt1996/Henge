package dev.henge.android;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;

/**
 * While a machine runs: a question to the app's UI thread every second. One that is not answered for 3 seconds is written to
 * the log with where that thread stands, and again when it answers: Android's "Henge isn't responding" says neither.
 */
final class StallWatch {
    private static volatile long asked, answered;
    private static Thread thread;

    static synchronized void start(Context c) {
        if (thread != null && thread.isAlive()) return;
        java.io.File log = VmService.logFile(c.getApplicationContext());
        thread = new Thread(() -> run(log), "stall-watch");
        thread.setDaemon(true);
        thread.start();
    }

    private static void run(java.io.File log) {
        Handler ui = new Handler(Looper.getMainLooper());
        for (int idle = 0; idle < 30; idle = VmService.busy() ? 0 : idle + 1) {
            long now = SystemClock.uptimeMillis();
            asked = now;
            ui.post(() -> answered = now);
            long said = 0;
            do {
                try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
                long waited = SystemClock.uptimeMillis() - now;
                if (answered < now && waited >= 3000 && (said == 0 || waited >= 4 * said)) {
                    said = waited;
                    StringBuilder b = new StringBuilder("henge app: the app's screen has not answered for " + waited / 1000 + " s; it is at");
                    StackTraceElement[] at = Looper.getMainLooper().getThread().getStackTrace();
                    for (int i = 0; i < at.length && i < 14; i++) b.append(i == 0 ? " " : " < ").append(at[i].getClassName()
                            .replace("dev.henge.android.", "")).append('.').append(at[i].getMethodName()).append(':').append(at[i].getLineNumber());
                    VmService.appendLog(log, b.toString());
                }
            } while (answered < now);
            if (said > 0) VmService.appendLog(log, "henge app: the app's screen answers again, after "
                    + (SystemClock.uptimeMillis() - now) / 1000 + " s");
        }
    }
}
