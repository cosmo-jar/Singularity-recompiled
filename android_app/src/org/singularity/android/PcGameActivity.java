package org.singularity.android;

import android.app.Activity;
import android.content.SharedPreferences;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.SparseArray;
import android.util.SparseIntArray;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.util.ArrayList;
import java.util.List;

/**
 * Runs the statically recompiled Singularity (2010) ARM64 runtime (libmepc.so + DXVK Native)
 * with TouchPad + gamepad support, automatic PanVK/Turnip selection, and live log mirroring
 * to <gameDir>/last_log.txt.
 */
public class PcGameActivity extends Activity implements SurfaceHolder.Callback {
    private static final String TAG = "singularity_pc";
    private static native boolean nativeStart(String library, String[] args, String[] env);
    private static native int nativeExitCode();
    private static native void nativeSetSurface(android.view.Surface surface);
    private static native void nativeSetForeground(boolean front);
    private static native void nativeKey(int vk, int scan, boolean extended, boolean down);
    private static native void nativeMouseMove(int x, int y);
    private static native void nativeMouseDelta(int dx, int dy, int dz);
    private static native void nativeTurn(int degrees);
    private static native void nativeMouseButton(int button, boolean down, int x, int y);
    private static native void nativePad(int index, boolean connected, int buttons, int lt, int rt, int lx, int ly, int rx, int ry);
    private static native int nativeRumble(int index);
    private static native void nativeSetFov(int degrees);
    private static native int nativeCpuMask(int cpus);
    private static native void nativeAudioRoute(int mainDevice, int padDevice);
    private static native void nativePadGlyphs(int playstation);
    private static native void nativeFpsInfo(float[] out);
    private static native void nativeBatteryTemp(int deciC);

    private static boolean started;
    private TextView status;
    private String driverShort = "Vulkan";
    private boolean showFps = true;
    private int targetW = 1280, targetH = 720;
    private final float[] fpsBuf = new float[5];
    private SurfaceView view;
    private final SparseIntArray padIndex = new SparseIntArray();
    private final int[] padButtons = new int[4];
    private final int[][] padAxes = new int[4][6];
    private final SparseArray<Controller> pads = new SparseArray<>();
    private SharedPreferences padPrefs;
    private FrameLayout rootLayout;
    private TouchPad touchPad;
    private View controlsMenuOverlay;
    private LinearLayout editBarOverlay;
    private TextView editSelLabel;
    private boolean editBarAtTop = false;
    private static int touchMode = -1;
    private final Handler handler = new Handler(Looper.getMainLooper());

    private final Runnable fpsPoll = new Runnable() {
        public void run() {
            if (started && touchPad != null) {
                if (showFps) {
                    nativeFpsInfo(fpsBuf);
                    touchPad.setFpsOverlay(true, fpsBuf[0], fpsBuf[1], fpsBuf[4], (int) fpsBuf[2], (int) fpsBuf[3], driverShort);
                } else {
                    touchPad.setFpsOverlay(false, 0, 0, 0, 0, 0, driverShort);
                }
            }
            if (showFps) handler.postDelayed(this, 1000);
        }
    };

    private final Runnable tempPoll = new Runnable() {
        public void run() {
            if (started) {
                try {
                    android.content.Intent bi = registerReceiver(null, new android.content.IntentFilter(android.content.Intent.ACTION_BATTERY_CHANGED));
                    if (bi != null) {
                        int t = bi.getIntExtra(android.os.BatteryManager.EXTRA_TEMPERATURE, -1);
                        if (t > 0) nativeBatteryTemp(t);
                    }
                } catch (Throwable ignored) {}
                handler.postDelayed(this, 10000);
            }
        }
    };

    private final InputManager.InputDeviceListener inputListener = new InputManager.InputDeviceListener() {
        public void onInputDeviceAdded(int id) { updateDevices(); }
        public void onInputDeviceChanged(int id) { updateDevices(); }
        public void onInputDeviceRemoved(int id) { releasePad(id); updateDevices(); }
    };

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        /* Extend edge-to-edge behind camera cutout on both landscape sides (eliminates black bar). */
        if (android.os.Build.VERSION.SDK_INT >= 28) {
            android.view.WindowManager.LayoutParams wlp = getWindow().getAttributes();
            wlp.layoutInDisplayCutoutMode = android.os.Build.VERSION.SDK_INT >= 30
                ? android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
                : android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(wlp);
        }
        computeTargetResolution(1);
        rootLayout = new FrameLayout(this);
        view = new SurfaceView(this);
        view.getHolder().addCallback(this);
        rootLayout.addView(view);
        touchPad = new TouchPad(this, new TouchPad.Actions() {
            public void onKey(int vk, int scan, boolean extended, boolean down) {
                if (started) nativeKey(vk, scan, extended, down);
            }
            public void onMouseDelta(int dx, int dy, int dz) {
                if (started) nativeMouseDelta(dx, dy, dz);
            }
            public void onMouseButton(int button, boolean down, int x, int y) {
                if (started) nativeMouseButton(button, down, x, y);
            }
            public void onMouseMove(int x, int y) {
                if (started) nativeMouseMove(x, y);
            }
            public void onOpenControlsMenu() {
                runOnUiThread(() -> showControlsMenu());
            }
            public void onEditSelectionChanged(String label, float scale) {
                runOnUiThread(() -> updateEditBarLabel(label, scale));
            }
        });
        touchPad.loadPrefs(getSharedPreferences("singularity", MODE_PRIVATE));
        touchPad.setVisibility(View.VISIBLE);
        rootLayout.addView(touchPad, new FrameLayout.LayoutParams(-1, -1));
        status = new TextView(this);
        status.setTextColor(0xFFFFFFFF);
        status.setBackgroundColor(0xC0000000);
        status.setPadding(24, 24, 24, 24);
        status.setVisibility(View.GONE);
        rootLayout.addView(status, new FrameLayout.LayoutParams(-2, -2));

        setContentView(rootLayout);
        hideSystemBars();
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        try {
            System.loadLibrary("mepcjni");
        } catch (Throwable e) {
            message(L10n.t("Нет libmepcjni.so: ", "Missing libmepcjni.so: ") + e);
            return;
        }
        startGame();
    }

    private void computeTargetResolution(int scaleIdx) {
        android.graphics.Point real = new android.graphics.Point();
        getWindowManager().getDefaultDisplay().getRealSize(real);
        int physW = Math.max(real.x, real.y);
        int physH = Math.min(real.x, real.y);
        if (physW < 800 || physH < 400) { physW = 1920; physH = 1080; }
        final int[][] ratios = {{1, 2}, {2, 3}, {3, 4}, {1, 1}};
        int[] r = ratios[Math.max(0, Math.min(ratios.length - 1, scaleIdx))];
        /* DXVK Android WSI expects SurfaceView at native size while D3D9 backbuffer is 8-px aligned screen share. */
        targetW = ((physW * r[0] / r[1]) & ~7);
        targetH = ((physH * r[0] / r[1]) & ~7);
    }

    private void hideSystemBars() {
        getWindow().getDecorView().setSystemUiVisibility(
            View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
            | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    private boolean isLowRamDevice() {
        try {
            android.app.ActivityManager am = (android.app.ActivityManager) getSystemService(ACTIVITY_SERVICE);
            if (am == null) return false;
            android.app.ActivityManager.MemoryInfo mi = new android.app.ActivityManager.MemoryInfo();
            am.getMemoryInfo(mi);
            return mi.totalMem > 0 && mi.totalMem <= (6L << 30) + (512L << 20);
        } catch (Throwable ignored) {
            return false;
        }
    }

    private void startGame() {
        if (started) return;
        SharedPreferences prefs = getSharedPreferences("singularity", MODE_PRIVATE);
        String gameDirPath = getIntent().getStringExtra("gameDir");
        File gameDir = gameDirPath != null ? new File(gameDirPath) : SingularityPaths.resolveGameDir(prefs);
        File pc = new File(getExternalFilesDir(null), "pc");
        File deps = new File(pc, "deps");
        File user = new File(pc, "user");
        File library = new File(getApplicationInfo().nativeLibraryDir, "libmepc.so");

        if (!library.isFile()) { message(L10n.t("В APK нет libmepc.so", "libmepc.so missing in APK")); return; }
        if (!SingularityPaths.isValidGameDir(gameDir)) { message(L10n.t("Не найдена игра в ", "Game files not found in ") + gameDir); return; }

        message(L10n.t("Подготовка библиотек PhysX / CRT…", "Preparing PhysX / CRT libraries…"));
        new Thread(() -> {
            try {
                SingularityPaths.prepareDeps(this, gameDir, deps);
                user.mkdirs();
                File binDir = SingularityPaths.findDirCI(gameDir, "Binaries");
                final File logFile = gameDir.canWrite() ? new File(gameDir, "last_log.txt") : new File(pc, "pc-runtime.log");

                File dxvkCache = new File(pc, "dxvk-cache");
                dxvkCache.mkdirs();
                File mesaCache = new File(getFilesDir(), "mesa_shader_cache");
                mesaCache.mkdirs();
                GpuDriver.Info gpu = GpuDriver.resolve(this, prefs);
                boolean lowRam = isLowRamDevice();
                boolean lowRamPanvk = lowRam && gpu.isPanvk;
                int compilerThreads = lowRam ? 2 : 4;
                String dxvkBase =
                    "dxvk.tilerMode=True;" +
                    "d3d9.useFP16=" + (lowRamPanvk ? "False" : "True") + ";" +
                    "dxvk.numCompilerThreads=" + compilerThreads + ";" +
                    "d3d9.maxFrameLatency=" + (lowRamPanvk ? "1" : "2") + ";" +
                    "d3d9.deferSurfaceCreation=True";
                if (lowRamPanvk) {
                    dxvkBase +=
                        ";dxvk.enableGraphicsPipelineLibrary=False" +
                        ";dxvk.trackPipelineLifetime=True" +
                        ";dxvk.maxMemoryBudget=256" +
                        ";dxvk.enableMemoryDefrag=True" +
                        ";d3d9.maxAvailableMemory=256" +
                        ";d3d9.textureMemory=64";
                }
                File dxvkConf = new File(pc, "dxvk.conf");
                writeText(dxvkConf, dxvkBase.replace(';', '\n').replace("=", " = ") + "\n");

                String presetSpec = Ue3GfxConfig.buildSpec(prefs);
                if (lowRamPanvk) {
                    presetSpec += ";TextureStreaming|PoolSize=96";
                }
                String iniOverrides = presetSpec
                    + ";SystemSettings|ResX=" + targetW
                    + ";SystemSettings|ResY=" + targetH;
                applyEngineIniRecursive(user, iniOverrides);
                Ue3GfxConfig.patchCoalescedBins(gameDir, user, presetSpec);

                List<String> env = new ArrayList<>();
                env.add("ME_PC_LOG_PATH=" + logFile.getAbsolutePath());
                env.add("DXVK_LOG_PATH=" + logFile.getParentFile().getAbsolutePath());
                env.add("DXVK_LOG_LEVEL=warn");
                env.add("HOME=" + dxvkCache.getAbsolutePath());
                env.add("XDG_CACHE_HOME=" + dxvkCache.getAbsolutePath());
                env.add("MESA_SHADER_CACHE_DIR=" + mesaCache.getAbsolutePath());
                env.add("MESA_SHADER_CACHE_MAX_SIZE=" + (lowRamPanvk ? "256M" : "1G"));
                env.add("DXVK_SHADER_CACHE_PATH=" + dxvkCache.getAbsolutePath());
                env.add("DXVK_STATE_CACHE_PATH=" + dxvkCache.getAbsolutePath());
                env.add("DXVK_STATE_CACHE=1");
                env.add("DXVK_CONFIG_FILE=" + dxvkConf.getAbsolutePath());
                env.add("DXVK_CONFIG=" + dxvkBase);
                env.add("ME_PC_RES_W=" + targetW);
                env.add("ME_PC_RES_H=" + targetH);
                env.add("ME_PC_INI_SET=" + iniOverrides);
                env.add("ME_PC_CPUS=" + prefs.getInt("cpus", 4));
                env.add("ME_PC_FPS_LIMIT=" + prefs.getInt("fps", 60));
                env.add("ME_PC_FAST_OCCLUSION=" + (prefs.getBoolean("fastOcc", true) ? "1" : "0"));
                if (prefs.getBoolean("hleDiag", false)) env.add("ME_PC_STALL_DUMP=1");
                int up = prefs.getInt("upscaler", 0);
                if (up > 0) env.add("ME_PC_UPSCALER=" + (up == 1 ? "fsr" : "sgsr"));
                driverShort = gpu.id.toUpperCase(java.util.Locale.ROOT);
                showFps = prefs.getBoolean("showFps", true);
                final float[] sensTable = {0.6f, 1.0f, 1.5f, 2.2f};
                int sIdx = Math.max(0, Math.min(sensTable.length - 1, prefs.getInt("lookSens", 1)));
                final float sensVal = sensTable[sIdx];
                runOnUiThread(() -> { if (touchPad != null) touchPad.setSensitivity(sensVal); });
                env.add("ME_PC_PIPELINE_CACHE=" + new File(pc, "pipeline-" + gpu.id + ".cache").getAbsolutePath());
                env.addAll(GpuDriver.envVars(this, prefs));
                int touch = prefs.getInt("touch", 0);
                if (touch > 0) {
                    env.add("ME_PC_TOUCH=" + (touch == 1 ? 1 : 0));
                    touchMode = touch == 1 ? 1 : 0;
                }

                String[] args = {binDir.getAbsolutePath(), deps.getAbsolutePath(), user.getAbsolutePath()};
                Log.i(TAG, "Launching Singularity: bin=" + binDir + " driver=" + gpu.name + " lowRamPanvk=" + lowRamPanvk + " env=" + env);
                boolean ok = nativeStart(library.getAbsolutePath(), args, env.toArray(new String[0]));
                started = ok;
                runOnUiThread(() -> {
                    if (ok) {
                        status.setVisibility(View.GONE);
                        updateDevices();
                        handler.removeCallbacks(fpsPoll);
                        if (showFps) handler.post(fpsPoll);
                        handler.removeCallbacks(tempPoll);
                        handler.post(tempPoll);
                    } else {
                        message(L10n.t("Не удалось запустить libmepc.so (см. ", "Failed to launch libmepc.so (see ") + logFile + ")");
                    }
                });
            } catch (Throwable e) {
                Log.e(TAG, "startGame failed", e);
                runOnUiThread(() -> message(L10n.t("Ошибка запуска: ", "Launch error: ") + e.getMessage()));
            }
        }, "singularity-prep").start();
    }

    private static void writeText(File f, String content) {
        try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
            out.write(content.getBytes("UTF-8"));
        } catch (Throwable ignored) {}
    }

    private static void applyEngineIniRecursive(File dir, String spec) {
        if (dir == null || !dir.isDirectory()) return;
        File[] list = dir.listFiles();
        if (list == null) return;
        for (File f : list) {
            if (f.isDirectory()) {
                applyEngineIniRecursive(f, spec);
            } else {
                String n = f.getName().toLowerCase(java.util.Locale.ROOT);
                if (n.endsWith("engine.ini")) patchIniFile(f, spec);
            }
        }
    }

    private static void patchIniFile(File f, String spec) {
        try {
            byte[] raw = new byte[(int) f.length()];
            try (java.io.FileInputStream in = new java.io.FileInputStream(f)) {
                int off = 0;
                while (off < raw.length) {
                    int r = in.read(raw, off, raw.length - off);
                    if (r <= 0) break;
                    off += r;
                }
            }
            boolean utf16le = raw.length >= 2 && (raw[0] & 0xFF) == 0xFF && (raw[1] & 0xFF) == 0xFE;
            String text = utf16le
                ? new String(raw, 2, raw.length - 2, "UTF-16LE")
                : new String(raw, "ISO-8859-1");
            String orig = text;
            for (String item : spec.split(";")) {
                int bar = item.indexOf('|'), eq = item.indexOf('=', bar + 1);
                if (bar < 0 || eq < 0) continue;
                String sec = "[" + item.substring(0, bar) + "]";
                String key = item.substring(bar + 1, eq);
                String val = item.substring(eq + 1);
                text = replaceIniKey(text, sec, key, val);
            }
            if (!text.equals(orig)) {
                try (java.io.FileOutputStream out = new java.io.FileOutputStream(f)) {
                    if (utf16le) {
                        out.write(0xFF);
                        out.write(0xFE);
                        out.write(text.getBytes("UTF-16LE"));
                    } else {
                        out.write(text.getBytes("ISO-8859-1"));
                    }
                }
                Log.i(TAG, "Patched UE3 config (" + (utf16le ? "UTF-16LE" : "ASCII") + "): " + f.getAbsolutePath());
            } else {
                Log.i(TAG, "UE3 config already up to date (" + (utf16le ? "UTF-16LE" : "ASCII") + "): " + f.getAbsolutePath());
            }
        } catch (Throwable e) {
            Log.w(TAG, "patchIniFile failed for " + f + ": " + e);
        }
    }

    private static String replaceIniKey(String text, String secHeader, String key, String val) {
        String lower = text.toLowerCase(java.util.Locale.ROOT);
        String secLow = secHeader.toLowerCase(java.util.Locale.ROOT);
        String keyLow = (key + "=").toLowerCase(java.util.Locale.ROOT);
        int pos = 0;
        StringBuilder sb = null;
        int copied = 0;
        while (pos < lower.length()) {
            int s = lower.indexOf(secLow, pos);
            if (s < 0) break;
            if (s > 0 && lower.charAt(s - 1) != '\n') { pos = s + secLow.length(); continue; }
            int body = s + secLow.length();
            int end = lower.indexOf("\n[", body);
            if (end < 0) end = lower.length();
            int p = body;
            while (p < end) {
                int k = lower.indexOf(keyLow, p);
                if (k < 0 || k >= end) break;
                if (lower.charAt(k - 1) == '\n') {
                    int vStart = k + keyLow.length();
                    int vEnd = vStart;
                    while (vEnd < end && text.charAt(vEnd) != '\r' && text.charAt(vEnd) != '\n') vEnd++;
                    if (sb == null) sb = new StringBuilder(text.length() + 64);
                    sb.append(text, copied, vStart).append(val);
                    copied = vEnd;
                    break;
                }
                p = k + keyLow.length();
            }
            pos = end + 1;
        }
        if (sb == null) return text;
        sb.append(text, copied, text.length());
        return sb.toString();
    }

    private void showControlsMenu() {
        if (rootLayout == null || touchPad == null) return;
        if (touchPad.isEditMode()) exitLayoutEditor(false);
        hideControlsMenu();

        SharedPreferences prefs = getSharedPreferences("singularity", MODE_PRIVATE);
        FrameLayout overlay = new FrameLayout(this);
        overlay.setBackgroundColor(0x8E07090E);
        overlay.setClickable(true);
        overlay.setFocusable(true);
        overlay.setOnClickListener(v -> hideControlsMenu());

        LinearLayout card = LauncherUi.glassCard(this, true);
        card.setClickable(true); // absorb taps inside card

        card.addView(LauncherUi.kicker(this, L10n.t("SINGULARITY · УПРАВЛЕНИЕ", "SINGULARITY · CONTROLS")));
        TextView subtitle = LauncherUi.text(this,
            L10n.t("Настройка сенсорных кнопок и цветовой темы", "Customize touch controls layout & color style"),
            12f, LauncherUi.MUTED, false);
        LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(-1, -2);
        sp.topMargin = LauncherUi.dp(this, 3);
        card.addView(subtitle, sp);

        // 1. Primary action: open drag & resize layout editor
        LauncherUi.Btn editBtn = LauncherUi.cta(this,
            L10n.t("Настроить раскладку", "Edit Controls Layout"),
            v -> {
                hideControlsMenu();
                enterLayoutEditor();
            });
        editBtn.setTextSize(14f);
        editBtn.setPadding(LauncherUi.dp(this, 16), LauncherUi.dp(this, 11),
            LauncherUi.dp(this, 16), LauncherUi.dp(this, 11));
        LinearLayout.LayoutParams ep = new LinearLayout.LayoutParams(-1, -2);
        ep.topMargin = LauncherUi.dp(this, 12);
        card.addView(editBtn, ep);

        // 2. Button color theme switcher (live preview behind translucent overlay)
        TextView themeTitle = LauncherUi.text(this,
            L10n.t("Стиль кнопок", "Button Color Style"), 12.5f, LauncherUi.INK, true);
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(-1, -2);
        tp.topMargin = LauncherUi.dp(this, 12);
        card.addView(themeTitle, tp);

        String[] themeLabels = L10n.ta(
            new String[] {"Singularity", "Цветные (классик)"},
            new String[] {"Singularity", "Colorful (Classic)"}
        );
        View themeSeg = LauncherUi.segments(this, themeLabels, touchPad.getHudTheme(), false, i -> {
            touchPad.setHudTheme(i);
            prefs.edit().putInt(TouchPad.PREF_THEME, i).apply();
        }, null);
        LinearLayout.LayoutParams tsp = new LinearLayout.LayoutParams(-1, -2);
        tsp.topMargin = LauncherUi.dp(this, 6);
        card.addView(themeSeg, tsp);

        // 3. Bottom actions row: Reset + Close
        LinearLayout btnRow = new LinearLayout(this);
        btnRow.setOrientation(LinearLayout.HORIZONTAL);
        LauncherUi.Btn resetBtn = LauncherUi.glassBtn(this, L10n.t("Сбросить", "Reset"), v -> {
            touchPad.resetLayout(prefs, true);
            Toast.makeText(this,
                L10n.t("Раскладка сброшена по умолчанию", "Controls reset to default"),
                Toast.LENGTH_SHORT).show();
        });
        LauncherUi.Btn closeBtn = LauncherUi.glassBtn(this, L10n.t("Закрыть", "Close"), v -> hideControlsMenu());
        LinearLayout.LayoutParams bp1 = new LinearLayout.LayoutParams(0, -2, 1f);
        bp1.rightMargin = LauncherUi.dp(this, 8);
        btnRow.addView(resetBtn, bp1);
        btnRow.addView(closeBtn, new LinearLayout.LayoutParams(0, -2, 1f));
        LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(-1, -2);
        rp.topMargin = LauncherUi.dp(this, 12);
        card.addView(btnRow, rp);

        ScrollView scroller = new ScrollView(this);
        scroller.setVerticalScrollBarEnabled(false);
        scroller.addView(card, new FrameLayout.LayoutParams(-1, -2));

        int maxW = Math.min(LauncherUi.dp(this, 360),
            Math.max(LauncherUi.dp(this, 260), getResources().getDisplayMetrics().widthPixels - LauncherUi.dp(this, 48)));
        FrameLayout.LayoutParams cp = new FrameLayout.LayoutParams(maxW, -2, Gravity.CENTER);
        cp.topMargin = LauncherUi.dp(this, 12);
        cp.bottomMargin = LauncherUi.dp(this, 12);
        overlay.addView(scroller, cp);

        controlsMenuOverlay = overlay;
        rootLayout.addView(overlay, new FrameLayout.LayoutParams(-1, -1));
    }

    private void hideControlsMenu() {
        if (controlsMenuOverlay != null && rootLayout != null) {
            rootLayout.removeView(controlsMenuOverlay);
            controlsMenuOverlay = null;
            hideSystemBars();
        }
    }

    private void enterLayoutEditor() {
        if (rootLayout == null || touchPad == null) return;
        if (editBarOverlay != null) {
            rootLayout.removeView(editBarOverlay);
            editBarOverlay = null;
        }
        editBarAtTop = false;

        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        android.graphics.drawable.GradientDrawable bg = new android.graphics.drawable.GradientDrawable();
        bg.setCornerRadius(LauncherUi.dp(this, 16));
        bg.setColor(0xD4101319);
        bg.setStroke(LauncherUi.dp(this, 1), 0x77E89A48);
        bar.setBackground(bg);
        int pH = LauncherUi.dp(this, 8), pV = LauncherUi.dp(this, 6);
        bar.setPadding(pH, pV, pH, pV);
        bar.setClickable(true);

        LauncherUi.Btn flipBtn = makeEditorChip("⇅", 0x26FFFFFF, 0x44FFFFFF, LauncherUi.INK, v -> toggleEditBarPosition());
        bar.addView(flipBtn);

        editSelLabel = LauncherUi.text(this, L10n.t("Перетащите элемент", "Drag any control"), 11.5f, LauncherUi.INK, true);
        editSelLabel.setSingleLine(true);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(-2, -2);
        lp.leftMargin = LauncherUi.dp(this, 8);
        lp.rightMargin = LauncherUi.dp(this, 8);
        bar.addView(editSelLabel, lp);

        LauncherUi.Btn minusBtn = makeEditorChip("−", 0x28FFFFFF, 0x48FFFFFF, LauncherUi.INK, v -> touchPad.adjustSelectedScale(-0.05f));
        LauncherUi.Btn plusBtn  = makeEditorChip("+", 0x28FFFFFF, 0x48FFFFFF, LauncherUi.INK, v -> touchPad.adjustSelectedScale(+0.05f));
        LauncherUi.Btn resetBtn = makeEditorChip(L10n.t("Сброс", "Reset"), 0x24FFFFFF, 0x40FFFFFF, LauncherUi.MUTED,
            v -> touchPad.resetLayout(null, false));
        LauncherUi.Btn cancelBtn = makeEditorChip(L10n.t("Отмена", "Cancel"), 0x28FF5C64, 0x66FF7A80, 0xFFFFD8DA,
            v -> exitLayoutEditor(false));
        LauncherUi.Btn saveBtn = makeEditorChip(L10n.t("Сохранить", "Save"), 0xD8D87220, 0xFFFFC478, 0xFFFFFFFF,
            v -> exitLayoutEditor(true));

        addEditorChip(bar, minusBtn, 4);
        addEditorChip(bar, plusBtn, 6);
        addEditorChip(bar, resetBtn, 8);
        addEditorChip(bar, cancelBtn, 6);
        addEditorChip(bar, saveBtn, 6);

        editBarOverlay = bar;
        rootLayout.addView(bar, makeEditBarParams());
        touchPad.setEditMode(true);
    }

    private LauncherUi.Btn makeEditorChip(String label, int fill, int stroke, int textColor, View.OnClickListener l) {
        LauncherUi.Btn b = LauncherUi.glassBtnTinted(this, label, fill, stroke, textColor, l);
        b.setTextSize(12f);
        b.setPadding(LauncherUi.dp(this, 10), LauncherUi.dp(this, 6),
            LauncherUi.dp(this, 10), LauncherUi.dp(this, 6));
        return b;
    }

    private void addEditorChip(LinearLayout parent, View child, int leftMarginDp) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2);
        p.leftMargin = LauncherUi.dp(this, leftMarginDp);
        parent.addView(child, p);
    }

    private FrameLayout.LayoutParams makeEditBarParams() {
        int grav = (editBarAtTop ? Gravity.TOP : Gravity.BOTTOM) | Gravity.CENTER_HORIZONTAL;
        FrameLayout.LayoutParams p = new FrameLayout.LayoutParams(-2, -2, grav);
        p.topMargin = LauncherUi.dp(this, 10);
        p.bottomMargin = LauncherUi.dp(this, 10);
        return p;
    }

    private void toggleEditBarPosition() {
        if (editBarOverlay == null) return;
        editBarAtTop = !editBarAtTop;
        editBarOverlay.setLayoutParams(makeEditBarParams());
    }

    private void updateEditBarLabel(String label, float scale) {
        if (editSelLabel != null) {
            editSelLabel.setText(label + " · " + Math.round(scale * 100f) + "%");
        }
    }

    private void exitLayoutEditor(boolean save) {
        SharedPreferences prefs = getSharedPreferences("singularity", MODE_PRIVATE);
        if (touchPad != null) {
            if (save) {
                touchPad.saveLayout(prefs);
                Toast.makeText(this, L10n.t("Раскладка сохранена", "Controls layout saved"), Toast.LENGTH_SHORT).show();
            } else {
                touchPad.loadPrefs(prefs);
            }
            touchPad.setEditMode(false);
        }
        if (editBarOverlay != null && rootLayout != null) {
            rootLayout.removeView(editBarOverlay);
            editBarOverlay = null;
        }
        hideSystemBars();
    }

    private void message(String text) {
        status.setText(text);
        status.setVisibility(View.VISIBLE);
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @Override protected void onResume() {
        super.onResume();
        hideSystemBars();
        padPrefs = getSharedPreferences("controllers", MODE_PRIVATE);
        InputManager im = (InputManager) getSystemService(INPUT_SERVICE);
        if (im != null) im.registerInputDeviceListener(inputListener, handler);
        if (started) {
            nativeSetForeground(true);
            updateDevices();
            if (showFps) { handler.removeCallbacks(fpsPoll); handler.post(fpsPoll); }
            handler.removeCallbacks(tempPoll);
            handler.post(tempPoll);
        }
    }

    @Override protected void onPause() {
        InputManager im = (InputManager) getSystemService(INPUT_SERVICE);
        if (im != null) im.unregisterInputDeviceListener(inputListener);
        handler.removeCallbacks(fpsPoll);
        handler.removeCallbacks(tempPoll);
        if (touchPad != null) touchPad.releaseAll();
        if (started) nativeSetForeground(false);
        super.onPause();
    }

    @Override public void surfaceCreated(SurfaceHolder h) { if (started || true) nativeSetSurface(h.getSurface()); }
    @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int ht) { nativeSetSurface(h.getSurface()); }
    @Override public void surfaceDestroyed(SurfaceHolder h) { nativeSetSurface(null); }

    private void updateDevices() {
        boolean hasPad = false;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && Controller.isGamepad(d)) { hasPad = true; break; }
        }
        boolean showTouch = touchMode == 1 || (touchMode == -1 && !hasPad);
        touchPad.setVisibility((showTouch || showFps) ? View.VISIBLE : View.GONE);
    }

    private void releasePad(int deviceId) {
        int idx = padIndex.get(deviceId, -1);
        if (idx >= 0) {
            padIndex.delete(deviceId);
            pads.delete(deviceId);
            padButtons[idx] = 0;
            java.util.Arrays.fill(padAxes[idx], 0);
            sendPad(idx);
        }
    }

    private int slotFor(InputDevice d) {
        int id = d.getId();
        int idx = padIndex.get(id, -1);
        if (idx >= 0) return idx;
        for (int i = 0; i < 4; i++) {
            if (padIndex.indexOfValue(i) < 0) {
                padIndex.put(id, i);
                pads.put(id, Controller.of(d, padPrefs != null ? padPrefs : getSharedPreferences("controllers", MODE_PRIVATE)));
                return i;
            }
        }
        return 0;
    }

    private void sendPad(int i) {
        if (!started) return;
        int b = padButtons[i];
        int lt = padAxes[i][0], rt = padAxes[i][1], lx = padAxes[i][2], ly = padAxes[i][3], rx = padAxes[i][4], ry = padAxes[i][5];
        nativePad(i, true, b, lt, rt, lx, ly, rx, ry);
    }

    private static int xinputBit(int code) {
        switch (code) {
            case KeyEvent.KEYCODE_DPAD_UP: return 0x0001;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x0002;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x0004;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x0008;
            case KeyEvent.KEYCODE_BUTTON_START: return 0x0010;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 0x0020;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 0x0040;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return 0x0080;
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x0100;
            case KeyEvent.KEYCODE_BUTTON_R1: return 0x0200;
            case KeyEvent.KEYCODE_BUTTON_A: return 0x1000;
            case KeyEvent.KEYCODE_BUTTON_B: return 0x2000;
            case KeyEvent.KEYCODE_BUTTON_X: return 0x4000;
            case KeyEvent.KEYCODE_BUTTON_Y: return 0x8000;
            default: return 0;
        }
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        InputDevice d = e.getDevice();
        if (d != null && Controller.isGamepad(d)) {
            int i = slotFor(d);
            Controller c = pads.get(d.getId());
            int code = c != null ? c.remap(e.getKeyCode()) : e.getKeyCode();
            int bit = xinputBit(code);
            if (bit != 0) {
                if (e.getAction() == KeyEvent.ACTION_DOWN) padButtons[i] |= bit;
                else if (e.getAction() == KeyEvent.ACTION_UP) padButtons[i] &= ~bit;
                sendPad(i);
                return true;
            }
        }
        if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && e.getAction() == KeyEvent.ACTION_UP) {
            if (controlsMenuOverlay != null) {
                hideControlsMenu();
                return true;
            }
            if (touchPad != null && touchPad.isEditMode()) {
                exitLayoutEditor(false);
                return true;
            }
            if (started) nativeKey(0x1B, 1, false, true);
            handler.postDelayed(() -> { if (started) nativeKey(0x1B, 1, false, false); }, 50);
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent e) {
        InputDevice d = e.getDevice();
        if (d != null && Controller.isGamepad(d)) {
            int i = slotFor(d);
            padAxes[i][0] = Math.round(Math.max(0f, Math.min(1f, e.getAxisValue(MotionEvent.AXIS_LTRIGGER))) * 255f);
            padAxes[i][1] = Math.round(Math.max(0f, Math.min(1f, e.getAxisValue(MotionEvent.AXIS_RTRIGGER))) * 255f);
            padAxes[i][2] = Math.round(e.getAxisValue(MotionEvent.AXIS_X) * 32767f);
            padAxes[i][3] = Math.round(-e.getAxisValue(MotionEvent.AXIS_Y) * 32767f);
            padAxes[i][4] = Math.round(e.getAxisValue(MotionEvent.AXIS_Z) * 32767f);
            padAxes[i][5] = Math.round(-e.getAxisValue(MotionEvent.AXIS_RZ) * 32767f);
            float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X), hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            padButtons[i] &= ~0x000F;
            if (hy < -0.5f) padButtons[i] |= 1;
            if (hy > 0.5f) padButtons[i] |= 2;
            if (hx < -0.5f) padButtons[i] |= 4;
            if (hx > 0.5f) padButtons[i] |= 8;
            sendPad(i);
            return true;
        }
        return super.dispatchGenericMotionEvent(e);
    }
}
