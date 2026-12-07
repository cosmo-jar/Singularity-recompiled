package org.singularity.android;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Build;
import android.system.Os;
import android.system.OsConstants;
import java.io.*;
import java.util.*;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.json.JSONObject;

/**
 * Vulkan driver manager for Singularity Android:
 * Supports bundled PanVK 1.4.363 (Mali / MediaTek Dimensity), bundled Turnip (Adreno 6xx/7xx),
 * bundled ALT Adreno (Qualcomm Adreno 840 Vulkan 1.4 package), System Vulkan,
 * and user-imported AdrenoTools .zip driver packages.
 */
final class GpuDriver {
    static final String MODE_AUTO = "auto";
    static final String MODE_PANVK = "panvk";
    static final String MODE_PANVK_JM = "panvk_jm";
    static final String MODE_TURNIP = "turnip";
    static final String MODE_ALT_ADRENO = "alt_adreno";
    static final String MODE_SYSTEM = "system";
    static final String MODE_CUSTOM = "custom";
    static final String ALT_ADRENO_ASSET = "gpu_drivers/qualcomm_840.zip";
    private static final String ALT_ADRENO_DIR = "bundled_alt_adreno";
    private static final String ALT_ADRENO_LIB = "vulkan.adreno.so";

    static final class Info {
        final String id, name, library, dir;
        final boolean isPanvk, isPanvkJm;
        Info(String id, String name, String library, String dir, boolean isPanvk, boolean isPanvkJm) {
            this.id = id; this.name = name; this.library = library; this.dir = dir;
            this.isPanvk = isPanvk; this.isPanvkJm = isPanvkJm;
        }
    }

    private static File root(Context c) { return new File(c.getFilesDir(), "gpu_drivers"); }

    static boolean isMaliDevice() {
        File mali = new File("/dev/mali0");
        return mali.exists() && mali.canRead() && mali.canWrite();
    }

    static boolean is4kPages() {
        try { return Os.sysconf(OsConstants._SC_PAGESIZE) == 4096; }
        catch (Throwable t) { return true; }
    }

    static boolean hasBundled(Context c, String libName) {
        return new File(c.getApplicationInfo().nativeLibraryDir, libName).isFile();
    }

    static boolean panvkSupported(Context c) {
        return Build.VERSION.SDK_INT >= 30 && isMaliDevice() && is4kPages() && hasBundled(c, "libvulkan_panfrost.so");
    }

    static boolean turnipSupported(Context c) {
        return Build.VERSION.SDK_INT >= 30 && new File("/dev/kgsl-3d0").exists() && hasBundled(c, "libvulkan.purple.so");
    }

    static boolean hasBundledAsset(Context c, String assetPath) {
        try (InputStream ignored = c.getAssets().open(assetPath)) {
            return true;
        } catch (Throwable t) {
            return false;
        }
    }

    static String selectedMode(SharedPreferences prefs) {
        return prefs.getString("gpuMode", MODE_AUTO);
    }

    static Info resolve(Context c, SharedPreferences prefs) {
        String mode = selectedMode(prefs);
        String natDir = c.getApplicationInfo().nativeLibraryDir;
        if (MODE_CUSTOM.equals(mode)) {
            Info custom = customInfo(c, prefs);
            if (custom != null) return custom;
            mode = MODE_AUTO;
        }
        if (MODE_AUTO.equals(mode)) {
            if (panvkSupported(c)) mode = MODE_PANVK;
            else if (turnipSupported(c)) mode = MODE_TURNIP;
            else mode = MODE_SYSTEM;
        }
        if (MODE_PANVK.equals(mode) && hasBundled(c, "libvulkan_panfrost.so")) {
            return new Info("panvk", "PanVK 1.4.363 (Mali)", "libvulkan_panfrost.so", natDir, true, false);
        }
        if (MODE_PANVK_JM.equals(mode) && hasBundled(c, "libvulkan_panfrost_jm.so")) {
            return new Info("panvk_jm", "PanVK 1.4.363 JM (Mali)", "libvulkan_panfrost_jm.so", natDir, true, true);
        }
        if (MODE_TURNIP.equals(mode) && hasBundled(c, "libvulkan.purple.so")) {
            return new Info("turnip", "Mesa Turnip (Adreno)", "libvulkan.purple.so", natDir, false, false);
        }
        if (MODE_ALT_ADRENO.equals(mode) && hasBundledAsset(c, ALT_ADRENO_ASSET)) {
            return new Info(
                MODE_ALT_ADRENO,
                "ALT Adreno (Qualcomm 840 Vulkan 1.4)",
                ALT_ADRENO_LIB,
                new File(root(c), ALT_ADRENO_DIR).getAbsolutePath(),
                false,
                false
            );
        }
        return new Info("system", L10n.t("Системный Vulkan", "System Vulkan"), null, null, false, false);
    }

    static List<String> envVars(Context c, SharedPreferences prefs) {
        List<String> out = new ArrayList<>();
        Info info = resolve(c, prefs);
        if (info.library != null && info.dir != null) {
            if (MODE_ALT_ADRENO.equals(info.id)) {
                ensureBundledAssetExtracted(c, ALT_ADRENO_ASSET, ALT_ADRENO_DIR, ALT_ADRENO_LIB);
            }
            String dirSlash = info.dir.endsWith("/") ? info.dir : (info.dir + "/");
            String natDir = c.getApplicationInfo().nativeLibraryDir;
            String driverDirSlash = dirSlash;
            String driverLib = info.library;
            out.add("ME_TURNIP=1");
            out.add("ME_NATIVE_LIB_DIR=" + natDir);
            if (info.isPanvk && hasBundled(c, "libvulkan_panvk_bifrost_shim.so")) {
                boolean ready = info.dir.equals(natDir) || ensureShimInDir(c, new File(info.dir));
                if (ready) {
                    driverLib = "libvulkan_panvk_bifrost_shim.so";
                    out.add("ME_REAL_GPU_DRIVER_PATH=" + dirSlash + info.library);
                    out.add("ME_REAL_GPU_DRIVER_LIB=" + info.library);
                }
            }
            out.add("ME_GPU_DRIVER_DIR=" + driverDirSlash);
            out.add("ME_GPU_DRIVER_LIB=" + driverLib);
            if (info.isPanvk) {
                boolean isCustom = info.id != null && info.id.startsWith("custom_");
                if (!isCustom) {
                    /* Built-in PanVK 1.4.363 requires MESA_GRALLOC_LINEAR=1 on Mali/MediaTek. */
                    out.add("MESA_GRALLOC_LINEAR=1");
                    if (info.isPanvkJm) out.add("R10_PANVK_DEFER_OCCLUSION=1");
                } else {
                    /* Newer custom PanVK-kbase builds (Mesa 26.x) often fail WSI/AHB import with MESA_GRALLOC_LINEAR=1. */
                    out.add("PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1");
                    if (prefs.getBoolean("customGrallocLinear", false)) {
                        out.add("MESA_GRALLOC_LINEAR=1");
                    }
                }
            }
            if (prefs.getBoolean("gpuDriverSysmem", false)) {
                out.add("TU_DEBUG=sysmem");
            }
        }
        return out;
    }

    static Info customInfo(Context c, SharedPreferences prefs) {
        String folder = prefs.getString("gpuDriverCustom", null);
        if (folder == null) return null;
        File dir = new File(root(c), folder);
        try {
            JSONObject meta = new JSONObject(read(new File(dir, "meta.json")));
            String library = meta.getString("libraryName");
            if (!new File(dir, library).isFile()) return null;
            String name = meta.optString("name", folder);
            String ver = meta.optString("driverVersion", "");
            boolean pv = library.toLowerCase(Locale.ROOT).contains("panfrost") || name.toLowerCase(Locale.ROOT).contains("panvk");
            return new Info("custom_" + folder, ver.isEmpty() ? name : (name + " " + ver), library, dir.getAbsolutePath(), pv, false);
        } catch (Exception e) {
            return null;
        }
    }

    private static boolean ensureShimInDir(Context c, File targetDir) {
        File src = new File(c.getApplicationInfo().nativeLibraryDir, "libvulkan_panvk_bifrost_shim.so");
        if (!src.isFile()) return false;
        File dst = new File(targetDir, "libvulkan_panvk_bifrost_shim.so");
        if (dst.isFile() && dst.length() == src.length()) {
            dst.setReadable(true, false);
            dst.setExecutable(true, false);
            return true;
        }
        try (InputStream in = new FileInputStream(src); OutputStream out = new FileOutputStream(dst)) {
            byte[] buf = new byte[1 << 16];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            dst.setReadable(true, false);
            dst.setExecutable(true, false);
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    private static void extractZipEntries(InputStream raw, File staging) throws IOException {
        deleteTree(staging);
        if (!staging.mkdirs()) throw new IOException(L10n.t("Нет доступа к памяти приложения", "Cannot access app storage"));
        try (ZipInputStream zip = new ZipInputStream(new BufferedInputStream(raw))) {
            ZipEntry e;
            long total = 0;
            while ((e = zip.getNextEntry()) != null) {
                if (e.isDirectory()) continue;
                String name = new File(e.getName()).getName();
                if (name.isEmpty() || name.startsWith(".")) continue;
                File out = new File(staging, name);
                try (OutputStream o = new FileOutputStream(out)) {
                    byte[] buf = new byte[1 << 16];
                    int n;
                    while ((n = zip.read(buf)) > 0) {
                        total += n;
                        if (total > (256L << 20)) throw new IOException(L10n.t("Архив слишком большой", "Archive is too large"));
                        o.write(buf, 0, n);
                    }
                }
                if (name.endsWith(".so")) {
                    out.setReadable(true, false);
                    out.setExecutable(true, false);
                }
            }
        }
    }

    private static void ensureBundledAssetExtracted(Context c, String assetPath, String folderName, String requiredLib) {
        File dir = new File(root(c), folderName);
        String verStamp = UpdateChecker.currentVersion(c);
        File stamp = new File(dir, ".stamp");
        File lib = new File(dir, requiredLib);
        try {
            if (lib.isFile() && stamp.isFile() && verStamp.equals(read(stamp).trim())) {
                return;
            }
        } catch (IOException ignored) {}
        File staging = new File(root(c), "." + folderName + ".tmp");
        try (InputStream raw = c.getAssets().open(assetPath)) {
            extractZipEntries(raw, staging);
            try (FileOutputStream fs = new FileOutputStream(new File(staging, ".stamp"))) {
                fs.write(verStamp.getBytes("UTF-8"));
            }
            deleteTree(dir);
            if (!staging.renameTo(dir)) {
                deleteTree(staging);
            }
        } catch (IOException ignored) {
            deleteTree(staging);
        }
    }

    static Info installZip(Context c, SharedPreferences prefs, Uri uri) throws IOException {
        File staging = new File(root(c), ".import");
        try (InputStream raw = c.getContentResolver().openInputStream(uri)) {
            if (raw == null) throw new IOException(L10n.t("Файл не открывается", "Unable to open file"));
            extractZipEntries(raw, staging);
        }
        File metaFile = new File(staging, "meta.json");
        if (!metaFile.isFile()) throw new IOException(L10n.t("В архиве нет meta.json (нужен пакет AdrenoTools)", "Archive is missing meta.json (AdrenoTools zip required)"));
        JSONObject meta;
        try { meta = new JSONObject(read(metaFile)); } catch (Exception ex) { throw new IOException(L10n.t("meta.json повреждён", "Invalid meta.json")); }
        String library = meta.optString("libraryName", "");
        File lib = new File(staging, new File(library).getName());
        if (library.isEmpty() || !lib.isFile()) throw new IOException(L10n.t("В архиве нет ", "Archive is missing ") + library);
        String name = meta.optString("name", "Custom Driver");
        String folder = name.replaceAll("[^A-Za-z0-9._-]+", "_").toLowerCase(Locale.ROOT);
        if (folder.isEmpty()) folder = "driver";
        File dir = new File(root(c), folder);
        deleteTree(dir);
        if (!staging.renameTo(dir)) throw new IOException(L10n.t("Не удалось сохранить драйвер", "Failed to save driver"));
        prefs.edit().putString("gpuDriverCustom", folder).putString("gpuMode", MODE_CUSTOM).apply();
        return customInfo(c, prefs);
    }

    private static String read(File f) throws IOException {
        try (FileInputStream in = new FileInputStream(f)) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            return out.toString("UTF-8");
        }
    }

    private static void deleteTree(File f) {
        File[] list = f.listFiles();
        if (list != null) for (File x : list) deleteTree(x);
        f.delete();
    }
}
