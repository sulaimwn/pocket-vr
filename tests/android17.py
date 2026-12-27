#!/usr/bin/env python3
"""The test game on Android 17, by its log alone. The emulator of that Android brings its own system down as soon as anybody reads the
screen. Android itself does when one app takes the place of another, for its list of recent ones: half a second after the library has opened a
game. So the library opens each case once, and from then on it is opened from the home screen, of which Android keeps no picture.

  android17.py pocket-vr-x86_64.apk demo-unity-x86_64.apk out/ [demo-with-a-mod.apk ...]

It opens the test game as it is made, lets it end its process as set-ups do, and opens it with mods in it (tests/mod).
"""
import re, subprocess, sys, time
from pathlib import Path

APP, GAME, DROP = "com.flatplay.lab", "com.flatplay.demo.unity", "/data/local/tmp/flat"
TRIES = 8
names = sys.argv[1:].pop().split() if "--games" in sys.argv else []
if names: del sys.argv[-2:]
app, game, out, *mods = map(Path, sys.argv[1:])
out.mkdir(exist_ok=True)
bad: list[str] = []


def adb(*a):
    try: return subprocess.run(["adb", *map(str, a)], capture_output=True, timeout=200).stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    except subprocess.TimeoutExpired: return ""


def sh(command): return adb("shell", command)


def calm():
    """Waits until the system is up and has not been started anew for a while."""
    same, last = 0, []
    for _ in range(60):
        now = sh("pidof surfaceflinger; pidof system_server; getprop sys.boot_completed").split()
        same, last = (same + 1 if now == last and len(now) == 3 else 0), now
        if same == 4: return
        time.sleep(5)
    raise SystemExit("Android does not come to rest")


def play(name, apk, wanted, does=""):
    """Opens the game until its log has all that is wanted."""
    for turn in range(1, TRIES + 1):
        calm()
        sh(f"am force-stop {APP}; setprop debug.flatdemo.do '{does}'; mkdir -p {DROP}; chmod 755 {DROP}")
        if turn == 1: adb("push", apk, f"{DROP}/game.apk"); sh(f"chmod 644 {DROP}/game.apk")
        time.sleep(2); adb("logcat", "-c")
        sh(f"am start -n {APP}/.Orders --es add {DROP}/game.apk --es open {GAME}" if turn == 1 else f"su 0 am start -n {APP}/.GameActivity")
        end, text = time.monotonic() + 50, ""
        while time.monotonic() < end:
            time.sleep(3)
            text = adb("logcat", "-d", "-v", "threadtime") or text
            missing = [w for w in wanted if not re.search(w, text)]
            if not missing or f">>> {APP}:game <<<" in text or ">>> system_server <<<" in text: break
        (out / f"{name}-{turn}.txt").write_text(text, encoding="utf-8")
        missing = [w for w in wanted if not re.search(w, text)]
        print(f"{name}, try {turn}: " + ("all there" if not missing else f"not there: {missing}"), flush=True)
        for line in re.findall(r" (?:FlatMod|FlatDemo) *: (.*)", text): print("    ", line[:200])
        # A fault of ours counts in every try. What the system's own end breaks is not the game's doing: its process lives a little longer.
        for line in re.findall(r" (?:FlatMod|FlatDemo) *: (FAILED .*)", re.split(r"Fatal signal \d+ .*\(system_server\)", text)[0]): bad.append(f"{name}, try {turn}: {line}")
        if f">>> {APP}:game <<<" in text: bad.append(f"{name}, try {turn}: the game crashed")
        if not missing: break
    else: bad.append(f"{name}: never there: {missing}")
    sh(f"am force-stop {APP}; setprop debug.flatdemo.do ''")


def real(names):
    """Lab: free games as phones run them, by their logs."""
    import hashlib, json, urllib.request
    known = {g["name"]: g for file in ("scout.json", "games.json") for g in json.loads(Path(__file__).with_name(file).read_text(encoding="utf-8"))}
    print("processors:", sh("getprop ro.product.cpu.abilist").strip(), "bridge:", sh("getprop ro.dalvik.vm.native.bridge").strip(), flush=True)
    print(adb("uninstall", APP).strip(), adb("install", "-r", app.with_name("pocket-vr.apk")).strip(), flush=True)
    sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; pm grant {APP} android.permission.RECORD_AUDIO; setprop debug.flatplay.vk 1")
    picture = "the game's picture is on the screen"
    for name in names:
        about, files = known[name], []
        for i, f in enumerate([about, *about.get("data", [])]):
            file = Path(f"/tmp/{name}-{i}" + (".apk" if i == 0 else Path(f["url"]).suffix)); urllib.request.urlretrieve(f["url"], file); files.append(file)
        said = []
        for turn in range(1, 5):
            calm()
            sh(f"am force-stop {APP}; mkdir -p {DROP}; chmod 755 {DROP}")
            if turn == 1:
                if about.get("angle"): sh(f"settings put global angle_gl_driver_selection_pkgs {APP}; settings put global angle_gl_driver_selection_values angle")
                else: sh("settings delete global angle_gl_driver_selection_pkgs; settings delete global angle_gl_driver_selection_values")
                sh(f"rm -f {DROP}/*")
                for file in files: adb("push", file, f"{DROP}/{file.name}")
                sh(f"chmod 644 {DROP}/*")
            time.sleep(2); adb("logcat", "-c")
            sh(f"am start -n {APP}/.Orders --es add {','.join(f'{DROP}/{file.name}' for file in files)} --es open it" if turn == 1 else f"su 0 am start -n {APP}/.GameActivity")
            end, text = time.monotonic() + (90 if turn == 1 else 200), ""
            while time.monotonic() < end:
                time.sleep(4)
                text = adb("logcat", "-d", "-v", "threadtime") or text
                if re.search(picture + r"|>>> (com.flatplay.lab:game|system_server) <<<|the game stopped|the game closed itself|could not be added", text): break
            if picture in text: time.sleep(25); text = adb("logcat", "-d", "-v", "threadtime") or text
            (out / f"{name}-{turn}.txt").write_text(text, encoding="utf-8")
            how = "picture" if picture in text else "game crashed" if f">>> {APP}:game <<<" in text else "system fell" if ">>> system_server <<<" in text else "ended" if "the game stopped" in text or "closed itself" in text else "nothing"
            if how == "picture": how += f" ({', '.join(re.findall(r'([0-9.]+) pictures a second', text)[:2])} a second" + (", then a crash" if f">>> {APP}:game <<<" in text else "") + ")"
            said.append(how)
            if how.startswith("picture") or how in ("game crashed", "ended") and turn > 1: break
        for file in files: file.unlink()
        print(f"{name:16} {'; '.join(said)}", flush=True)


# With bars instead of gestures there is one reader less.
sh("cmd overlay enable-exclusive --category com.android.internal.systemui.navbar.threebutton; settings put secure navigation_mode 0"); calm()
print("Android", *sh("getprop ro.build.version.release; getprop ro.build.version.sdk_full; getprop ro.build.version.security_patch").split())
sh("settings put system screen_off_timeout 1800000; input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard; settings put secure immersive_mode_confirmations confirmed")
if names: real(names); raise SystemExit
print(adb("install", "-r", app).strip())
sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; pm grant {APP} android.permission.RECORD_AUDIO")
play("as-made", game, [r"\d+ checks held, 0 failed"])
# How the set-up goes on needs the library once more, so that is for other machines to show (unity-setup in open_test.py on the ARM machine).
for how in ("setup", "setup-exit"): play(how, game, [r"the game ended one of its processes, and goes on in another"], how)
for mod in mods: play(mod.stem, mod, [r"FlatMod *: its own class runs", r"dlopen is Android's own", r"its word: changed by a mod, before: as its maker wrote it, its number: 8", r"FlatMod *: 14 held, 0 failed"])
print("\n".join(["FAIL " + line for line in bad] + [f"{len(bad)} problems"]) if bad else "passed")
raise SystemExit(bool(bad))
