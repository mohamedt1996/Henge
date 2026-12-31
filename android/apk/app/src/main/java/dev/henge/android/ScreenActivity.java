package dev.henge.android;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;

/** The Mac's screen: an RFB client of the engine's VNC server on 127.0.0.1:5900, with touch and keyboard. */
public class ScreenActivity extends Activity {
    private RfbView view;
    private EditText keys;
    private GpuView gpu; /* Graphics: Vulkan: the app draws the screen; VNC only carries input */
    private static final String FILLER = " ";

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        // iPadOS: its own screen device (host/droidvm.c), a portrait panel whose fingers are the tablet's own.
        boolean pad = VmService.ipadosRunning();
        if (pad) setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT);
        String gpuMode = getSharedPreferences("henge", MODE_PRIVATE).getString("gpu", "on");
        boolean vulkan = GpuView.loaded && (pad ? VmService.ipadosGpu3d(this) : "vulkan".equals(gpuMode) || "reims".equals(gpuMode));
        // Settings > Screen scaling: the native screen reads this each time it makes a swapchain's screen
        // (android/gpu/replay/screen_vk.c): "0" keeps the window-sized swapchain and the GPU's scaling blit.
        // "sharp" is the blit too, repeating each pixel where the scale is a whole number (HENGE_SCREEN_SHARP).
        try {
            String scale = getSharedPreferences("henge", MODE_PRIVATE).getString("screenScale", "compositor");
            android.system.Os.setenv("HENGE_SCREEN_DIRECT", "blit".equals(scale) || "sharp".equals(scale) ? "0" : "1", true);
            android.system.Os.setenv("HENGE_SCREEN_SHARP", "sharp".equals(scale) ? "1" : "0", true);
        } catch (Exception ignored) { }
        if (vulkan) {
            gpu = new GpuView(this);
            root.addView(gpu);
            gpu.start();
        }
        view = new RfbView(this);
        view.overlay = vulkan;
        view.macPointer = vulkan && !pad && "reims".equals(gpuMode);
        view.trackpad = "trackpad".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("touch", "direct"));
        view.magic = "magic".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("touch", "direct"));
        // Settings > Mouse: Android's pointer (the default): a mouse moves Android's own pointer, drawn by the
        // display at its own rate with the Mac's glyph, and the Mac's goes exactly there (the engine's USB
        // absolute pointer, HV_USB_TABLET). Captured: the mouse's raw movement drives the Mac's pointer.
        view.nativePointer = view.macPointer
                && !"capture".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("mouse", "android"));
        if (view.macPointer) {
            // Settings > The Mac's own pointer: Shown too: the Mac's stays in the frames beside Android's.
            boolean hideMacs = view.nativePointer
                    && !"on".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("macPointerShow", "off"));
            try { GpuView.nativeReimsNativePointer(hideMacs); } catch (Throwable ignored) { }
        }
        if (vulkan) view.setPointerIcon(android.view.PointerIcon.getSystemIcon(this,
                view.nativePointer ? android.view.PointerIcon.TYPE_ARROW : android.view.PointerIcon.TYPE_NULL));
        root.addView(view);

        // A hidden field takes the soft keyboard's text; its characters go to the Mac as keys.
        keys = new EditText(this);
        keys.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS
                | InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD);
        keys.setAlpha(0f);
        // No full-screen "extract" editor in landscape: it would cover the Mac.
        keys.setImeOptions(android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI
                | android.view.inputmethod.EditorInfo.IME_FLAG_NO_FULLSCREEN
                | android.view.inputmethod.EditorInfo.IME_ACTION_NONE);
        // The field always holds at least one character (a space), so Backspace always has something to
        // delete and the keyboard keeps reporting it: an empty field swallows it on many keyboards.
        keys.setText(FILLER);
        keys.setSelection(FILLER.length());
        keys.addTextChangedListener(new TextWatcher() {
            private String removed = "";
            @Override public void beforeTextChanged(CharSequence s, int start, int count, int after) {
                removed = s.subSequence(start, start + count).toString();
            }
            @Override public void onTextChanged(CharSequence s, int start, int before, int count) {
                // A keyboard that composes replaces the whole word at each letter: only what differs is typed.
                String added = s.subSequence(start, start + count).toString();
                int same = 0;
                while (same < removed.length() && same < added.length() && removed.charAt(same) == added.charAt(same)) same++;
                for (int i = same; i < removed.length(); i++) view.tapKey(0xff08, false); // deletions: Backspace
                for (int i = same; i < added.length(); i++) view.typeChar(added.charAt(i));
            }
            @Override public void afterTextChanged(Editable e) {
                if (e.length() == 0 || e.length() > 64) {
                    keys.removeTextChangedListener(this);
                    keys.setText(FILLER);
                    keys.setSelection(FILLER.length());
                    keys.addTextChangedListener(this);
                }
            }
        });
        keys.setOnKeyListener((v, code, ev) -> {
            if (code != KeyEvent.KEYCODE_ENTER) return false; // Backspace goes through the field's text
            if (ev.getAction() == KeyEvent.ACTION_DOWN) view.tapKey(0xff0d, false);
            return true;
        });
        keys.setOnEditorActionListener((v, action, ev) -> {
            if (ev == null) view.tapKey(0xff0d, false); // the keyboard's own Return; a key event came through above
            return true;
        });
        root.addView(keys, new FrameLayout.LayoutParams(1, 1));

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setBackgroundColor(0x80000000);
        bar.addView(barButton("⌨", v -> toggleKeyboard()));
        bar.addView(barButton("esc", v -> view.tapKey(0xff1b, false)));
        bar.addView(barButton("tab", v -> view.tapKey(0xff09, false)));
        bar.addView(barButton("⌘", v -> view.toggleModifier(0xffe7)));
        bar.addView(barButton("⌥", v -> view.toggleModifier(0xffe9)));
        bar.addView(barButton("⌃", v -> view.toggleModifier(0xffe3)));
        bar.addView(barButton("←", v -> view.tapKey(0xff51, false)));
        bar.addView(barButton("↑", v -> view.tapKey(0xff52, false)));
        bar.addView(barButton("↓", v -> view.tapKey(0xff54, false)));
        bar.addView(barButton("→", v -> view.tapKey(0xff53, false)));
        if (!pad && "on".equals(getSharedPreferences("henge", MODE_PRIVATE).getString("balloon", "off")))
            bar.addView(barButton("🎈", v -> balloonMenu()));
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(FrameLayout.LayoutParams.WRAP_CONTENT,
                FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.END);
        root.addView(bar, lp);
        setContentView(root);
    }

    /* Settings > Give memory back: how much of its RAM macOS hands back to the tablet (VNC message 254). */
    private int balloonMb;

    private void balloonMenu() {
        final int[] mb = {0, 512, 1024, 1536};
        String[] labels = {"Nothing (all of it to the Mac)", "512 MB", "1 GB", "1.5 GB"};
        int at = 0;
        for (int i = 0; i < mb.length; i++) if (mb[i] == balloonMb) at = i;
        new android.app.AlertDialog.Builder(this)
                .setTitle("Give memory back to the tablet")
                .setSingleChoiceItems(labels, at, (d, which) -> {
                    balloonMb = mb[which];
                    int n = balloonMb;
                    view.sendAsync(new byte[]{(byte) 254, (byte) (n >> 24), (byte) (n >> 16), (byte) (n >> 8), (byte) n});
                    d.dismiss();
                })
                .show();
    }

    private Button barButton(String t, View.OnClickListener l) {
        Button b = new Button(this, null, android.R.attr.borderlessButtonStyle);
        b.setText(t);
        b.setAllCaps(false);
        b.setTextColor(Color.WHITE);
        b.setMinWidth(0);
        b.setMinimumWidth(0);
        b.setOnClickListener(l);
        return b;
    }

    private void toggleKeyboard() {
        keys.requestFocus();
        InputMethodManager im = getSystemService(InputMethodManager.class);
        im.toggleSoftInput(InputMethodManager.SHOW_FORCED, 0);
    }

    @Override protected void onResume() { super.onResume(); immersive(); view.connect(); }

    /** The Mac's screen takes the whole display: the navigation bar too (a swipe from the edge shows it for a
     *  moment), so Mac screen: Half is exactly half the window and Screen scaling: Sharp doubles each pixel. */
    private void immersive() {
        try {
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                getWindow().setDecorFitsSystemWindows(false);
                android.view.WindowInsetsController c = getWindow().getInsetsController();
                if (c != null) {
                    c.hide(android.view.WindowInsets.Type.systemBars());
                    c.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                }
            } else {
                getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
            }
            android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        } catch (Throwable ignored) { }
    }

    @Override public void onWindowFocusChanged(boolean has) {
        super.onWindowFocusChanged(has);
        if (has) immersive();
    }
    @Override protected void onPause() { super.onPause(); view.disconnect(); }
    @Override protected void onDestroy() { if (gpu != null) gpu.stop(); super.onDestroy(); }

    /** Hardware keyboards: keys go straight through as keysyms; the soft keyboard goes through the text field. */
    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        boolean hardware = e.getDevice() != null && !e.getDevice().isVirtual();
        if (!hardware || e.getKeyCode() == KeyEvent.KEYCODE_BACK) return super.dispatchKeyEvent(e);
        int sym = RfbView.keysym(e);
        if (sym == 0) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_DOWN || e.getAction() == KeyEvent.ACTION_UP)
            view.key(sym, e.getAction() == KeyEvent.ACTION_DOWN);
        return true;
    }

    /** Raw-encoding RFB client. Touch is direct: tap clicks, drag moves, long press drags, two fingers scroll. */
    static class RfbView extends View {
        private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);
        private volatile Bitmap frame;
        private final Object sending = new Object(); // the socket's, not the view's: the UI thread never waits for either
        private int fbW, fbH;
        private Socket sock;
        private OutputStream out;
        private Thread reader;
        private String message = "Connecting to the Mac…";
        private int modifiers; // bit per sticky modifier
        private final int[] modSyms = {0xffe7, 0xffe9, 0xffe3};
        private float downX, downY, lastY;
        private long downAt;
        private boolean dragging, moved, scrolling;
        private int buttons;
        /* Over a GpuView: the frame is the GPU's; this view only places the pointer and says why there is none. */
        boolean overlay;
        /* The screen under this view draws the Mac's own pointer (Graphics: reims): a mouse may be captured. */
        boolean macPointer;
        boolean nativePointer; // Settings > Mouse: Android's pointer
        /* Settings, Touch: Trackpad. The screen is a laptop's trackpad: a finger moves the Mac's pointer from
           where it is, a tap clicks where it is. Nothing is steered to a place, so nothing depends on reading
           the Mac's cursor back. */
        boolean trackpad;
        private float lastX, lastTouchY;
        /* Settings, Touch: Magic Trackpad. The screen is the Mac's own Magic Trackpad 2 (devices/xhci.c, messages 252
           and 253): every finger goes to macOS as it is, so its own gestures work (two-finger scroll with inertia,
           pinch, swipes between spaces, Mission Control). A quick tap clicks, a quick two-finger tap right-clicks,
           a finger held still presses the button so moving it drags, as on the iPhone (ios/Henge/Trackpad.swift). */
        boolean magic;
        private static final int TP_W = 8134, TP_H = 5206; // the pad's sensor, its own units (HV_TP_SENSOR_*)
        private final int[] tpId = new int[16];             // Android pointer id -> the report's touch id (0: none)
        private int tpMost;
        private float tpTravel;
        private long tpStarted;
        private boolean tpHolding;
        /* iPadOS runs: every finger goes to its touch screen as it is, a place 0..32767 across and down the picture. */
        private static boolean pad() { return VmService.ipadosRunning(); }

        /* The window's size, landscape, for Mac screen: Half at the next start (VmService.halfScreen). */
        @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
            super.onSizeChanged(w, h, ow, oh);
            int big = Math.max(w, h), small = Math.min(w, h);
            if (big >= 1280 && small >= 960)
                getContext().getSharedPreferences("henge", Context.MODE_PRIVATE).edit()
                        .putInt("screenWinW", big).putInt("screenWinH", small).apply();
        }

        RfbView(Context c) {
            super(c);
            setFocusable(true);
        }

        void connect() {
            synchronized (outbox) { outbox.clear(); }
            reader = new Thread(this::loop, "rfb");
            reader.start();
            writer = new Thread(this::writeLoop, "rfb-input");
            writer.start();
        }

        void disconnect() {
            try { if (sock != null) sock.close(); } catch (IOException ignored) { }
            if (reader != null) reader.interrupt();
            if (writer != null) writer.interrupt();
        }

        private void loop() {
            while (!Thread.currentThread().isInterrupted()) {
                try {
                    session();
                } catch (Exception e) {
                    message = pad() ? "Waiting for iPadOS's screen…" : VmService.busy() ? "Waiting for the Mac's screen…" : "The Mac isn't running.";
                    postInvalidate();
                }
                try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
            }
        }

        private void session() throws IOException {
            Socket s = new Socket();
            s.connect(new InetSocketAddress("127.0.0.1", 5900), 2000);
            s.setTcpNoDelay(true);
            sock = s;
            DataInputStream in = new DataInputStream(s.getInputStream());
            out = s.getOutputStream();
            byte[] ver = new byte[12];
            in.readFully(ver);
            send("RFB 003.008\n".getBytes("US-ASCII"));
            int n = in.readUnsignedByte();
            in.skipBytes(n);
            send(new byte[]{1});                       // security: None
            if (in.readInt() != 0) throw new IOException("refused");
            send(new byte[]{1});                       // shared
            fbW = in.readUnsignedShort();
            fbH = in.readUnsignedShort();
            in.skipBytes(16);                          // pixel format: we keep the server's (BGRA)
            in.skipBytes(in.readInt());                // name
            send(new byte[]{2, 0, 0, 2, 0, 0, 0, 0, (byte) 0xff, (byte) 0xff, (byte) 0xff, 0x21}); // raw, DesktopSize
            message = null;
            request(false);
            int[] row = new int[0];
            byte[] bytes = new byte[0];
            while (true) {
                int type = in.readUnsignedByte();
                if (type == 0) {
                    in.readUnsignedByte();
                    int rects = in.readUnsignedShort();
                    for (int r = 0; r < rects; r++) {
                        int x = in.readUnsignedShort(), y = in.readUnsignedShort();
                        int w = in.readUnsignedShort(), h = in.readUnsignedShort(), enc = in.readInt();
                        if (enc == -223) { fbW = w; fbH = h; continue; }
                        if (enc != 0) throw new IOException("encoding " + enc);
                        if (row.length < w) { row = new int[w]; bytes = new byte[w * 4]; }
                        // An iPad drawing in 3D shows what the firmware and the start put on its plain screen until its
                        // GPU's first frame: 0.3.146 was black all that while.
                        boolean hidden = overlay && !starting();
                        if (!hidden) allocate(fbW, fbH);
                        Bitmap to = hidden ? null : frame;
                        for (int yy = 0; yy < h; yy++) {
                            in.readFully(bytes, 0, w * 4);
                            if (hidden) continue; // the GPU view draws the Mac: this picture is never shown
                            for (int i = 0; i < w; i++) {
                                int b = bytes[i * 4] & 0xff, g = bytes[i * 4 + 1] & 0xff, rr = bytes[i * 4 + 2] & 0xff;
                                row[i] = 0xff000000 | rr << 16 | g << 8 | b;
                            }
                            if (to != null && x + w <= to.getWidth() && y + yy < to.getHeight()) to.setPixels(row, 0, w, x, y + yy, w, 1);
                        }
                    }
                    postInvalidate();
                    request(true);
                } else if (type == 2) {
                    // bell
                } else if (type == 3) {
                    in.readUnsignedByte(); in.readUnsignedShort();
                    in.skipBytes(in.readInt());
                } else {
                    throw new IOException("message " + type);
                }
            }
        }

        /** An iPad with 3D graphics that has not drawn its first frame yet. */
        private boolean starting() {
            if (!overlay || !pad()) return false;
            if (!drew) { try { int[] m = new int[3]; GpuView.nativeReimsMode(m); drew = m[2] != 0; } catch (Throwable ignored) { drew = true; } }
            return !drew;
        }
        private volatile boolean drew;

        private void allocate(int w, int h) {
            if (frame == null || frame.getWidth() != w || frame.getHeight() != h)
                frame = Bitmap.createBitmap(Math.max(w, 1), Math.max(h, 1), Bitmap.Config.ARGB_8888);
        }

        private void request(boolean incremental) throws IOException {
            send(new byte[]{3, (byte) (incremental ? 1 : 0), 0, 0, 0, 0,
                    (byte) (fbW >> 8), (byte) fbW, (byte) (fbH >> 8), (byte) fbH});
        }

        private void send(byte[] b) throws IOException {
            synchronized (sending) {
                if (out == null) throw new IOException("closed");
                out.write(b);
                out.flush();
            }
        }

        /* Input goes out from one thread, in the order it happened. (A thread per message let a key's
           release overtake its press, which left the key held on the Mac, repeating; and let pointer
           positions arrive out of order, which shook the pointer.) */
        private final java.util.ArrayDeque<byte[]> outbox = new java.util.ArrayDeque<>();
        private Thread writer;

        private void sendAsync(byte[] b) {
            synchronized (outbox) {
                // A move with the same buttons as the move still waiting replaces it: only the latest matters.
                // A mouse's own movement (250) adds to the one waiting instead.
                byte[] last = outbox.peekLast();
                if (b[0] == 5 && last != null && last[0] == 5 && last[1] == b[1]) outbox.pollLast();
                if ((b[0] & 0xff) == 251 && last != null && (last[0] & 0xff) == 251 && last[1] == b[1]) outbox.pollLast();
                if ((b[0] & 0xff) == 250 && last != null && (last[0] & 0xff) == 250 && last[1] == b[1]) {
                    int dx = (short) ((last[2] & 0xff) << 8 | (last[3] & 0xff)) + (short) ((b[2] & 0xff) << 8 | (b[3] & 0xff));
                    int dy = (short) ((last[4] & 0xff) << 8 | (last[5] & 0xff)) + (short) ((b[4] & 0xff) << 8 | (b[5] & 0xff));
                    if (Math.abs(dx) < 32000 && Math.abs(dy) < 32000) {
                        outbox.pollLast();
                        b = new byte[]{(byte) 250, b[1], (byte) (dx >> 8), (byte) dx, (byte) (dy >> 8), (byte) dy};
                    }
                }
                if (outbox.size() < 4096) outbox.addLast(b);
                outbox.notify();
            }
        }

        private void writeLoop() {
            while (true) {
                byte[] b;
                synchronized (outbox) {
                    while (outbox.isEmpty()) {
                        try { outbox.wait(); } catch (InterruptedException e) { return; }
                    }
                    b = outbox.pollFirst();
                }
                try { send(b); } catch (IOException ignored) { } // no Mac to hear it: dropped
            }
        }

        // ---- drawing ----

        private final Rect dst = new Rect();

        /** Where the Mac's screen lies in this view: the framebuffer letterboxed, as the GPU view letterboxes its
         *  frame (screen_vk.c). From the size alone, so touches map before (or without) a VNC frame. */
        /* The picture's size: the Mac's screen. 0.3.64: with Graphics: reims that is the size the Mac set on the GPU
           side, which draws it; the VNC framebuffer is the boot framebuffer then, of another shape (640 wide in the
           logs), and laid out by it a touch or the pointer was right at the middle and off towards the sides. */
        private int scrW, scrH;
        private final int[] macMode = new int[2];

        private void layoutScreen() {
            scrW = fbW; scrH = fbH;
            if (overlay && (macPointer || pad())) {
                try { GpuView.nativeReimsMode(macMode); } catch (Throwable ignored) { macMode[0] = 0; }
                if (macMode[0] >= 320 && macMode[1] >= 200) { scrW = macMode[0]; scrH = macMode[1]; }
            }
            if (scrW == 0 || scrH == 0 || getWidth() == 0 || getHeight() == 0) return;
            float s = Math.min(getWidth() / (float) scrW, getHeight() / (float) scrH);
            int w = Math.round(scrW * s), h = Math.round(scrH * s);
            int x = (getWidth() - w) / 2, y = (getHeight() - h) / 2;
            dst.set(x, y, x + w, y + h);
        }

        @Override protected void onDraw(Canvas c) {
            if (!overlay) c.drawColor(Color.BLACK);
            boolean first = starting();
            if (overlay && !first && frame != null) frame = null; // 22 MB, not needed again
            Bitmap f = frame;
            layoutScreen();
            if (first) { c.drawColor(Color.BLACK); postInvalidateDelayed(1000); } // looked at again: the GPU's first frame ends it
            if (f != null && message == null) {
                if (!overlay || first) c.drawBitmap(f, null, dst, paint);
            } else if (overlay && message == null) {
                // nothing yet: the GPU view shows what there is
            } else {
                Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
                p.setColor(Color.LTGRAY);
                p.setTextSize(42);
                p.setTextAlign(Paint.Align.CENTER);
                c.drawText(message == null ? "" : message, getWidth() / 2f, getHeight() / 2f, p);
            }
        }

        // ---- pointer ----

        private int fx(float x) { return dst.width() == 0 || scrW == 0 ? 0 : clamp((int) ((x - dst.left) * scrW / dst.width()), scrW); }
        private int fy(float y) { return dst.height() == 0 || scrH == 0 ? 0 : clamp((int) ((y - dst.top) * scrH / dst.height()), scrH); }
        private static int clamp(int v, int max) { return Math.max(0, Math.min(max - 1, v)); }

        private void pointer(int mask, float x, float y) {
            int px = fx(x), py = fy(y);
            sendAsync(new byte[]{5, (byte) mask, (byte) (px >> 8), (byte) px, (byte) (py >> 8), (byte) py});
        }

        private final Runnable longPress = () -> {
            if (!moved && !scrolling) {
                dragging = true; buttons = 1;
                if (trackpad) relative(1, 0, 0); else pointer(1, downX, downY);
                performHapticFeedback(0);
            }
        };

        /** A mouse (or a trackpad in pointer mode): its position, buttons and wheel go through as they are;
         *  the finger heuristics (tap, long press, two-finger scroll) are for touch alone. */
        private static boolean isMouse(MotionEvent e) {
            return (e.getSource() & android.view.InputDevice.SOURCE_MOUSE) == android.view.InputDevice.SOURCE_MOUSE
                    || e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE;
        }

        private int mouseButtons(MotionEvent e) {
            int st = e.getButtonState(), m = 0;
            if ((st & MotionEvent.BUTTON_PRIMARY) != 0) m |= 1;
            if ((st & MotionEvent.BUTTON_TERTIARY) != 0) m |= 2;
            if ((st & MotionEvent.BUTTON_SECONDARY) != 0) m |= 4;
            return m;
        }

        /* A mouse, captured: Android hands over its raw movement and draws no pointer of its own, and the
           movement goes to the Mac as it is (message 250, the engine's own: buttons, then dx and dy), so
           the Mac's pointer is moved by the mouse and by nothing else: no steering to a place on the screen,
           which is for fingers. A trackpad, captured, reports finger positions instead: it is let go and
           stays as it was. */
        private boolean noCapture;
        private float restX, restY; // movement not yet sent: less than one unit

        private void captureMouse() {
            // Only over a screen that draws the Mac's own pointer: elsewhere, without Android's, the mouse
            // would be invisible. Not with Android's pointer, which is the point of it.
            if (nativePointer) { cursorPoll(); return; }
            if (macPointer && !noCapture && !hasPointerCapture() && hasWindowFocus()) { requestFocus(); requestPointerCapture(); }
        }

        /* Settings > Mouse: Android's pointer. Where it is, 0..32767 across the Mac's screen (message 251, the
           engine's own: buttons, x, y), so the Mac's pointer sits under Android's. */
        private void absolute(int mask, float x, float y) {
            if (dst.width() == 0 || dst.height() == 0) return;
            int ax = Math.max(0, Math.min(32767, (int) ((x - dst.left) * 32768f / dst.width())));
            int ay = Math.max(0, Math.min(32767, (int) ((y - dst.top) * 32768f / dst.height())));
            sendAsync(new byte[]{(byte) 251, (byte) mask, (byte) (ax >> 8), (byte) ax, (byte) (ay >> 8), (byte) ay});
        }

        /* Android's pointer wears the Mac's glyph (an arrow, a text beam, a hand...), at the size the Mac's
           screen is drawn, and hides when the Mac hides its own. Looked at 20 times a second while a mouse is
           in use; a new icon only when the glyph or its scale changed. */
        private int cursorSeq = -1;
        private float cursorScale;
        private boolean cursorShown = true, cursorPolling;
        private long cursorUntil;
        private final int[] cursorMeta = new int[6];
        private final Runnable cursorTick = new Runnable() {
            @Override public void run() {
                cursorUpdate();
                if (android.os.SystemClock.uptimeMillis() < cursorUntil) postDelayed(this, 50);
                else cursorPolling = false;
            }
        };

        private void cursorPoll() {
            cursorUntil = android.os.SystemClock.uptimeMillis() + 3000; // looked at until 3 s after the mouse last moved
            if (cursorPolling) return;
            cursorPolling = true;
            cursorUpdate();
            postDelayed(cursorTick, 50);
        }

        private void cursorUpdate() {
            if (!nativePointer || scrW == 0 || dst.width() == 0) return;
            float s = dst.width() / (float) scrW;
            byte[] px;
            try { px = GpuView.nativeReimsCursor(s == cursorScale ? cursorSeq : -1, cursorMeta); } catch (Throwable t) { return; }
            boolean shown = cursorMeta[5] != 0;
            if (px == null && shown == cursorShown) return;
            cursorShown = shown;
            if (!shown) {
                setPointerIcon(android.view.PointerIcon.getSystemIcon(getContext(), android.view.PointerIcon.TYPE_NULL));
                cursorSeq = cursorMeta[0];
                return;
            }
            if (px == null) { cursorSeq = -1; return; } // shown again: fetch the glyph next time
            int w = cursorMeta[1], h = cursorMeta[2];
            if (w <= 0 || h <= 0 || px.length < w * h * 4) return;
            Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            b.copyPixelsFromBuffer(java.nio.ByteBuffer.wrap(px, 0, w * h * 4)); // RGBA, premultiplied: as Bitmap holds it
            int sw = Math.max(1, Math.round(w * s)), sh = Math.max(1, Math.round(h * s));
            if (sw != w || sh != h) b = Bitmap.createScaledBitmap(b, sw, sh, true);
            float hx = Math.max(0, Math.min(sw - 1, cursorMeta[3] * s)), hy = Math.max(0, Math.min(sh - 1, cursorMeta[4] * s));
            setPointerIcon(android.view.PointerIcon.create(b, hx, hy));
            cursorSeq = cursorMeta[0];
            cursorScale = s;
        }

        @Override public void onWindowFocusChanged(boolean has) {
            super.onWindowFocusChanged(has);
            if (!has) restX = restY = 0; // Android ends the capture with the focus; the next mouse event takes it again
        }

        private void relative(int mask, float dx, float dy) {
            restX += dx; restY += dy;
            int ix = (int) restX, iy = (int) restY;
            restX -= ix; restY -= iy;
            ix = Math.max(-32000, Math.min(32000, ix));
            iy = Math.max(-32000, Math.min(32000, iy));
            sendAsync(new byte[]{(byte) 250, (byte) mask, (byte) (ix >> 8), (byte) ix, (byte) (iy >> 8), (byte) iy});
        }

        @Override public boolean onCapturedPointerEvent(MotionEvent e) {
            if ((e.getSource() & android.view.InputDevice.SOURCE_MOUSE_RELATIVE) != android.view.InputDevice.SOURCE_MOUSE_RELATIVE) {
                noCapture = true;
                releasePointerCapture();
                return true;
            }
            int was = buttons;
            buttons = mouseButtons(e);
            switch (e.getActionMasked()) {
            case MotionEvent.ACTION_SCROLL: {
                float v = e.getAxisValue(MotionEvent.AXIS_VSCROLL), hz = e.getAxisValue(MotionEvent.AXIS_HSCROLL);
                int b = buttons | (v > 0 ? 8 : v < 0 ? 16 : 0) | (hz < 0 ? 32 : hz > 0 ? 64 : 0);
                if (b != buttons) { relative(b, 0, 0); relative(buttons, 0, 0); }
                return true;
            }
            default: {
                float dx = e.getX(), dy = e.getY();
                for (int i = 0; i < e.getHistorySize(); i++) { dx += e.getHistoricalX(i); dy += e.getHistoricalY(i); }
                if (dx != 0 || dy != 0 || buttons != was) relative(buttons, dx, dy);
                return true;
            }
            }
        }

        @Override public boolean onGenericMotionEvent(MotionEvent e) {
            if (!isMouse(e)) return super.onGenericMotionEvent(e);
            captureMouse(); // from the next event on, the mouse comes through onCapturedPointerEvent
            layoutScreen();
            if (nativePointer) {
                switch (e.getActionMasked()) {
                case MotionEvent.ACTION_HOVER_MOVE:
                case MotionEvent.ACTION_HOVER_ENTER:
                case MotionEvent.ACTION_BUTTON_PRESS:
                case MotionEvent.ACTION_BUTTON_RELEASE:
                    buttons = mouseButtons(e);
                    absolute(buttons, e.getX(), e.getY());
                    return true;
                case MotionEvent.ACTION_SCROLL: {
                    float v = e.getAxisValue(MotionEvent.AXIS_VSCROLL), hz = e.getAxisValue(MotionEvent.AXIS_HSCROLL);
                    int b = buttons | (v > 0 ? 8 : v < 0 ? 16 : 0) | (hz < 0 ? 32 : hz > 0 ? 64 : 0);
                    if (b != buttons) { absolute(b, e.getX(), e.getY()); absolute(buttons, e.getX(), e.getY()); }
                    return true;
                }
                }
                return super.onGenericMotionEvent(e);
            }
            switch (e.getActionMasked()) {
            case MotionEvent.ACTION_HOVER_MOVE:
            case MotionEvent.ACTION_HOVER_ENTER:
                buttons = mouseButtons(e);
                pointer(buttons, e.getX(), e.getY());
                return true;
            case MotionEvent.ACTION_SCROLL: {
                float v = e.getAxisValue(MotionEvent.AXIS_VSCROLL), hz = e.getAxisValue(MotionEvent.AXIS_HSCROLL);
                int b = buttons | (v > 0 ? 8 : v < 0 ? 16 : 0) | (hz < 0 ? 32 : hz > 0 ? 64 : 0);
                if (b != buttons) { pointer(b, e.getX(), e.getY()); pointer(buttons, e.getX(), e.getY()); }
                return true;
            }
            case MotionEvent.ACTION_BUTTON_PRESS:
            case MotionEvent.ACTION_BUTTON_RELEASE:
                buttons = mouseButtons(e);
                pointer(buttons, e.getX(), e.getY());
                return true;
            }
            return super.onGenericMotionEvent(e);
        }

        @Override public boolean onTouchEvent(MotionEvent e) {
            layoutScreen();
            if (pad()) return padTouch(e);
            if (isMouse(e)) {
                captureMouse();
                // Android sends a mouse's button presses as touch down/up too: the button state is the truth.
                buttons = mouseButtons(e);
                if (nativePointer) absolute(buttons, e.getX(), e.getY()); // a drag: the pointer goes with it
                else pointer(buttons, e.getX(), e.getY());
                return true;
            }
            if (magic) return magicTouch(e);
            switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX = e.getX(); downY = e.getY(); downAt = e.getEventTime();
                moved = dragging = scrolling = false;
                buttons = 0;
                lastX = downX; lastTouchY = downY;
                if (!trackpad) pointer(0, downX, downY);
                postDelayed(longPress, 500);
                return true;
            case MotionEvent.ACTION_POINTER_DOWN:
                if (e.getPointerCount() == 2) { scrolling = true; lastY = e.getY(1); removeCallbacks(longPress); }
                return true;
            case MotionEvent.ACTION_MOVE:
                if (scrolling && e.getPointerCount() >= 2) {
                    float dy = e.getY(1) - lastY;
                    if (Math.abs(dy) > 24) {
                        int b = dy < 0 ? 16 : 8; // wheel down / up
                        if (trackpad) { relative(b, 0, 0); relative(0, 0, 0); }
                        else { pointer(b, e.getX(0), e.getY(0)); pointer(0, e.getX(0), e.getY(0)); }
                        lastY = e.getY(1);
                    }
                    return true;
                }
                if (Math.hypot(e.getX() - downX, e.getY() - downY) > 12) { moved = true; removeCallbacks(longPress); }
                if (trackpad) {
                    // The finger's movement, a little faster than the finger: the Mac adds its own acceleration.
                    if (moved || dragging) relative(buttons, (e.getX() - lastX) * 1.3f, (e.getY() - lastTouchY) * 1.3f);
                    lastX = e.getX(); lastTouchY = e.getY();
                    return true;
                }
                if (moved || dragging) pointer(buttons, e.getX(), e.getY());
                return true;
            case MotionEvent.ACTION_UP:
                removeCallbacks(longPress);
                if (scrolling) return true;
                if (trackpad) {
                    if (dragging) relative(0, 0, 0);
                    else if (!moved && e.getEventTime() - downAt < 500) { relative(1, 0, 0); relative(0, 0, 0); } // click where the pointer is
                    buttons = 0;
                    return true;
                }
                if (dragging) {
                    pointer(0, e.getX(), e.getY());
                } else if (!moved && e.getEventTime() - downAt < 500) {
                    pointer(1, e.getX(), e.getY());  // click
                    pointer(0, e.getX(), e.getY());
                }
                return true;
            }
            return true;
        }

        // ---- iPadOS's touch screen ----

        private int padAt(float v, int from, int size) {
            return size <= 0 ? 0 : Math.max(0, Math.min(32767, Math.round((v - from) * 32767f / size)));
        }

        private void padSend(int id, int phase, float x, float y, long ms) {
            tpSend(id, phase, padAt(x, dst.left, dst.width()), padAt(y, dst.top, dst.height()), ms);
        }

        private boolean padTouch(MotionEvent e) {
            int act = e.getActionMasked(), idx = e.getActionIndex();
            long ms = e.getEventTime();
            switch (act) {
            case MotionEvent.ACTION_DOWN:
                for (int i = 0; i < tpId.length; i++) if (tpId[i] != 0) { tpSend(tpId[i], 2, 0, 0, ms); tpId[i] = 0; }
                // fall through: the first finger
            case MotionEvent.ACTION_POINTER_DOWN: {
                int pid = e.getPointerId(idx), id = tpFreeId();
                if (pid >= tpId.length || id == 0 || id > 10) return true;
                tpId[pid] = id;
                padSend(id, 0, e.getX(idx), e.getY(idx), ms);
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int pid = e.getPointerId(i);
                    if (pid < tpId.length && tpId[pid] != 0) padSend(tpId[pid], 1, e.getX(i), e.getY(i), ms);
                }
                break;
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP: {
                int pid = e.getPointerId(idx);
                if (pid < tpId.length && tpId[pid] != 0) { tpSend(tpId[pid], 2, 0, 0, ms); tpId[pid] = 0; }
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                for (int i = 0; i < tpId.length; i++) if (tpId[i] != 0) { tpSend(tpId[i], 2, 0, 0, ms); tpId[i] = 0; }
                break;
            default:
                return true;
            }
            tpFrame(ms);
            return true;
        }

        // ---- Magic Trackpad ----

        /* Where a finger is on the pad's sensor: one scale for both axes, the view mapped onto the middle of the
           sensor (the view and the pad are different shapes; stretched, a finger would move the pointer further
           one way than the other). */
        private int tpX(float x) {
            float w = Math.max(getWidth(), 1), h = Math.max(getHeight(), 1), sc = Math.min(TP_W / w, TP_H / h);
            return Math.max(0, Math.min(TP_W, Math.round((x - w / 2) * sc + TP_W / 2f)));
        }

        private int tpY(float y) {
            float w = Math.max(getWidth(), 1), h = Math.max(getHeight(), 1), sc = Math.min(TP_W / w, TP_H / h);
            return Math.max(0, Math.min(TP_H, Math.round((y - h / 2) * sc + TP_H / 2f)));
        }

        /* The sample's own clock: macOS reads finger speed from the timestamps, so a burst handled at once must not
           look like one enormous flick. */
        private void tpSend(int id, int phase, int x, int y, long ms) {
            int t = (int) ms;
            sendAsync(new byte[]{(byte) 252, (byte) id, (byte) phase, (byte) (x >> 8), (byte) x, (byte) (y >> 8), (byte) y,
                    (byte) (t >> 24), (byte) (t >> 16), (byte) (t >> 8), (byte) t});
        }

        private void tpFrame(long ms) {
            int t = (int) ms;
            sendAsync(new byte[]{(byte) 253, (byte) (t >> 24), (byte) (t >> 16), (byte) (t >> 8), (byte) t});
        }

        private int tpFreeId() {
            for (int id = 1; id <= 15; id++) {
                boolean used = false;
                for (int v : tpId) if (v == id) { used = true; break; }
                if (!used) return id;
            }
            return 0;
        }

        private int tpFingers() {
            int n = 0;
            for (int v : tpId) if (v != 0) n++;
            return n;
        }

        private final Runnable tpHold = () -> {
            if (tpFingers() == 1 && tpTravel < 12) {
                tpHolding = true;
                relative(1, 0, 0); // the button down: moving now drags
                performHapticFeedback(0);
            }
        };

        private void tpClick(int mask) {
            relative(mask, 0, 0);
            relative(0, 0, 0);
            performHapticFeedback(0);
        }

        private boolean magicTouch(MotionEvent e) {
            int act = e.getActionMasked(), idx = e.getActionIndex();
            long ms = e.getEventTime();
            switch (act) {
            case MotionEvent.ACTION_DOWN:
                java.util.Arrays.fill(tpId, 0);
                tpMost = 0; tpTravel = 0; tpStarted = ms; tpHolding = false;
                // fall through: the first finger
            case MotionEvent.ACTION_POINTER_DOWN: {
                int pid = e.getPointerId(idx), id = tpFreeId();
                if (pid >= tpId.length || id == 0) return true;
                tpId[pid] = id;
                tpSend(id, 0, tpX(e.getX(idx)), tpY(e.getY(idx)), ms);
                tpMost = Math.max(tpMost, tpFingers());
                if (tpFingers() >= 2) {
                    removeCallbacks(tpHold);
                    if (tpHolding) { tpHolding = false; relative(0, 0, 0); } // a drag becomes a gesture
                } else {
                    postDelayed(tpHold, 400);
                }
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                boolean moved = false;
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int pid = e.getPointerId(i);
                    if (pid >= tpId.length || tpId[pid] == 0) continue;
                    if (e.getHistorySize() > 0)
                        tpTravel += Math.abs(e.getX(i) - e.getHistoricalX(i, 0)) + Math.abs(e.getY(i) - e.getHistoricalY(i, 0));
                    tpSend(tpId[pid], 1, tpX(e.getX(i)), tpY(e.getY(i)), ms);
                    moved = true;
                }
                if (tpTravel >= 12 && !tpHolding) removeCallbacks(tpHold);
                if (moved) tpFrame(ms); // one report with every finger that moved: a gesture's fingers move together
                return true;
            }
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL: {
                if (act == MotionEvent.ACTION_CANCEL) {
                    for (int pid = 0; pid < tpId.length; pid++) if (tpId[pid] != 0) { tpSend(tpId[pid], 2, 0, 0, ms); tpId[pid] = 0; }
                } else {
                    int pid = e.getPointerId(idx);
                    if (pid < tpId.length && tpId[pid] != 0) { tpSend(tpId[pid], 2, 0, 0, ms); tpId[pid] = 0; }
                }
                if (tpFingers() > 0) return true; // fingers still down: the gesture goes on
                removeCallbacks(tpHold);
                boolean quick = ms - tpStarted < 300, still = tpTravel < 12;
                if (tpHolding) { tpHolding = false; relative(0, 0, 0); } // let go of the drag
                else if (quick && still && act != MotionEvent.ACTION_CANCEL) {
                    if (tpMost == 1) tpClick(1);      // a tap is a left click
                    else if (tpMost == 2) tpClick(4); // a two-finger tap is a right click (RFB's right button)
                }
                return true;
            }
            }
            return true;
        }

        // ---- keys ----

        void key(int sym, boolean down) {
            sendAsync(new byte[]{4, (byte) (down ? 1 : 0), 0, 0,
                    (byte) (sym >> 24), (byte) (sym >> 16), (byte) (sym >> 8), (byte) sym});
        }

        void tapKey(int sym, boolean shift) {
            for (int i = 0; i < modSyms.length; i++) if ((modifiers >> i & 1) != 0) key(modSyms[i], true);
            if (shift) key(0xffe1, true);
            key(sym, true);
            key(sym, false);
            if (shift) key(0xffe1, false);
            for (int i = 0; i < modSyms.length; i++) if ((modifiers >> i & 1) != 0) key(modSyms[i], false);
            modifiers = 0; // sticky for one key, as on the iOS app
        }

        void toggleModifier(int sym) {
            for (int i = 0; i < modSyms.length; i++) if (modSyms[i] == sym) modifiers ^= 1 << i;
        }

        void typeChar(char c) {
            if (c == '\n') { tapKey(0xff0d, false); return; }
            if (c < 32 || c > 126) return;
            boolean shift = needsShift(c);
            tapKey(shift ? unshift(c) : c, shift);
        }

        private static boolean needsShift(char c) {
            return Character.isUpperCase(c) || "~!@#$%^&*()_+{}|:\"<>?".indexOf(c) >= 0;
        }

        private static int unshift(char c) {
            if (Character.isUpperCase(c)) return Character.toLowerCase(c);
            String from = "~!@#$%^&*()_+{}|:\"<>?", to = "`1234567890-=[]\\;',./";
            int i = from.indexOf(c);
            return i >= 0 ? to.charAt(i) : c;
        }

        static int keysym(KeyEvent e) {
            switch (e.getKeyCode()) {
            case KeyEvent.KEYCODE_DEL: return 0xff08;
            case KeyEvent.KEYCODE_FORWARD_DEL: return 0xffff;
            case KeyEvent.KEYCODE_TAB: return 0xff09;
            case KeyEvent.KEYCODE_ENTER: case KeyEvent.KEYCODE_NUMPAD_ENTER: return 0xff0d;
            case KeyEvent.KEYCODE_ESCAPE: return 0xff1b;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0xff51;
            case KeyEvent.KEYCODE_DPAD_UP: return 0xff52;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0xff53;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0xff54;
            case KeyEvent.KEYCODE_MOVE_HOME: return 0xff50;
            case KeyEvent.KEYCODE_MOVE_END: return 0xff57;
            case KeyEvent.KEYCODE_PAGE_UP: return 0xff55;
            case KeyEvent.KEYCODE_PAGE_DOWN: return 0xff56;
            case KeyEvent.KEYCODE_SHIFT_LEFT: return 0xffe1;
            case KeyEvent.KEYCODE_SHIFT_RIGHT: return 0xffe2;
            case KeyEvent.KEYCODE_CTRL_LEFT: return 0xffe3;
            case KeyEvent.KEYCODE_CTRL_RIGHT: return 0xffe4;
            case KeyEvent.KEYCODE_ALT_LEFT: return 0xffe9;
            case KeyEvent.KEYCODE_ALT_RIGHT: return 0xffea;
            case KeyEvent.KEYCODE_META_LEFT: return 0xffe7;
            case KeyEvent.KEYCODE_META_RIGHT: return 0xffe8;
            case KeyEvent.KEYCODE_CAPS_LOCK: return 0xffe5;
            }
            if (e.getKeyCode() >= KeyEvent.KEYCODE_F1 && e.getKeyCode() <= KeyEvent.KEYCODE_F12)
                return 0xffbe + (e.getKeyCode() - KeyEvent.KEYCODE_F1);
            int ch = e.getUnicodeChar(0); // unshifted: the Shift key travels on its own
            return ch >= 32 && ch < 127 ? ch : 0;
        }
    }
}
