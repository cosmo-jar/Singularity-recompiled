#!/usr/bin/env python3
"""Build and sign Singularity_v0.1.0_arm64.apk without requiring aapt2/apksigner.

Reuses the proven pure-Python AXML AndroidManifest compiler, 16 KB ZIP aligner, and
APK Signature Scheme v2 signer from nfshpr_nx2android-main/launcher/build_launcher.py.
"""
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent
PROJ = ROOT.parent
NFSHPR = Path(r"c:\Users\cosmo\Documents\Antigravity\nfs\nfshpr_nx2android-main")
NDK = NFSHPR / "nx2android" / "tools" / "android-ndk-r27c"
ANDROID_JAR = NFSHPR / "nx2android" / "tools" / "android.jar"
R8_JAR = NFSHPR / "launcher" / "tools" / "r8.jar"
JAVA_HOME = Path(os.environ.get("JAVA_HOME", r"C:\Program Files\Microsoft\jdk-17.0.16.8-hotspot"))
JAVAC = JAVA_HOME / "bin" / "javac.exe"
JAVA = JAVA_HOME / "bin" / "java.exe"
CLANG = NDK / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64" / "bin" / "clang.exe"

SHELL_APK = PROJ / "work" / "deps" / "RunnerRecompiled-shell.apk"
NFSHPR_BASE_APK = NFSHPR / "apks" / "NeedForSpeedHotPursuitRemastered_racing_hud.apk"
EXTRA_LIBS = NFSHPR / "launcher" / "extra_libs"
LIBMEPC = PROJ / "work" / "pc-recomp" / "bin-android" / "libmepc.so"
PCDEPS = PROJ / "work" / "pc-deps"
QUALCOMM_840_ZIP = PROJ / "work" / "Qualcomm_840_adpkg.zip"

BUILD_DIR = ROOT / "build"
CLASSES_DIR = BUILD_DIR / "classes"
DEX_DIR = BUILD_DIR / "dex"
JNI_SO = BUILD_DIR / "libmepcjni.so"
SHIM_SO = BUILD_DIR / "libvulkan_panvk_bifrost_shim.so"
KEY_JSON = PROJ / "singularity-signing-key.json"
OUT_APK = PROJ / "Singularity_v0.2.16.apk"
RES_ICONS = ROOT / "res_icons"
ICON_ID = 0x7f010000

# Import AXML/ZIP/v2-signing primitives from build_launcher.py
spec = importlib.util.spec_from_file_location("nfshpr_bld", str(NFSHPR / "launcher" / "build_launcher.py"))
bld = importlib.util.module_from_spec(spec)
spec.loader.exec_module(bld)

PKG = "org.singularity.android"
# Extend ATTR_IDS for additional attributes used in our manifest
bld.ATTR_IDS.update({
    "theme": 0x01010000,
    "process": 0x01010011,
    "allowBackup": 0x01010280,
    "debuggable": 0x0101000f,
    "supportsRtl": 0x010103af,
    "authorities": 0x01010018,
    "grantUriPermissions": 0x0101001b,
})

MANIFEST = ("manifest", [
    (False, "package", PKG),
    (True, "versionCode", 126),
    (True, "versionName", "0.2.16"),
], [
    ("uses-sdk", [(True, "minSdkVersion", 26), (True, "targetSdkVersion", 34)], []),
    ("uses-permission", [(True, "name", "android.permission.INTERNET")], []),
    ("uses-permission", [(True, "name", "android.permission.VIBRATE")], []),
    ("uses-permission", [(True, "name", "android.permission.READ_EXTERNAL_STORAGE")], []),
    ("uses-permission", [(True, "name", "android.permission.WRITE_EXTERNAL_STORAGE")], []),
    ("uses-permission", [(True, "name", "android.permission.MANAGE_EXTERNAL_STORAGE")], []),
    ("application", [
        (True, "label", "Singularity"),
        (True, "icon", ("ref", ICON_ID)),
        (True, "extractNativeLibs", True),
        (True, "requestLegacyExternalStorage", True),
        (True, "allowBackup", False),
        (True, "debuggable", True),
        (True, "supportsRtl", True),
    ], [
        ("activity", [
            (True, "name", ".PcLauncherActivity"),
            (True, "label", "Singularity"),
            (True, "exported", True),
            (True, "screenOrientation", 1),  # portrait
            (True, "theme", ("ref", 0x0103022e)),  # Theme.Material.NoActionBar (dark)
        ], [
            ("intent-filter", [], [
                ("action", [(True, "name", "android.intent.action.MAIN")], []),
                ("category", [(True, "name", "android.intent.category.LAUNCHER")], []),
            ]),
        ]),
        ("activity", [
            (True, "name", ".PcGameActivity"),
            (True, "process", ":pc"),
            (True, "label", "Singularity"),
            (True, "exported", True),
            (True, "screenOrientation", 6),  # sensorLandscape
            (True, "configChanges", ("hex", 0x0FF0)),
            (True, "theme", ("ref", 0x0103022f)),  # Theme.Material.NoActionBar.Fullscreen
        ], []),
        ("provider", [
            (True, "name", ".LogsProvider"),
            (True, "authorities", PKG + ".logs"),
            (True, "exported", False),
            (True, "grantUriPermissions", True),
        ], []),
    ]),
])


def compile_java_and_jni():
    if CLASSES_DIR.exists():
        shutil.rmtree(CLASSES_DIR)
    CLASSES_DIR.mkdir(parents=True)
    DEX_DIR.mkdir(parents=True, exist_ok=True)

    javas = sorted(str(p) for p in (ROOT / "src").rglob("*.java"))
    print(f"Compiling {len(javas)} Java files...")
    subprocess.run([
        str(JAVAC), "-encoding", "UTF-8", "--release", "8",
        "-classpath", str(ANDROID_JAR),
        "-d", str(CLASSES_DIR), *javas
    ], check=True)

    classes = sorted(str(p) for p in CLASSES_DIR.rglob("*.class"))
    print(f"Dexing {len(classes)} class files with D8...")
    subprocess.run([
        str(JAVA), "-cp", str(R8_JAR), "com.android.tools.r8.D8",
        "--min-api", "26", "--lib", str(ANDROID_JAR),
        "--output", str(DEX_DIR), *classes
    ], check=True)

    print("Compiling libmepcjni.so...")
    subprocess.run([
        str(CLANG), "--target=aarch64-linux-android26", "-shared", "-fPIC", "-O2",
        "-Wl,-z,max-page-size=16384",
        str(ROOT / "native" / "pc_jni.c"),
        "-o", str(JNI_SO), "-llog", "-landroid"
    ], check=True)
    print("Compiling libvulkan_panvk_bifrost_shim.so...")
    subprocess.run([
        str(CLANG), "--target=aarch64-linux-android26", "-shared", "-fPIC", "-O2",
        "-Wall", "-Wextra", "-Werror", "-std=c11",
        "-Wl,-z,max-page-size=16384",
        "-Wl,-soname,libvulkan_panvk_bifrost_shim.so",
        str(ROOT / "native" / "panvk_bifrost_shim.c"),
        "-o", str(SHIM_SO), "-llog", "-ldl"
    ], check=True)
    print("Java + DEX + JNI + Shim OK!")


def build_apk():
    compile_java_and_jni()
    if not LIBMEPC.is_file():
        print(f"SKIPPING APK PACK: {LIBMEPC} not ready yet.")
        return False

    entries = [
        ("AndroidManifest.xml", bld.axml(MANIFEST), 4),
        ("classes.dex", (DEX_DIR / "classes.dex").read_bytes(), 4),
        ("lib/arm64-v8a/libmepcjni.so", JNI_SO.read_bytes(), 16384),
        ("lib/arm64-v8a/libmepc.so", LIBMEPC.read_bytes(), 16384),
        ("lib/arm64-v8a/libvulkan_panvk_bifrost_shim.so", SHIM_SO.read_bytes(), 16384),
    ]

    # Embed Singularity launcher icon (from 2.ico) + resources.arsc
    if RES_ICONS.is_dir() and NFSHPR_BASE_APK.is_file():
        with zipfile.ZipFile(NFSHPR_BASE_APK) as zf:
            arsc = bytearray(zf.read("resources.arsc"))
            # Patch fixed 256-byte UTF-16LE package name at chunk offset 328 + 12 = 340
            pkg_utf16 = PKG.encode("utf-16-le")[:254]
            arsc[340:340 + 256] = pkg_utf16 + b"\x00" * (256 - len(pkg_utf16))
            entries.append(("resources.arsc", bytes(arsc), 4))
            entries.append(("res/drawable-anydpi-v26/icon.xml", zf.read("res/drawable-anydpi-v26/icon.xml"), 4))
        icon_png = (RES_ICONS / "icon.png").read_bytes()
        entries.append(("res/drawable-nodpi-v4/icon.png", icon_png, 4))
        entries.append(("res/drawable-nodpi-v4/icon_fg.png", (RES_ICONS / "icon_fg.png").read_bytes(), 4))
        entries.append(("res/drawable-nodpi-v4/icon_bg.png", (RES_ICONS / "icon_bg.png").read_bytes(), 4))
        entries.append(("assets/singularity_icon.png", icon_png, 4))
        print("Bundled Singularity icon (2.ico -> adaptive + legacy PNG + assets)")

    # Pull DXVK Native + libadrenotools + hooks from RunnerRecompiled-shell.apk
    with zipfile.ZipFile(SHELL_APK) as zf:
        for name in (
            "lib/arm64-v8a/libdxvk_d3d9.so",
            "lib/arm64-v8a/libadrenotools.so",
            "lib/arm64-v8a/libhook_impl.so",
            "lib/arm64-v8a/libmain_hook.so",
            "lib/arm64-v8a/libfile_redirect_hook.so",
            "lib/arm64-v8a/libgsl_alloc_hook.so",
        ):
            entries.append((name, zf.read(name), 16384))
            print(f"Bundled from shell: {name}")

    # Bundle PanVK 1.4.363 (Mali)
    for so in ("libvulkan_panfrost.so", "libvulkan_panfrost_jm.so"):
        p = EXTRA_LIBS / so
        if p.is_file():
            entries.append((f"lib/arm64-v8a/{so}", p.read_bytes(), 16384))
            print(f"Bundled PanVK: {so} ({p.stat().st_size} bytes)")

    # Bundle Turnip (Adreno)
    if NFSHPR_BASE_APK.is_file():
        with zipfile.ZipFile(NFSHPR_BASE_APK) as zf:
            if "lib/arm64-v8a/libvulkan.purple.so" in zf.namelist():
                data = zf.read("lib/arm64-v8a/libvulkan.purple.so")
                entries.append(("lib/arm64-v8a/libvulkan.purple.so", data, 16384))
                print(f"Bundled Turnip: libvulkan.purple.so ({len(data)} bytes)")

    # Bundle the 6 non-game CRT/PhysX redistributable DLLs into assets/pcdeps/
    dep_files = [
        ("msvcr90.dll", PCDEPS / "msvcr90.dll"),
        ("msvcp90.dll", PCDEPS / "msvcp90.dll"),
        ("msvcr80.dll", PCDEPS / "msvcr80.dll"),
        ("PhysXLoader.dll", PCDEPS / "rebased" / "PhysXLoader.dll"),
        ("PhysXCore.dll", PCDEPS / "rebased" / "PhysXCore.dll"),
        ("PhysXCooking.dll", PCDEPS / "rebased" / "PhysXCooking.dll"),
    ]
    for name, path in dep_files:
        entries.append((f"assets/pcdeps/{name}", path.read_bytes(), 4))
        print(f"Bundled runtime DLL: assets/pcdeps/{name} ({path.stat().st_size} bytes)")

    if QUALCOMM_840_ZIP.is_file():
        q840 = QUALCOMM_840_ZIP.read_bytes()
        entries.append(("assets/gpu_drivers/qualcomm_840.zip", q840, 4))
        print(f"Bundled ALT Adreno driver: assets/gpu_drivers/qualcomm_840.zip ({len(q840)} bytes)")

    z, cd, eocd = bld.build_zip(entries)
    if KEY_JSON.is_file():
        k = json.loads(KEY_JSON.read_text(encoding="utf-8"))
    else:
        print("Generating unified Singularity RSA-2048 signing key...")
        k = bld.gen_key()
    if "cert_hex" not in k:
        k["cert_hex"] = bld.cert(k).hex()
        KEY_JSON.write_text(json.dumps(k), encoding="utf-8")
    crt = bytes.fromhex(k["cert_hex"])
    signed = bld.sign_v2(z, cd, eocd, k, crt)
    OUT_APK.write_bytes(signed)
    print(f"\nBUILT & SIGNED: {OUT_APK} ({len(signed) / (1024 * 1024):.1f} MB)")
    return True


if __name__ == "__main__":
    if "--check-only" in sys.argv:
        compile_java_and_jni()
    else:
        build_apk()
