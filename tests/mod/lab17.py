#!/usr/bin/env python3
"""The test game on Android 17's emulator, by its log alone: whoever reads the screen back there crashes. lab17.py gadgets/ out/"""
import re, subprocess, sys, time
from pathlib import Path
gadgets, out = Path(sys.argv[1]), Path(sys.argv[2]); out.mkdir(exist_ok=True)
APP, GAME, DROP = "com.flatplay.lab", "com.flatplay.demo.unity", "/data/local/tmp/flat"
def adb(*a, seconds=200):
    try: return subprocess.run(["adb", *map(str, a)], capture_output=True, timeout=seconds).stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    except subprocess.TimeoutExpired: return "no answer"
def sh(command): return adb("shell", command)
def calm():
    """The system is up and stays up."""
    same, last = 0, ""
    for _ in range(60):
        now = sh("pidof surfaceflinger; pidof system_server; getprop sys.boot_completed").split()
        same, last = (same + 1 if now == last and len(now) == 3 else 0), now
        if same >= 4: return print("calm:", now, flush=True)
        time.sleep(5)
sh("cmd overlay enable-exclusive --category com.android.internal.systemui.navbar.threebutton; settings put secure navigation_mode 0"); calm()
print("Android", sh("getprop ro.build.version.release; getprop ro.build.version.sdk_full; getprop ro.build.version.security_patch").split())
sh("settings put system screen_off_timeout 1800000; input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard; settings put secure immersive_mode_confirmations confirmed")
print(adb("install", "-r", "apks/pocket-vr-x86_64.apk").strip()); sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; pm grant {APP} android.permission.RECORD_AUDIO; mkdir -p {DROP}; chmod 755 {DROP}")
def play(apk, label, name, done, seconds, prop=""):
    calm(); sh(f"am force-stop {APP}; setprop debug.flatdemo.do '{prop}'"); adb("push", apk, f"{DROP}/game.apk"); sh(f"chmod 644 {DROP}/game.apk"); time.sleep(2); adb("logcat", "-c")
    sh(f"am start -n {APP}/.Orders --es add {DROP}/game.apk --es open {name}")
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        time.sleep(3); text = adb("logcat", "-d", "-v", "threadtime")
        if re.search(done, text): break
    time.sleep(3); text = adb("logcat", "-d", "-v", "threadtime"); (out / f"{label}.txt").write_text(text, encoding="utf-8")
    print(f"\n===== {label}")
    for line in text.splitlines():
        if re.search(r" FlatMod *:| FlatDemo *:|F DEBUG +: +(signal|Abort|#0[0-9]|pid)|Fatal signal|FATAL EXCEPTION|E AndroidRuntime|FlatPlay: |FlatPhone: (session|Vulkan output|a frame|frames)", line): print("  ", line[31:250])
    sh(f"am force-stop {APP}")
def outside(apk, label, seconds):
    """The same, installed by itself."""
    calm(); adb("uninstall", GAME); print(adb("install", "-g", apk).strip()); adb("logcat", "-c"); sh(f"am start -n {GAME}/.Splash")
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        time.sleep(3); text = adb("logcat", "-d", "-v", "threadtime")
        if re.search(r"FlatMod *: \d+ held|>>> \S*flatplay\S* <<<", text): break
    time.sleep(3); text = adb("logcat", "-d", "-v", "threadtime"); (out / f"{label}.txt").write_text(text, encoding="utf-8")
    print(f"\n===== {label}")
    for line in text.splitlines():
        if re.search(r" FlatMod *:| FlatDemo *: its|F DEBUG +: +(signal|Abort|#0[0-9]|pid)|Fatal signal", line): print("  ", line[31:250])
    adb("uninstall", GAME)
for gadget in sorted(gadgets.glob("*.so"), reverse=True):
    script = gadget.with_suffix(".js") if gadget.with_suffix(".js").exists() else Path(__file__).with_name("mod.js")
    plain = Path("native.js"); plain.write_text(Path(__file__).with_name("mod.js").read_text(encoding="utf-8").replace("typeof Java !==", "typeof NoJava !=="), encoding="utf-8")
    def build(name, script, *more):
        mod = Path(f"{gadget.stem}-{name}.apk")
        subprocess.run([sys.executable, Path(__file__).with_name("mod.py"), "apks/demo-unity-x86_64.apk", mod, "--gadget", gadget, "--script", script, *more], check=True)
        return mod
    needed = ["--by", "libword.so", "--name", "libmod-gadget.so"]
    outside(build("java", script, "--by", "none"), f"{gadget.stem}-with-java-OUTSIDE", 40)
    play(build("native-needed", plain, *needed), f"{gadget.stem}-native-needed", GAME, r"FlatMod *: \d+ held|>>> \S*flatplay\S* <<<", 60)
    play(build("native-java", plain, "--by", "none"), f"{gadget.stem}-native-first", GAME, r"FlatMod *: \d+ held|>>> \S*flatplay\S* <<<", 60)
