#!/usr/bin/env python3
"""A mod in a real Unity game: lab2.py apks/pocket-vr.apk game.apk its.package gadgets/ out/"""
import re, subprocess, sys, time
from pathlib import Path
app, game, name, gadgets, out = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4]), Path(sys.argv[5]); out.mkdir(exist_ok=True)
APP, DROP = "com.flatplay.lab", "/data/local/tmp/flat"
def adb(*a, seconds=300): return subprocess.run(["adb", *map(str, a)], capture_output=True, timeout=seconds).stdout.decode("utf-8", "replace").replace("\r\n", "\n")
def sh(command): return adb("shell", command)
print(adb("install", "-r", app).strip()); sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; pm grant {APP} android.permission.RECORD_AUDIO; mkdir -p {DROP}; chmod 755 {DROP}; setprop debug.flatplay.vk 1")
def play(apk, label, seconds):
    sh(f"am force-stop {APP}"); adb("push", apk, f"{DROP}/game.apk"); sh(f"chmod 644 {DROP}/game.apk"); time.sleep(2); adb("logcat", "-c")
    sh(f"am start -n {APP}/.Orders --es add {DROP}/game.apk --es open {name}")
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        time.sleep(3); text = adb("logcat", "-d", "-v", "threadtime")
        if re.search(r"through the mod|>>> \S*flatplay\S* <<<", text): break
    time.sleep(3); (out / f"{label}.txt").write_text(adb("logcat", "-d", "-v", "threadtime"), encoding="utf-8")
    (out / f"{label}.png").write_bytes(subprocess.run(["adb", "exec-out", "screencap", "-p"], capture_output=True).stdout)
    print(f"\n===== {label}")
    for line in (out / f"{label}.txt").read_text(encoding="utf-8").splitlines():
        if re.search(r" FlatMod *:| F DEBUG +: +(signal|Abort|#0[0-9]|pid)|Fatal signal|FATAL EXCEPTION|FlatPlay: (the game|there is|a crash|add)|calls for files are led", line): print("  ", line[31:260])
play(game, "as-made", 45)
for gadget in sorted(gadgets.glob("*.so")):
    mod = Path(f"{gadget.stem}-mod.apk")
    subprocess.run([sys.executable, Path(__file__).with_name("mod.py"), game, mod, "--gadget", gadget, "--script", gadget.with_name("unity.js")], check=True)
    play(mod, f"mod-{gadget.stem}", 90)
