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
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from patch_arm64_lrcpc2 import patch_elf_lrcpc2


def find_android_sdk():
    for env_key in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        val = os.environ.get(env_key)
        if val and Path(val).is_dir():
            return Path(val)
    local_app = os.environ.get("LOCALAPPDATA", "")
    if local_app:
        candidate = Path(local_app) / "Android" / "Sdk"
        if candidate.is_dir():
            return candidate
    return None


def find_java_home():
    env_home = os.environ.get("JAVA_HOME")
    if env_home and (Path(env_home) / "bin" / "javac.exe").is_file():
        return Path(env_home)
    javac_on_path = shutil.which("javac")
    if javac_on_path:
        return Path(javac_on_path).resolve().parent.parent
    ms_dir = Path(r"C:\Program Files\Microsoft")
    if ms_dir.is_dir():
        jdks = sorted(ms_dir.glob("jdk-*"), reverse=True)
        for j in jdks:
            if (j / "bin" / "javac.exe").is_file():
                return j
    return Path(r"C:\Program Files\Microsoft\jdk-17.0.16.8-hotspot")


def find_build_tools_dir(sdk):
    if not sdk:
        return None
    bt_root = sdk / "build-tools"
    if not bt_root.is_dir():
        return None
    versions = sorted([p for p in bt_root.iterdir() if p.is_dir()], reverse=True)
    return versions[0] if versions else None


def find_android_jar(sdk):
    if NFSHPR.is_dir() and (NFSHPR / "nx2android" / "tools" / "android.jar").is_file():
        return NFSHPR / "nx2android" / "tools" / "android.jar"
    if sdk and (sdk / "platforms").is_dir():
        for api in ("android-34", "android-35", "android-33"):
            p = sdk / "platforms" / api / "android.jar"
            if p.is_file():
                return p
        jars = sorted((sdk / "platforms").glob("android-*/android.jar"), reverse=True)
        if jars:
            return jars[0]
    return Path("android.jar")


def find_ndk_clang(sdk):
    ndk_env = os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
    candidates = []
    if ndk_env:
        candidates.append(Path(ndk_env))
    candidates.append(NFSHPR / "nx2android" / "tools" / "android-ndk-r27c")
    if sdk and (sdk / "ndk").is_dir():
        candidates.extend(sorted((sdk / "ndk").iterdir(), reverse=True))
    for ndk in candidates:
        clang = ndk / "toolchains" / "llvm" / "prebuilt" / "windows-x86_64" / "bin" / "clang.exe"
        if clang.is_file():
            return clang
    return None


SDK = find_android_sdk()
BUILD_TOOLS = find_build_tools_dir(SDK)
ANDROID_JAR = find_android_jar(SDK)
R8_JAR = NFSHPR / "launcher" / "tools" / "r8.jar"
JAVA_HOME = find_java_home()
JAVAC = JAVA_HOME / "bin" / "javac.exe"
JAVA = JAVA_HOME / "bin" / "java.exe"
KEYTOOL = JAVA_HOME / "bin" / "keytool.exe"
CLANG = find_ndk_clang(SDK)

SHELL_APK = PROJ / "work" / "deps" / "RunnerRecompiled-shell.apk"
NFSHPR_BASE_APK = NFSHPR / "apks" / "NeedForSpeedHotPursuitRemastered_racing_hud.apk"
EXTRA_LIBS = NFSHPR / "launcher" / "extra_libs"
LIBMEPC = PROJ / "work" / "pc-recomp" / "bin-android" / "libmepc.so"
PCDEPS = PROJ / "work" / "pc-deps"

BUILD_DIR = ROOT / "build"
CLASSES_DIR = BUILD_DIR / "classes"
DEX_DIR = BUILD_DIR / "dex"
JNI_SO = BUILD_DIR / "libmepcjni.so"
SHIM_SO = BUILD_DIR / "libvulkan_panvk_bifrost_shim.so"
KEY_JSON = PROJ / "singularity-signing-key.json"
DEBUG_JKS = PROJ / "work" / "singularity-debug.jks"
OUT_APK = PROJ / "Singularity_v0.2.15.apk"
RES_ICONS = ROOT / "res_icons"
ICON_ID = 0x7F010000
PKG = "org.singularity.android"


def load_nfshpr_builder():
    spec = importlib.util.spec_from_file_location("nfshpr_bld", str(NFSHPR / "launcher" / "build_launcher.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.ATTR_IDS.update({
        "theme": 0x01010000,
        "process": 0x01010011,
        "allowBackup": 0x01010280,
        "debuggable": 0x0101000F,
        "supportsRtl": 0x010103AF,
        "authorities": 0x01010018,
        "grantUriPermissions": 0x0101001B,
    })
    return mod


MANIFEST = ("manifest", [
    (False, "package", PKG),
    (True, "versionCode", 125),
    (True, "versionName", "0.2.15"),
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
            (True, "screenOrientation", 1),
            (True, "theme", ("ref", 0x0103022E)),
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
            (True, "screenOrientation", 6),
            (True, "configChanges", ("hex", 0x0FF0)),
            (True, "theme", ("ref", 0x0103022F)),
        ], []),
        ("provider", [
            (True, "name", ".LogsProvider"),
            (True, "authorities", PKG + ".logs"),
            (True, "exported", False),
            (True, "grantUriPermissions", True),
        ], []),
    ]),
])


def compile_java_and_dex():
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
    if R8_JAR.is_file():
        subprocess.run([
            str(JAVA), "-cp", str(R8_JAR), "com.android.tools.r8.D8",
            "--min-api", "26", "--lib", str(ANDROID_JAR),
            "--output", str(DEX_DIR), *classes
        ], check=True)
    else:
        d8_bat = BUILD_TOOLS / "d8.bat" if BUILD_TOOLS else None
        if not d8_bat or not d8_bat.is_file():
            raise FileNotFoundError("Neither r8.jar nor Android build-tools d8.bat found")
        subprocess.run([
            str(d8_bat), "--min-api", "26", "--lib", str(ANDROID_JAR),
            "--output", str(DEX_DIR), *classes
        ], check=True)


def compile_shim(prebuilt_shim=None):
    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    if prebuilt_shim:
        src = Path(prebuilt_shim)
        if not src.is_file():
            raise FileNotFoundError(f"Prebuilt shim not found: {src}")
        if src.resolve() != SHIM_SO.resolve():
            shutil.copy2(src, SHIM_SO)
        print(f"Using prebuilt shim: {SHIM_SO}")
        return

    shim_c = ROOT / "native" / "panvk_bifrost_shim.c"
    if CLANG and CLANG.is_file():
        print("Compiling libvulkan_panvk_bifrost_shim.so with NDK clang...")
        subprocess.run([
            str(CLANG), "--target=aarch64-linux-android26", "-shared", "-fPIC", "-O2",
            "-Wall", "-Wextra", "-Werror", "-std=c11",
            "-Wl,-z,max-page-size=16384",
            "-Wl,-soname,libvulkan_panvk_bifrost_shim.so",
            str(shim_c), "-o", str(SHIM_SO), "-llog", "-ldl"
        ], check=True)
        return

    syslibs = PROJ / "work" / "android-syslibs"
    if not (syslibs / "libc.so").is_file():
        raise FileNotFoundError("Android NDK not found and work/android-syslibs/libc.so missing")
    print("Compiling libvulkan_panvk_bifrost_shim.so with WSL aarch64-linux-gnu-gcc...")
    cmd = (
        "aarch64-linux-gnu-gcc -ffreestanding -shared -fPIC -O2 -mno-outline-atomics "
        "-Wall -Wextra -Werror -std=c11 -nostdlib -nodefaultlibs "
        "-fno-stack-protector -fno-plt "
        "-Wl,-z,max-page-size=16384 "
        "-Wl,--soname=libvulkan_panvk_bifrost_shim.so "
        "-Wl,--hash-style=gnu -Wl,--allow-shlib-undefined "
        "android_app/native/panvk_bifrost_shim.c "
        "-o android_app/build/libvulkan_panvk_bifrost_shim.so "
        "-Lwork/android-syslibs -lc -ldl -llog"
    )
    subprocess.run(["wsl", "-d", "Ubuntu", "--", "bash", "-c", cmd], cwd=str(PROJ), check=True)


def compile_java_and_jni(prebuilt_shim=None):
    compile_java_and_dex()
    compile_shim(prebuilt_shim)
    if CLANG and CLANG.is_file():
        print("Compiling libmepcjni.so...")
        subprocess.run([
            str(CLANG), "--target=aarch64-linux-android26", "-shared", "-fPIC", "-O2",
            "-Wl,-z,max-page-size=16384",
            str(ROOT / "native" / "pc_jni.c"),
            "-o", str(JNI_SO), "-llog", "-landroid"
        ], check=True)
    print("Java + DEX + Shim OK!")


def ensure_debug_keystore():
    if DEBUG_JKS.is_file():
        return DEBUG_JKS
    DEBUG_JKS.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([
        str(KEYTOOL), "-genkeypair", "-v",
        "-keystore", str(DEBUG_JKS),
        "-alias", "singularity",
        "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
        "-storepass", "android", "-keypass", "android",
        "-dname", "CN=Singularity,O=SingularityRecompiled,C=US"
    ], check=True)
    return DEBUG_JKS


def repack_apk(base_apk, prebuilt_shim=None):
    base_path = Path(base_apk)
    if not base_path.is_file():
        raise FileNotFoundError(f"Base APK not found: {base_path}")
    if not BUILD_TOOLS:
        raise FileNotFoundError("Android SDK build-tools not found")

    compile_java_and_dex()
    compile_shim(prebuilt_shim)

    unaligned = BUILD_DIR / "repack_unaligned.apk"
    aligned = BUILD_DIR / "repack_aligned.apk"
    shim_entry = "lib/arm64-v8a/libvulkan_panvk_bifrost_shim.so"

    with zipfile.ZipFile(base_path, "r") as zin, zipfile.ZipFile(unaligned, "w", compression=zipfile.ZIP_STORED) as zout:
        for item in zin.infolist():
            name = item.filename
            if name.startswith("META-INF/"):
                continue
            if name in ("classes.dex", shim_entry):
                continue
            data = zin.read(name)
            if name == "lib/arm64-v8a/libmepc.so":
                res = patch_elf_lrcpc2(data)
                print(f"Patched {res.total_patched} ARMv8.4 LRCPC2 instructions in {name}")
                data = res.patched_bytes
            zi = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_STORED
            zout.writestr(zi, data)

        dex_zi = zipfile.ZipInfo("classes.dex", date_time=(2026, 1, 1, 0, 0, 0))
        dex_zi.compress_type = zipfile.ZIP_STORED
        zout.writestr(dex_zi, (DEX_DIR / "classes.dex").read_bytes())

        shim_zi = zipfile.ZipInfo(shim_entry, date_time=(2026, 1, 1, 0, 0, 0))
        shim_zi.compress_type = zipfile.ZIP_STORED
        zout.writestr(shim_zi, SHIM_SO.read_bytes())

    zipalign_exe = BUILD_TOOLS / "zipalign.exe"
    subprocess.run([str(zipalign_exe), "-P", "16", "-f", "4", str(unaligned), str(aligned)], check=True)

    ks = ensure_debug_keystore()
    apksigner_bat = BUILD_TOOLS / "apksigner.bat"
    subprocess.run([
        str(apksigner_bat), "sign",
        "--v4-signing-enabled", "false",
        "--ks", str(ks),
        "--ks-key-alias", "singularity",
        "--ks-pass", "pass:android",
        "--key-pass", "pass:android",
        "--out", str(OUT_APK),
        str(aligned)
    ], check=True)
    subprocess.run([str(apksigner_bat), "verify", "--verbose", str(OUT_APK)], check=True)
    print(f"\nREPACKED & SIGNED: {OUT_APK} ({OUT_APK.stat().st_size / (1024 * 1024):.1f} MB)")
    return True


def build_apk(prebuilt_shim=None):
    bld = load_nfshpr_builder()
    compile_java_and_jni(prebuilt_shim)
    if not LIBMEPC.is_file():
        print(f"SKIPPING APK PACK: {LIBMEPC} not ready yet.")
        return False

    mepc_res = patch_elf_lrcpc2(LIBMEPC.read_bytes())
    print(f"Patched {mepc_res.total_patched} ARMv8.4 LRCPC2 instructions in lib/arm64-v8a/libmepc.so")
    entries = [
        ("AndroidManifest.xml", bld.axml(MANIFEST), 4),
        ("classes.dex", (DEX_DIR / "classes.dex").read_bytes(), 4),
        ("lib/arm64-v8a/libmepcjni.so", JNI_SO.read_bytes(), 16384),
        ("lib/arm64-v8a/libmepc.so", mepc_res.patched_bytes, 16384),
    ]
    if SHIM_SO.is_file():
        entries.append(("lib/arm64-v8a/libvulkan_panvk_bifrost_shim.so", SHIM_SO.read_bytes(), 16384))

    if RES_ICONS.is_dir() and NFSHPR_BASE_APK.is_file():
        with zipfile.ZipFile(NFSHPR_BASE_APK) as zf:
            arsc = bytearray(zf.read("resources.arsc"))
            pkg_utf16 = PKG.encode("utf-16-le")[:254]
            arsc[340:340 + 256] = pkg_utf16 + b"\x00" * (256 - len(pkg_utf16))
            entries.append(("resources.arsc", bytes(arsc), 4))
            entries.append(("res/drawable-anydpi-v26/icon.xml", zf.read("res/drawable-anydpi-v26/icon.xml"), 4))
        icon_png = (RES_ICONS / "icon.png").read_bytes()
        entries.append(("res/drawable-nodpi-v4/icon.png", icon_png, 4))
        entries.append(("res/drawable-nodpi-v4/icon_fg.png", (RES_ICONS / "icon_fg.png").read_bytes(), 4))
        entries.append(("res/drawable-nodpi-v4/icon_bg.png", (RES_ICONS / "icon_bg.png").read_bytes(), 4))
        entries.append(("assets/singularity_icon.png", icon_png, 4))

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

    for so in ("libvulkan_panfrost.so", "libvulkan_panfrost_jm.so"):
        p = EXTRA_LIBS / so
        if p.is_file():
            entries.append((f"lib/arm64-v8a/{so}", p.read_bytes(), 16384))

    if NFSHPR_BASE_APK.is_file():
        with zipfile.ZipFile(NFSHPR_BASE_APK) as zf:
            if "lib/arm64-v8a/libvulkan.purple.so" in zf.namelist():
                entries.append(("lib/arm64-v8a/libvulkan.purple.so", zf.read("lib/arm64-v8a/libvulkan.purple.so"), 16384))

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

    z, cd, eocd = bld.build_zip(entries)
    if KEY_JSON.is_file():
        k = json.loads(KEY_JSON.read_text(encoding="utf-8"))
    else:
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
    prebuilt = None
    if "--prebuilt-shim" in sys.argv:
        idx = sys.argv.index("--prebuilt-shim")
        prebuilt = sys.argv[idx + 1]
    if "--repack" in sys.argv:
        idx = sys.argv.index("--repack")
        repack_apk(sys.argv[idx + 1], prebuilt)
    elif "--check-only" in sys.argv:
        compile_java_and_jni(prebuilt)
    else:
        build_apk(prebuilt)
