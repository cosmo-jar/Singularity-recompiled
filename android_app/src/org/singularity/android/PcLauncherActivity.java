package org.singularity.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.Window;
import android.widget.*;
import static org.singularity.android.L10n.t;
import static org.singularity.android.L10n.ta;
import static org.singularity.android.LauncherUi.*;
import java.io.File;
import java.util.*;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Singularity Android Launcher (Portrait, Liquid Glass Singularity theme, auto RU/EN):
 * - Opens vertically (portrait), launches PcGameActivity horizontally (sensorLandscape)
 * - Auto-detects system language (Russian / English)
 * - Auto-checks GitHub releases (cosmo-jar/Singularity-recompiled) on startup & via manual button
 * - Live UE3 Coalesced_*.bin tweaker, Vulkan driver picker, file status & credits footer
 */
public class PcLauncherActivity extends Activity {
    private static final int[] FPS = {30, 60, 90, 120};
    private static final int[] CPUS = {1, 2, 4, 6};
    private static final String[] GPU_KEYS = {
        GpuDriver.MODE_AUTO, GpuDriver.MODE_PANVK, GpuDriver.MODE_PANVK_JM,
        GpuDriver.MODE_TURNIP, GpuDriver.MODE_ALT_ADRENO, GpuDriver.MODE_SYSTEM, GpuDriver.MODE_CUSTOM
    };
    private static final int PICK_FOLDER = 30, PICK_DRIVER = 40, REQ_PERM = 50;

    private String[] pagesLabels() {
        return ta(new String[] {"Главная", "Настройки", "Файлы"},
                  new String[] {"Home", "Settings", "Files"});
    }
    private String[] gfxLabels() {
        return ta(new String[] {"Макс. FPS", "Баланс", "ПК Ультра"},
                  new String[] {"Max FPS", "Balanced", "PC Ultra"});
    }
    private String[] touchLabels() {
        return ta(new String[] {"Авто", "Всегда", "Нет"},
                  new String[] {"Auto", "Always", "Off"});
    }
    private String[] gpuLabels() {
        return ta(new String[] {"Авто", "PanVK", "PanVK-JM", "Turnip", "ALT Adreno", "Систем.", "Свой .zip"},
                  new String[] {"Auto", "PanVK", "PanVK-JM", "Turnip", "ALT Adreno", "System", "Custom .zip"});
    }
    private String[] upscalerLabels() {
        return ta(new String[] {"Выкл", "FSR", "SGSR"},
                  new String[] {"Off", "FSR", "SGSR"});
    }
    private String[] sensLabels() {
        return ta(new String[] {"Низк.", "Средн.", "Высок.", "Макс."},
                  new String[] {"Low", "Med", "High", "Max"});
    }

    private final List<TextView> navTabs = new ArrayList<>();
    private final List<View> pages = new ArrayList<>();

    /* Shared/synced views across tabs */
    private TextView topStatusChip, playMeta, filesText, driverInfo, ue3Status, updateStatusText;
    private LinearLayout permCard, heroChips, ue3Panel;
    private Btn playBtn, ue3ToggleBtn, checkUpdateBtn;
    private LinearLayout homeFpsSeg, setFpsSeg, homeGfxSeg, setGfxSeg;
    private Toggle homeShowFpsToggle, setShowFpsToggle;

    private final Map<String, Toggle> ue3BoolViews = new HashMap<>();
    private final Map<String, LinearLayout> ue3ChoiceViews = new HashMap<>();
    private final ExecutorService bgExec = Executors.newSingleThreadExecutor();
    private final ExecutorService updateExec = Executors.newSingleThreadExecutor();

    private int currentPage;
    private boolean autoUpdateChecked;
    private boolean checkingUpdate;

    SharedPreferences prefs() { return getSharedPreferences("singularity", MODE_PRIVATE); }
    File pcDir() { return new File(getExternalFilesDir(null), "pc"); }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        Window win = getWindow();
        win.setStatusBarColor(Color.TRANSPARENT);
        win.setNavigationBarColor(0xE6070609);
        win.getDecorView().setSystemUiVisibility(
            View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);

        FrameLayout outer = new FrameLayout(this);
        outer.setBackgroundColor(BG);
        outer.addView(new LiquidBackdrop(this), new FrameLayout.LayoutParams(-1, -1));

        LinearLayout shell = new LinearLayout(this);
        shell.setOrientation(LinearLayout.VERTICAL);
        shell.setFitsSystemWindows(true);
        outer.addView(shell, new FrameLayout.LayoutParams(-1, -1));

        /* Compact top Liquid Glass header */
        shell.addView(buildTopBar(), new LinearLayout.LayoutParams(-1, -2));

        /* Main tab content area */
        FrameLayout content = new FrameLayout(this);
        shell.addView(content, new LinearLayout.LayoutParams(-1, 0, 1));
        pages.add(buildHomePage());
        pages.add(buildSettingsPage());
        pages.add(buildFilesPage());
        for (View p : pages) content.addView(p, new FrameLayout.LayoutParams(-1, -1));

        /* Floating Liquid Glass bottom navigation dock */
        shell.addView(buildBottomDock(), new LinearLayout.LayoutParams(-1, -2));

        setContentView(outer);
        showPage(state == null ? 0 : state.getInt("page", 0));
        refresh();

        /* Automatic GitHub release check on every fresh launcher start */
        if (state == null && !autoUpdateChecked) {
            autoUpdateChecked = true;
            triggerUpdateCheck(false);
        }
    }

    @Override protected void onResume() {
        super.onResume();
        refresh();
    }

    @Override protected void onSaveInstanceState(Bundle out) {
        super.onSaveInstanceState(out);
        out.putInt("page", currentPage);
    }

    private View buildTopBar() {
        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(this, 18), dp(this, 12), dp(this, 18), dp(this, 10));

        bar.addView(emblem(this, 36, 10));

        LinearLayout titles = new LinearLayout(this);
        titles.setOrientation(LinearLayout.VERTICAL);
        titles.addView(wordmark(this, 16));
        titles.addView(text(this, "v" + UpdateChecker.currentVersion(this) + " · Katorga-12", 11, MUTED, false));
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(0, -2, 1);
        tp.leftMargin = dp(this, 11);
        bar.addView(titles, tp);

        topStatusChip = chip(this, t("Проверка…", "Checking…"), AMBER);
        bar.addView(topStatusChip);
        return bar;
    }

    private View buildBottomDock() {
        FrameLayout wrap = new FrameLayout(this);
        wrap.setPadding(dp(this, 16), dp(this, 6), dp(this, 16), dp(this, 12));

        LinearLayout dock = new LinearLayout(this);
        dock.setOrientation(LinearLayout.HORIZONTAL);
        dock.setBackground(dockBackground(this));
        int pad = dp(this, 5);
        dock.setPadding(pad, pad, pad, pad);

        navTabs.clear();
        String[] tabNames = pagesLabels();
        for (int i = 0; i < tabNames.length; i++) {
            final int idx = i;
            TextView tab = text(this, tabNames[i], 13.5f, MUTED, true);
            tab.setGravity(Gravity.CENTER);
            tab.setSingleLine(true);
            tab.setPadding(dp(this, 8), dp(this, 10), dp(this, 8), dp(this, 10));
            tab.setClickable(true);
            tab.setFocusable(true);
            tab.setOnClickListener(v -> showPage(idx));
            navTabs.add(tab);
            dock.addView(tab, new LinearLayout.LayoutParams(0, -2, 1));
        }
        wrap.addView(dock, new FrameLayout.LayoutParams(-1, -2));
        return wrap;
    }

    private void showPage(int i) {
        currentPage = i;
        for (int k = 0; k < pages.size(); k++) {
            pages.get(k).setVisibility(k == i ? View.VISIBLE : View.GONE);
            TextView tab = navTabs.get(k);
            if (k == i) {
                GradientDrawable active = new GradientDrawable(
                    GradientDrawable.Orientation.TL_BR, new int[] {0x44FF8A22, 0x33D93B14});
                active.setCornerRadius(dp(this, 20));
                active.setStroke(dp(this, 1), 0x80FF9E44);
                tab.setBackground(active);
                tab.setTextColor(0xFFFFF5E8);
            } else {
                tab.setBackground(null);
                tab.setTextColor(MUTED);
            }
        }
        refresh();
    }

    private ScrollView wrapScroll(View body) {
        ScrollView sv = new ScrollView(this);
        sv.setOverScrollMode(View.OVER_SCROLL_NEVER);
        sv.setVerticalScrollBarEnabled(false);
        sv.addView(body, new FrameLayout.LayoutParams(-1, -2));
        return sv;
    }

    private LinearLayout pageColumn() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(this, 16), dp(this, 6), dp(this, 16), dp(this, 18));
        return c;
    }

    private LinearLayout.LayoutParams gap(int topDp) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-1, -2);
        p.topMargin = dp(this, topDp);
        return p;
    }

    private View label(String title, String sub) {
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.addView(text(this, title, 14.5f, INK, true));
        if (sub != null && !sub.isEmpty()) {
            TextView s = text(this, sub, 12, MUTED, false);
            LinearLayout.LayoutParams sp = new LinearLayout.LayoutParams(-1, -2);
            sp.topMargin = dp(this, 2);
            l.addView(s, sp);
        }
        return l;
    }

    /* ============================== TAB 1: HOME ============================== */
    private View buildHomePage() {
        LinearLayout c = pageColumn();

        /* 1. Storage permission warning glass card (hidden once granted) */
        permCard = glassCard(this, true);
        permCard.addView(kicker(this, t("ТРЕБУЕТСЯ ДОСТУП К ПАМЯТИ", "STORAGE ACCESS REQUIRED")));
        permCard.addView(text(this,
            t("Выдайте доступ ко всем файлам, чтобы лаунчер смог прочитать /sdcard/Games/Singularity.",
              "Grant All Files access so the launcher can read /sdcard/Games/Singularity."),
            13, INK, false), gap(6));
        permCard.addView(glassBtnTinted(this,
            t("Разрешить доступ к файлам", "Grant File Access"),
            0x38FF5C64, 0x88FF7A80, 0xFFFFFFFF,
            v -> requestStoragePermission()), gap(12));
        c.addView(permCard, gap(4));

        /* 2. Hero Singularity Liquid Glass Card */
        LinearLayout hero = glassCard(this, true);

        LinearLayout heroHead = new LinearLayout(this);
        heroHead.setOrientation(LinearLayout.HORIZONTAL);
        heroHead.setGravity(Gravity.CENTER_VERTICAL);
        heroHead.addView(emblem(this, 64, 16));

        LinearLayout heroInfo = new LinearLayout(this);
        heroInfo.setOrientation(LinearLayout.VERTICAL);
        heroInfo.addView(kicker(this, "ARM64 · UE3 + DXVK"));
        TextView hTitle = text(this, "Singularity", 24, INK, false);
        hTitle.setTypeface(BOLD);
        heroInfo.addView(hTitle, gap(2));
        heroInfo.addView(text(this, t("2010 · Порт для Android", "2010 · Android Port"), 12.5f, MUTED, false), gap(1));
        LinearLayout.LayoutParams hip = new LinearLayout.LayoutParams(0, -2, 1);
        hip.leftMargin = dp(this, 14);
        heroHead.addView(heroInfo, hip);
        hero.addView(heroHead);

        /* Status chips row */
        HorizontalScrollView chipScroll = new HorizontalScrollView(this);
        chipScroll.setHorizontalScrollBarEnabled(false);
        heroChips = new LinearLayout(this);
        heroChips.setOrientation(LinearLayout.HORIZONTAL);
        chipScroll.addView(heroChips);
        hero.addView(chipScroll, gap(14));

        playMeta = text(this, "", 12.5f, MUTED, false);
        hero.addView(playMeta, gap(10));

        /* Full-width primary Play button */
        playBtn = cta(this, t("▶   ИГРАТЬ", "▶   PLAY"), v -> launchGame());
        hero.addView(playBtn, gap(16));

        /* Secondary quick action row */
        LinearLayout secRow = new LinearLayout(this);
        secRow.setOrientation(LinearLayout.HORIZONTAL);
        Btn pickBtn = glassBtn(this, t("Папка игры…", "Game folder…"), v -> pickGameFolder());
        Btn cfgBtn  = glassBtn(this, t("Настройки", "Settings"), v -> showPage(1));
        LinearLayout.LayoutParams p1 = new LinearLayout.LayoutParams(0, -2, 1);
        p1.rightMargin = dp(this, 8);
        secRow.addView(pickBtn, p1);
        secRow.addView(cfgBtn, new LinearLayout.LayoutParams(0, -2, 1));
        hero.addView(secRow, gap(10));

        c.addView(hero, gap(8));

        /* 3. Quick Controls Glass Card (synced with Settings tab) */
        LinearLayout quick = glassCard(this, false);
        quick.addView(kicker(this, t("БЫСТРЫЕ ПАРАМЕТРЫ", "QUICK SETTINGS")));

        LinearLayout[] hf = new LinearLayout[1];
        quick.addView(rowStacked(this,
            label(t("Лимит FPS", "FPS Limit"),
                  t("60 — плавно и прохладнее, 30 — минимум нагрева", "60 — smooth & cool, 30 — lowest heat")),
            segments(this, fpsLabels(), fpsIndex(), false, i -> {
                prefs().edit().putInt("fps", FPS[i]).apply();
                syncQuickAndSettings();
                refresh();
            }, hf), true), gap(4));
        homeFpsSeg = hf[0];

        LinearLayout[] hg = new LinearLayout[1];
        quick.addView(rowStacked(this,
            label(t("Пресет графики UE3", "UE3 Graphics Preset"),
                  t("Макс. FPS — рекомендовано для стабильных 60 FPS", "Max FPS — recommended for steady 60 FPS")),
            segments(this, gfxLabels(), prefs().getInt("gfxPreset", 0), false, i -> {
                Ue3GfxConfig.applyPresetToPrefs(prefs(), i);
                syncQuickAndSettings();
                syncUe3PanelControls();
                applyUe3Now();
                refresh();
            }, hg), true));
        homeGfxSeg = hg[0];

        homeShowFpsToggle = new Toggle(this, prefs().getBoolean("showFps", true), on -> {
            prefs().edit().putBoolean("showFps", on).apply();
            syncQuickAndSettings();
        });
        quick.addView(row(this,
            label(t("Счётчик FPS в игре", "In-Game FPS Overlay"),
                  t("FPS, время кадра и активный драйвер", "FPS, frame time & active Vulkan driver")),
            homeShowFpsToggle, false));

        c.addView(quick, gap(12));

        /* 4. Updates & Author Credits Glass Card (prominent at bottom) */
        LinearLayout footer = glassCard(this, false);
        footer.addView(kicker(this, t("ОБНОВЛЕНИЯ И О ПРОЕКТЕ", "UPDATES & ABOUT")));

        updateStatusText = text(this, t("Репозиторий: ", "Repository: ") + UpdateChecker.GITHUB_REPO, 12.5f, MUTED, false);
        footer.addView(updateStatusText, gap(6));

        checkUpdateBtn = glassBtnTinted(this,
            t("⟳  Проверить обновления", "⟳  Check for Updates"),
            0x263ADAE8, 0x663ADAE8, 0xFFE6FAFC,
            v -> triggerUpdateCheck(true));
        footer.addView(checkUpdateBtn, gap(10));

        /* Subtle hairline divider before credits */
        View div = new View(this);
        div.setBackgroundColor(HAIRLINE);
        LinearLayout.LayoutParams dpDiv = new LinearLayout.LayoutParams(-1, dp(this, 1));
        dpDiv.topMargin = dp(this, 14);
        dpDiv.bottomMargin = dp(this, 12);
        footer.addView(div, dpDiv);

        LinearLayout creditRow = new LinearLayout(this);
        creditRow.setOrientation(LinearLayout.HORIZONTAL);
        creditRow.setGravity(Gravity.CENTER_VERTICAL);

        LinearLayout creditLeft = new LinearLayout(this);
        creditLeft.setOrientation(LinearLayout.VERTICAL);
        creditLeft.addView(text(this, t("Автор: cosmo-jar", "Author: cosmo-jar"), 13.5f, INK, true));
        creditLeft.addView(text(this,
            t("Версия APK: ", "APK Version: ") + UpdateChecker.currentVersion(this)
            + " · " + Build.MANUFACTURER + " " + Build.MODEL + " (Android " + Build.VERSION.RELEASE + ")",
            11.5f, MUTED, false), gap(2));
        creditRow.addView(creditLeft, new LinearLayout.LayoutParams(0, -2, 1));

        Btn ghBtn = glassBtn(this, "GitHub ↗", v -> openUrl(UpdateChecker.REPO_URL));
        creditRow.addView(ghBtn);
        footer.addView(creditRow);

        c.addView(footer, gap(12));
        return wrapScroll(c);
    }

    /* ============================== TAB 2: SETTINGS ============================== */
    private View buildSettingsPage() {
        LinearLayout c = pageColumn();

        /* Card 1: UE3 Graphics & Performance (Resolution Scale REMOVED — fixed 992x472!) */
        LinearLayout gfx = glassCard(this, false);
        gfx.addView(kicker(this, t("ГРАФИКА И ПРОИЗВОДИТЕЛЬНОСТЬ", "GRAPHICS & PERFORMANCE")));

        LinearLayout[] sg = new LinearLayout[1];
        gfx.addView(rowStacked(this,
            label(t("Пресет графики UE3", "UE3 Graphics Preset"),
                  t("Макс. FPS отключает тяжёлые тени и пост-эффекты ПК", "Max FPS disables heavy PC shadows & post-FX")),
            segments(this, gfxLabels(), prefs().getInt("gfxPreset", 0), false, i -> {
                Ue3GfxConfig.applyPresetToPrefs(prefs(), i);
                syncQuickAndSettings();
                syncUe3PanelControls();
                applyUe3Now();
                refresh();
            }, sg), true), gap(4));
        setGfxSeg = sg[0];

        ue3ToggleBtn = glassBtnTinted(this, t("Параметры ▾", "Tweaks ▾"), 0x26FF8620, 0x66FF9E44, AMBER_HOT, v -> {
            if (ue3Panel == null) return;
            boolean open = ue3Panel.getVisibility() != View.VISIBLE;
            ue3Panel.setVisibility(open ? View.VISIBLE : View.GONE);
            ue3ToggleBtn.setText(open ? t("Параметры ▴", "Tweaks ▴") : t("Параметры ▾", "Tweaks ▾"));
        });
        gfx.addView(row(this,
            label(t("Тонкая настройка UE3", "Advanced UE3 Tweaks"),
                  t("Тени, туман, эффекты, PhysX — сразу в Coalesced", "Shadows, fog, post-FX, PhysX — live Coalesced patch")),
            ue3ToggleBtn, true));

        ue3Panel = buildUe3ManualPanel();
        ue3Panel.setVisibility(View.GONE);
        gfx.addView(ue3Panel, gap(8));

        gfx.addView(rowStacked(this,
            label(t("Апскейлер", "Upscaler"),
                  t("Сглаживание при выводе на экран (по умолчанию выкл.)", "Display output upscaling filter (off by default)")),
            segments(this, upscalerLabels(), prefs().getInt("upscaler", 0), false,
                i -> prefs().edit().putInt("upscaler", i).apply(), null), true));

        LinearLayout[] sf = new LinearLayout[1];
        gfx.addView(rowStacked(this,
            label(t("Лимит FPS", "FPS Limit"),
                  t("60 — оптимально по нагреву и плавности", "60 — best balance of smoothness & thermals")),
            segments(this, fpsLabels(), fpsIndex(), false, i -> {
                prefs().edit().putInt("fps", FPS[i]).apply();
                syncQuickAndSettings();
                refresh();
            }, sf), true));
        setFpsSeg = sf[0];

        String[] cpuNames = new String[CPUS.length];
        for (int i = 0; i < CPUS.length; i++) cpuNames[i] = String.valueOf(CPUS[i]);
        int cpuIdx = 2;
        for (int i = 0; i < CPUS.length; i++) if (CPUS[i] == prefs().getInt("cpus", 4)) cpuIdx = i;
        gfx.addView(rowStacked(this,
            label(t("Потоки CPU", "CPU Threads"),
                  t("Рекомендуется 4 (большие ядра; 6 уводит на малые)", "Recommended 4 (big cores; 6 spills onto small cores)")),
            segments(this, cpuNames, cpuIdx, false, i -> prefs().edit().putInt("cpus", CPUS[i]).apply(), null), true));

        setShowFpsToggle = new Toggle(this, prefs().getBoolean("showFps", true), on -> {
            prefs().edit().putBoolean("showFps", on).apply();
            syncQuickAndSettings();
        });
        gfx.addView(row(this,
            label(t("Счётчик FPS", "FPS Counter"),
                  t("FPS, время кадра (ms), разрешение и драйвер", "FPS, frame time (ms), resolution & driver")),
            setShowFpsToggle, true));

        gfx.addView(row(this,
            label(t("Быстрые Occlusion + Event (PanVK)", "Fast Occlusion + Event (PanVK)"),
                  t("Убирает GPU-простои и вылеты на Mali", "Eliminates GPU stalls & crashes on Mali")),
            new Toggle(this, prefs().getBoolean("fastOcc", true),
                on -> prefs().edit().putBoolean("fastOcc", on).apply()), false));

        c.addView(gfx, gap(6));

        /* Card 2: Vulkan GPU Driver */
        LinearLayout drv = glassCard(this, false);
        drv.addView(kicker(this, t("ДРАЙВЕР ГРАФИКИ (VULKAN)", "GRAPHICS DRIVER (VULKAN)")));

        driverInfo = text(this, "", 13, CYAN, true);
        drv.addView(driverInfo, gap(6));

        String curMode = GpuDriver.selectedMode(prefs());
        int gpuIdx = 0;
        for (int i = 0; i < GPU_KEYS.length; i++) if (GPU_KEYS[i].equals(curMode)) gpuIdx = i;
        drv.addView(rowStacked(this,
            label(t("Выбор драйвера", "Driver Selection"),
                  t("Авто: PanVK на Mali, Turnip на Adreno · ALT Adreno: Qualcomm 840 (Vulkan 1.4)",
                    "Auto: PanVK on Mali, Turnip on Adreno · ALT Adreno: Qualcomm 840 (Vulkan 1.4)")),
            segments(this, gpuLabels(), gpuIdx, true, i -> {
                prefs().edit().putString("gpuMode", GPU_KEYS[i]).apply();
                refresh();
            }, null), true));

        drv.addView(row(this,
            label(t("Свой драйвер AdrenoTools (.zip)", "Custom AdrenoTools Driver (.zip)"),
                  t("Импорт стороннего драйвера Vulkan", "Import third-party Vulkan driver package")),
            glassBtn(this, t("Импорт .zip…", "Import .zip…"), v -> pickDriver()), true));

        drv.addView(row(this,
            label("TU_DEBUG=sysmem",
                  t("Для Adreno 8xx / проблем с тайловым рендером", "For Adreno 8xx / tiled rendering issues")),
            new Toggle(this, prefs().getBoolean("gpuDriverSysmem", false),
                on -> prefs().edit().putBoolean("gpuDriverSysmem", on).apply()), true));

        drv.addView(row(this,
            label("MESA_GRALLOC_LINEAR",
                  t("Вкл только если свой PanVK просит линейный буфер", "Enable only if a custom PanVK requires linear gralloc")),
            new Toggle(this, prefs().getBoolean("customGrallocLinear", false),
                on -> prefs().edit().putBoolean("customGrallocLinear", on).apply()), false));

        c.addView(drv, gap(12));

        /* Card 3: Controls & Diagnostics */
        LinearLayout ctrl = glassCard(this, false);
        ctrl.addView(kicker(this, t("УПРАВЛЕНИЕ И ДИАГНОСТИКА", "CONTROLS & DIAGNOSTICS")));

        ctrl.addView(rowStacked(this,
            label(t("Сенсорное управление", "Touch Controls"),
                  t("Удерживайте МЕНЮ (Esc) в игре, чтобы настроить кнопки", "Hold MENU (Esc) in-game to customize buttons & colors")),
            segments(this, touchLabels(), prefs().getInt("touch", 0), false,
                i -> prefs().edit().putInt("touch", i).apply(), null), true), gap(4));

        ctrl.addView(rowStacked(this,
            label(t("Чувствительность обзора", "Look Sensitivity"),
                  t("Скорость свободного поворота камеры пальцем", "Touch camera look speed")),
            segments(this, sensLabels(), prefs().getInt("lookSens", 1), false,
                i -> prefs().edit().putInt("lookSens", i).apply(), null), true));

        ctrl.addView(row(this,
            label(t("Профайлер HLE в лог", "HLE Profiler Logging"),
                  t("Только для отладки (снижает FPS)", "Diagnostics only (reduces FPS)")),
            new Toggle(this, prefs().getBoolean("hleDiag", false),
                on -> prefs().edit().putBoolean("hleDiag", on).apply()), true));

        ctrl.addView(row(this,
            label(t("Логи запуска", "Session Logs"),
                  t("Сохраняются в <папка игры>/last_log.txt", "Saved to <game folder>/last_log.txt")),
            glassBtn(this, t("Отправить логи…", "Export Logs…"), this::sendLogs), false));

        c.addView(ctrl, gap(12));
        return wrapScroll(c);
    }

    private LinearLayout buildUe3ManualPanel() {
        LinearLayout box = subGlass(this);

        LinearLayout hdr = new LinearLayout(this);
        hdr.setOrientation(LinearLayout.HORIZONTAL);
        hdr.setGravity(Gravity.CENTER_VERTICAL);
        ue3Status = text(this, t("Изменения сразу пишутся в Coalesced_*.bin", "Changes are written live to Coalesced_*.bin"), 12, MUTED, false);
        hdr.addView(ue3Status, new LinearLayout.LayoutParams(0, -2, 1));
        hdr.addView(glassBtn(this, t("Сброс", "Reset"), v -> {
            Ue3GfxConfig.applyPresetToPrefs(prefs(), prefs().getInt("gfxPreset", 0));
            syncUe3PanelControls();
            applyUe3Now();
        }));
        box.addView(hdr, gap(4));

        ue3BoolViews.clear();
        for (Ue3GfxConfig.BoolParam p : Ue3GfxConfig.BOOL_PARAMS) {
            Toggle tgl = new Toggle(this, Ue3GfxConfig.getBool(prefs(), p), on -> {
                prefs().edit().putBoolean(Ue3GfxConfig.PREF_PREFIX + p.id, on).apply();
                applyUe3Now();
            });
            ue3BoolViews.put(p.id, tgl);
            box.addView(row(this, label(p.title, p.desc()), tgl, true));
        }

        ue3ChoiceViews.clear();
        for (int idx = 0; idx < Ue3GfxConfig.CHOICE_PARAMS.length; idx++) {
            Ue3GfxConfig.ChoiceParam p = Ue3GfxConfig.CHOICE_PARAMS[idx];
            LinearLayout[] inner = new LinearLayout[1];
            View seg = segments(this, p.labels, Ue3GfxConfig.getChoiceIdx(prefs(), p), false, choice -> {
                prefs().edit().putInt(Ue3GfxConfig.PREF_PREFIX + p.id, choice).apply();
                applyUe3Now();
            }, inner);
            ue3ChoiceViews.put(p.id, inner[0]);
            box.addView(rowStacked(this, label(p.title(), p.desc()), seg, idx < Ue3GfxConfig.CHOICE_PARAMS.length - 1));
        }
        return box;
    }

    /* ============================== TAB 3: FILES ============================== */
    private View buildFilesPage() {
        LinearLayout c = pageColumn();

        LinearLayout card = glassCard(this, false);
        card.addView(kicker(this, t("СОСТОЯНИЕ ФАЙЛОВ ИГРЫ", "GAME FILES STATUS")));
        filesText = text(this, "", 13, INK, false);
        filesText.setLineSpacing(dp(this, 4), 1f);
        card.addView(filesText, gap(10));

        card.addView(cta(this, t("Выбрать папку игры…", "Choose Game Folder…"), v -> pickGameFolder()), gap(16));

        LinearLayout rowBtns = new LinearLayout(this);
        rowBtns.setOrientation(LinearLayout.HORIZONTAL);
        Btn manual = glassBtn(this, t("Ввести путь", "Enter Path"), v -> editPathDialog());
        Btn rescan = glassBtn(this, t("Автопоиск", "Auto-Detect"), v -> {
            prefs().edit().remove(SingularityPaths.PREF_GAME_DIR).apply();
            refresh();
        });
        LinearLayout.LayoutParams lp1 = new LinearLayout.LayoutParams(0, -2, 1);
        lp1.rightMargin = dp(this, 8);
        rowBtns.addView(manual, lp1);
        rowBtns.addView(rescan, new LinearLayout.LayoutParams(0, -2, 1));
        card.addView(rowBtns, gap(10));

        card.addView(text(this,
            t("Скопируйте с ПК папки Binaries и RvGame в /sdcard/Games/Singularity (или выберите любую другую папку выше). В APK ресурсы игры не входят.",
              "Copy the Binaries and RvGame folders from your PC copy into /sdcard/Games/Singularity (or pick any folder above). No game assets are bundled in this APK."),
            12, MUTED, false), gap(14));

        c.addView(card, gap(6));
        return wrapScroll(c);
    }

    /* ============================== UPDATE CHECKER ============================== */
    private void triggerUpdateCheck(boolean manual) {
        if (checkingUpdate) return;
        checkingUpdate = true;
        if (manual) {
            if (checkUpdateBtn != null) {
                checkUpdateBtn.setEnabled(false);
                checkUpdateBtn.setText(t("⟳  Проверяю GitHub…", "⟳  Checking GitHub…"));
            }
            if (updateStatusText != null) {
                updateStatusText.setTextColor(CYAN);
                updateStatusText.setText(t("Подключаюсь к github.com/", "Connecting to github.com/") + UpdateChecker.GITHUB_REPO + "…");
            }
        }
        updateExec.execute(() -> {
            UpdateChecker.Result res = UpdateChecker.checkNow(this);
            runOnUiThread(() -> {
                checkingUpdate = false;
                if (checkUpdateBtn != null) {
                    checkUpdateBtn.setEnabled(true);
                    checkUpdateBtn.setText(t("⟳  Проверить обновления", "⟳  Check for Updates"));
                }
                handleUpdateResult(res, manual);
            });
        });
    }

    private void handleUpdateResult(UpdateChecker.Result res, boolean manual) {
        if (isFinishing() || isDestroyed()) return;
        switch (res.status) {
            case UPDATE_AVAILABLE:
                if (updateStatusText != null) {
                    updateStatusText.setTextColor(AMBER_HOT);
                    updateStatusText.setText(t("Доступна новая версия: ", "Update available: ") + res.remoteVersion
                        + t(" (установлена ", " (installed ") + res.currentVersion + ")");
                }
                showUpdateDialog(res);
                break;
            case UP_TO_DATE:
                if (updateStatusText != null) {
                    updateStatusText.setTextColor(OK);
                    updateStatusText.setText(t("✓ Установлена последняя версия (", "✓ You're on the latest version (") + res.currentVersion + ")");
                }
                if (manual) {
                    Toast.makeText(this, t("Установлена последняя версия (", "Already on the latest version (") + res.currentVersion + ")", Toast.LENGTH_SHORT).show();
                }
                break;
            case NO_RELEASES:
                if (updateStatusText != null) {
                    updateStatusText.setTextColor(MUTED);
                    updateStatusText.setText(t("Версия ", "Version ") + res.currentVersion + t(" · релизов на GitHub пока нет", " · no GitHub releases yet"));
                }
                if (manual) {
                    Toast.makeText(this, t("На GitHub пока нет опубликованных релизов", "No published releases on GitHub yet"), Toast.LENGTH_SHORT).show();
                }
                break;
            default:
                if (updateStatusText != null) {
                    updateStatusText.setTextColor(manual ? RED : MUTED);
                    updateStatusText.setText(manual
                        ? t("Не удалось проверить обновления (", "Update check failed (") + res.errorMessage + ")"
                        : t("Репозиторий: ", "Repository: ") + UpdateChecker.GITHUB_REPO);
                }
                if (manual) {
                    Toast.makeText(this, t("Ошибка проверки: ", "Update check error: ") + res.errorMessage, Toast.LENGTH_SHORT).show();
                }
                break;
        }
    }

    private void showUpdateDialog(UpdateChecker.Result res) {
        LinearLayout box = glassCard(this, true);
        box.setPadding(dp(this, 20), dp(this, 20), dp(this, 20), dp(this, 18));

        box.addView(kicker(this, t("ДОСТУПНО ОБНОВЛЕНИЕ", "UPDATE AVAILABLE")));
        TextView title = text(this, "Singularity " + res.remoteVersion, 21, INK, false);
        title.setTypeface(BOLD);
        box.addView(title, gap(4));

        box.addView(text(this,
            t("Установлена: v", "Installed: v") + res.currentVersion + t("   →   Новая: ", "   →   Latest: ") + res.remoteVersion,
            13, AMBER_HOT, true), gap(6));

        box.addView(text(this,
            t("Если игра у вас уже работает стабильно, обновление не требуется.",
              "If the game already runs stably on your device, updating is not required."),
            12.5f, CYAN, false), gap(6));

        if (res.changelog != null && !res.changelog.isEmpty()) {
            LinearLayout notesBox = subGlass(this);
            notesBox.addView(text(this, res.changelog, 12.5f, INK, false));
            box.addView(notesBox, gap(12));
        } else {
            box.addView(text(this,
                t("Вышел новый релиз на GitHub (", "A new release is available on GitHub (") + UpdateChecker.GITHUB_REPO + ").",
                13, MUTED, false), gap(10));
        }

        final AlertDialog dlg = new AlertDialog.Builder(this).setView(box).setCancelable(true).create();
        if (dlg.getWindow() != null) {
            dlg.getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(Color.TRANSPARENT));
        }

        LinearLayout btns = new LinearLayout(this);
        btns.setOrientation(LinearLayout.HORIZONTAL);
        Btn cancelBtn = glassBtn(this, t("Отмена", "Cancel"), v -> dlg.dismiss());
        Btn updBtn = cta(this, t("Обновить", "Update"), v -> {
            dlg.dismiss();
            openUrl(res.downloadUrl);
        });
        LinearLayout.LayoutParams cp = new LinearLayout.LayoutParams(0, -2, 1);
        cp.rightMargin = dp(this, 10);
        btns.addView(cancelBtn, cp);
        btns.addView(updBtn, new LinearLayout.LayoutParams(0, -2, 1.3f));
        box.addView(btns, gap(16));

        dlg.show();
    }

    private void openUrl(String url) {
        try {
            startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
        } catch (Throwable e) {
            Toast.makeText(this, t("Не удалось открыть ссылку: ", "Unable to open URL: ") + url, Toast.LENGTH_LONG).show();
        }
    }

    /* ============================== SYNC & HELPERS ============================== */
    private String[] fpsLabels() {
        String[] s = new String[FPS.length];
        for (int i = 0; i < FPS.length; i++) s[i] = String.valueOf(FPS[i]);
        return s;
    }

    private int fpsIndex() {
        int cur = prefs().getInt("fps", 60);
        for (int i = 0; i < FPS.length; i++) if (FPS[i] == cur) return i;
        return 1;
    }

    private void syncQuickAndSettings() {
        int fi = fpsIndex();
        selectSegment(this, homeFpsSeg, fi);
        selectSegment(this, setFpsSeg, fi);
        int gi = prefs().getInt("gfxPreset", 0);
        selectSegment(this, homeGfxSeg, gi);
        selectSegment(this, setGfxSeg, gi);
        boolean sf = prefs().getBoolean("showFps", true);
        if (homeShowFpsToggle != null) homeShowFpsToggle.setChecked(sf);
        if (setShowFpsToggle != null) setShowFpsToggle.setChecked(sf);
    }

    private void syncUe3PanelControls() {
        SharedPreferences p = prefs();
        for (Ue3GfxConfig.BoolParam bp : Ue3GfxConfig.BOOL_PARAMS) {
            Toggle tgl = ue3BoolViews.get(bp.id);
            if (tgl != null) tgl.setChecked(Ue3GfxConfig.getBool(p, bp));
        }
        for (Ue3GfxConfig.ChoiceParam cp : Ue3GfxConfig.CHOICE_PARAMS) {
            LinearLayout seg = ue3ChoiceViews.get(cp.id);
            if (seg != null) selectSegment(this, seg, Ue3GfxConfig.getChoiceIdx(p, cp));
        }
    }

    private void applyUe3Now() {
        final String spec = Ue3GfxConfig.buildSpec(prefs());
        final File gameDir = SingularityPaths.resolveGameDir(prefs());
        final File userDir = new File(pcDir(), "user");
        if (ue3Status != null) {
            ue3Status.setTextColor(MUTED);
            ue3Status.setText(t("Применение…", "Applying…"));
        }
        bgExec.execute(() -> {
            userDir.mkdirs();
            Ue3GfxConfig.PatchResult res = Ue3GfxConfig.patchCoalescedBins(gameDir, userDir, spec);
            runOnUiThread(() -> {
                if (ue3Status == null) return;
                if (res.filesPatched > 0) {
                    ue3Status.setTextColor(OK);
                    ue3Status.setText(t("✓ Применено (", "✓ Applied (") + res.keysPatched + t(" пар.) → ", " keys) → ") + res.lastFile);
                } else {
                    ue3Status.setTextColor(MUTED);
                    ue3Status.setText(t("Сохранено (применится при запуске игры)", "Saved (will apply on game launch)"));
                }
            });
        });
    }

    private void requestStoragePermission() {
        if (Build.VERSION.SDK_INT >= 30) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                    Uri.parse("package:" + getPackageName())));
            } catch (Exception e) {
                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
            }
        } else {
            requestPermissions(new String[] {
                android.Manifest.permission.READ_EXTERNAL_STORAGE,
                android.Manifest.permission.WRITE_EXTERNAL_STORAGE
            }, REQ_PERM);
        }
    }

    private void pickGameFolder() {
        if (!SingularityPaths.hasStoragePermission(this)) {
            Toast.makeText(this, t("Сначала выдайте доступ к файлам", "Grant storage access first"), Toast.LENGTH_SHORT).show();
            requestStoragePermission();
            return;
        }
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_FOLDER);
    }

    private void editPathDialog() {
        EditText et = new EditText(this);
        et.setText(SingularityPaths.resolveGameDir(prefs()).getAbsolutePath());
        et.setTextColor(INK);
        new AlertDialog.Builder(this)
            .setTitle(t("Путь к папке Singularity", "Singularity Folder Path"))
            .setView(et)
            .setPositiveButton(t("Сохранить", "Save"), (d, w) -> {
                String p = et.getText().toString().trim();
                if (!p.isEmpty()) {
                    prefs().edit().putString(SingularityPaths.PREF_GAME_DIR, p).apply();
                    refresh();
                }
            })
            .setNegativeButton(t("Отмена", "Cancel"), null)
            .show();
    }

    private void pickDriver() {
        Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        startActivityForResult(pick, PICK_DRIVER);
    }

    @Override protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (res != RESULT_OK || data == null || data.getData() == null) return;
        if (req == PICK_FOLDER) {
            String path = SingularityPaths.treeUriToPath(data.getData());
            if (path != null) {
                prefs().edit().putString(SingularityPaths.PREF_GAME_DIR, path).apply();
                Toast.makeText(this, t("Папка: ", "Folder: ") + path, Toast.LENGTH_SHORT).show();
            } else {
                Toast.makeText(this, t("Не удалось определить путь — введите его вручную", "Could not resolve path — enter it manually"), Toast.LENGTH_LONG).show();
            }
            refresh();
        } else if (req == PICK_DRIVER) {
            try {
                GpuDriver.Info info = GpuDriver.installZip(this, prefs(), data.getData());
                Toast.makeText(this, t("Установлен: ", "Installed: ") + (info != null ? info.name : "OK"), Toast.LENGTH_SHORT).show();
            } catch (Exception e) {
                Toast.makeText(this, t("Ошибка драйвера: ", "Driver error: ") + e.getMessage(), Toast.LENGTH_LONG).show();
            }
            refresh();
        }
    }

    private void launchGame() {
        File gameDir = SingularityPaths.resolveGameDir(prefs());
        if (!SingularityPaths.isValidGameDir(gameDir)) {
            Toast.makeText(this, t("Не найдены Binaries/Singularity.exe и RvGame в ", "Binaries/Singularity.exe and RvGame not found in ") + gameDir, Toast.LENGTH_LONG).show();
            showPage(2);
            return;
        }
        Intent i = new Intent(this, PcGameActivity.class);
        i.putExtra("gameDir", gameDir.getAbsolutePath());
        startActivity(i);
    }

    private void sendLogs(View button) {
        button.setEnabled(false);
        Toast.makeText(this, t("Собираю логи…", "Collecting logs…"), Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            try {
                File zip = SessionLog.bundlePc(this, pcDir(), new TreeMap<>(prefs().getAll()).toString());
                SessionLog.saveToDownloads(this, zip);
                runOnUiThread(() -> {
                    button.setEnabled(true);
                    SessionLog.share(this, zip);
                });
            } catch (Exception e) {
                runOnUiThread(() -> {
                    button.setEnabled(true);
                    Toast.makeText(this, t("Ошибка логов: ", "Log export error: ") + e.getMessage(), Toast.LENGTH_LONG).show();
                });
            }
        }, "pc-logs").start();
    }

    private static String mark(boolean ok) { return ok ? "✓  " : "✗  "; }

    private void refresh() {
        boolean hasPerm = SingularityPaths.hasStoragePermission(this);
        File gameDir = SingularityPaths.resolveGameDir(prefs());
        boolean gameOk = hasPerm && SingularityPaths.isValidGameDir(gameDir);
        File lib = new File(getApplicationInfo().nativeLibraryDir);
        boolean libOk = new File(lib, "libmepc.so").isFile() && new File(lib, "libdxvk_d3d9.so").isFile();
        GpuDriver.Info gpu = GpuDriver.resolve(this, prefs());
        boolean ready = gameOk && libOk;

        if (permCard != null) permCard.setVisibility(hasPerm ? View.GONE : View.VISIBLE);
        if (playBtn != null) playBtn.setEnabled(ready);

        if (topStatusChip != null) {
            String st = ready ? t("Готово", "Ready") : (!hasPerm ? t("Нет доступа", "No Access") : t("Нет файлов", "No Files"));
            int col = ready ? OK : (!hasPerm ? RED : AMBER);
            android.text.SpannableString sp = new android.text.SpannableString("●  " + st);
            sp.setSpan(new android.text.style.ForegroundColorSpan(col), 0, 1, 0);
            topStatusChip.setText(sp);
        }

        if (heroChips != null) {
            heroChips.removeAllViews();
            LinearLayout.LayoutParams cp = new LinearLayout.LayoutParams(-2, -2);
            cp.rightMargin = dp(this, 8);
            heroChips.addView(chip(this, gpu.id.toUpperCase(Locale.ROOT), CYAN), cp);
            heroChips.addView(chip(this, prefs().getInt("fps", 60) + " FPS", AMBER), cp);
            String[] gl = gfxLabels();
            int gp = Math.max(0, Math.min(gl.length - 1, prefs().getInt("gfxPreset", 0)));
            heroChips.addView(chip(this, gl[gp], OK));
        }

        if (driverInfo != null) {
            driverInfo.setText(t("Активный драйвер: ", "Active driver: ") + gpu.name
                + (GpuDriver.panvkSupported(this) ? "  · Mali /dev/mali0" : ""));
        }

        if (playMeta != null) {
            playMeta.setText(ready
                ? t("Папка игры: ", "Game folder: ") + gameDir.getAbsolutePath()
                : (!hasPerm ? t("Выдайте доступ ко всем файлам для чтения ", "Grant All Files access to read ") + gameDir.getAbsolutePath()
                    : t("Поместите папки Binaries и RvGame в ", "Place Binaries and RvGame folders in ") + gameDir.getAbsolutePath()
                      + t(" или выберите папку", " or select another folder")));
        }

        if (filesText != null) {
            File exe = SingularityPaths.findFileCI(new File(gameDir, "Binaries"), "Singularity.exe");
            File rv = SingularityPaths.findDirCI(gameDir, "RvGame");
            File cooked = rv != null ? SingularityPaths.findDirCI(rv, "CookedPC") : null;
            File movies = rv != null ? SingularityPaths.findDirCI(rv, "Movies") : null;
            filesText.setText(
                t("Папка: ", "Folder: ") + gameDir.getAbsolutePath()
                + "\n" + mark(hasPerm) + t("Доступ ко всем файлам", "All Files access")
                + "\n" + mark(new File(lib, "libmepc.so").isFile()) + "libmepc.so (Singularity)"
                + "\n" + mark(new File(lib, "libdxvk_d3d9.so").isFile()) + "libdxvk_d3d9.so (DXVK D3D9→Vulkan)"
                + "\n" + mark(GpuDriver.hasBundled(this, "libvulkan_panfrost.so")) + "PanVK 1.4.363 (Mali)"
                    + (GpuDriver.hasBundled(this, "libvulkan_panvk_bifrost_shim.so") ? " + Bifrost shim" : "") + " · "
                    + mark(GpuDriver.hasBundled(this, "libvulkan.purple.so")) + "Turnip · "
                    + mark(GpuDriver.hasBundledAsset(this, GpuDriver.ALT_ADRENO_ASSET)) + "ALT Adreno (840)"
                + "\n" + mark(exe != null) + "Binaries/Singularity.exe"
                + "\n" + mark(cooked != null) + "RvGame/CookedPC"
                + "\n" + mark(movies != null) + t("RvGame/Movies (ролики Bink)", "RvGame/Movies (Bink cutscenes)")
            );
        }
    }
}
