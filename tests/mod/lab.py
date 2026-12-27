#!/usr/bin/env python3
"""Tries mods made with different versions of Frida, each installed on its own first, then in Pocket VR: lab.py apks/pocket-vr.apk apks/demo-unity.apk gadgets/ out/"""
import re, subprocess, sys, time
from pathlib import Path

app, game, gadgets, out = map(Path, sys.argv[1:5]); out.mkdir(exist_ok=True)
APP, GAME, DROP = "com.flatplay.lab", "com.flatplay.demo.unity", "/data/local/tmp/flat"


def adb(*a, seconds=180):
    try: return subprocess.run(["adb", *map(str, a)], capture_output=True, timeout=seconds).stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    except subprocess.TimeoutExpired: return "no answer"
def sh(command): return adb("shell", command)


def look(name, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        time.sleep(2); text = adb("logcat", "-d", "-v", "threadtime")
        if re.search(r"FlatMod *: \d+ held|>>> \S*flatplay\S* <<<|FATAL EXCEPTION", text): time.sleep(3); break
    text = adb("logcat", "-d", "-v", "threadtime"); (out / f"{name}.txt").write_text(text, encoding="utf-8")
    (out / f"{name}.png").write_bytes(subprocess.run(["adb", "exec-out", "screencap", "-p"], capture_output=True).stdout)
    print(f"\n===== {name}")
    for line in text.splitlines():
        if re.search(r" FlatMod *:| Frida *:|FlatDemo *: (its word|FAILED|FATAL)| F DEBUG +: +(signal|Abort|#0[0-9]|pid)|Fatal signal|E AndroidRuntime|FlatPlay: (a crash|the game (stopped|ended))|avc: +denied.*(exec|flatplay)", line): print("  ", line[31:270])


print(adb("install", "-r", app).strip()); sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; pm grant {APP} android.permission.RECORD_AUDIO; mkdir -p {DROP}; chmod 755 {DROP}")
print("Android", sh("getprop ro.build.version.release").strip(), sh("getprop ro.product.cpu.abilist").strip())
for gadget in sorted(gadgets.glob("*.so")):
    for way, more in (("needed", ["--by", "libword.so", "--name", "libmod-gadget.so"]), ("java", ["--by", "none"])):
        name = f"{gadget.stem}-{way}"; mod = Path(f"{name}.apk")
        script = gadget.with_suffix(".js") if gadget.with_suffix(".js").exists() else Path(__file__).with_name("mod.js")
        subprocess.run([sys.executable, Path(__file__).with_name("mod.py"), game, mod, "--gadget", gadget, "--script", script, *more], check=True)
        adb("uninstall", GAME); print(adb("install", "-g", mod, seconds=300).strip()); adb("logcat", "-c")
        sh(f"am start -n {GAME}/.Splash"); look(f"{name}-outside", 40)
        adb("uninstall", GAME); sh(f"am force-stop {APP}"); adb("push", mod, f"{DROP}/{mod.name}"); sh(f"chmod 644 {DROP}/{mod.name}"); time.sleep(2); adb("logcat", "-c")
        sh(f"am start -n {APP}/.Orders --es add {DROP}/{mod.name} --es open {GAME}"); look(f"{name}-inside", 60)
        sh(f"am force-stop {APP}; rm {DROP}/{mod.name}"); mod.unlink()
