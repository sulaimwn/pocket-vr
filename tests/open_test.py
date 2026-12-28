#!/usr/bin/env python3
"""Opens games inside the test app on a running emulator and looks at the screen.

  open_test.py pocket-vr.apk out/ [--demo demo-gles.apk ...] [--unity demo-unity.apk [--before older-pocket-vr.apk its-demo-unity.apk]] [--parts demo-parts.apks]
               [--mod demo-with-a-mod.apk ...] [--quake quakequest.apk]
  open_test.py pocket-vr.apk out/ --game any.apk [--data its-data.obb]
  open_test.py pocket-vr.apk out/ --games "bugdom vip"    free games by their names in games.json, or in the file that --list names;
                                                          --trace writes down more, --again opens each once more
  open_test.py pocket-vr.apk out/ --games screens         the app's own settings and the button maker

--arm: this is no emulator, but Android on an ARM processor: every game gets the app that phones get.
--angle draws with the OpenGL ES of Chrome's makers instead of the emulator's own, which
is older than what games for a headset ask for. A 32-bit game needs pocket-vr-x86_64.apk
beside pocket-vr.apk: the emulator's own ARM layer cannot run the translator.

A demo passes when its coloured squares are where the player should see them,
its picture is back after leaving, and nothing the app's own code did used a
hidden Android call. QuakeQuest is played with touches, with a picture of each step.
"""
import argparse, hashlib, json, math, re, struct, subprocess, sys, tempfile, time, zipfile
from pathlib import Path

APP = "com.flatplay.lab"
DROP = "/data/local/tmp/flat"
DENY = r"permission_deny\w*button"  # the second time it has another name
bad: list[str] = []


silent = 0


def adb(*a, raw=False):
    global silent
    try:
        out, silent = subprocess.run(["adb", *a], capture_output=True, timeout=180).stdout, 0
    except subprocess.TimeoutExpired:  # a busy emulator; one that stays silent is dead
        out, silent = b"", silent + 1
        print("no answer to", *a[:3], flush=True)
        if silent == 3: raise SystemExit("the emulator stopped answering")
    return out if raw else out.decode("utf-8", "replace").replace("\r\n", "\n")


def sh(command): return adb("shell", command)


def install(file, *how):
    """Android's refusal is in what adb complains of, not in what it answers. Without the app there is nothing to test."""
    for again in (True, False):
        told = subprocess.run(["adb", "install", *how, str(file)], capture_output=True, timeout=300)
        words = (told.stdout + told.stderr).decode("utf-8", "replace").strip()
        if "Success" in words: return words
        if again: time.sleep(20)
    raise SystemExit(f"{file} was not installed: {words}")


# The phone's log is followed into a file: a game that says much would push its start out of Android's own.
said, follower, start = Path(tempfile.mkdtemp()) / "log", None, 0


def log():
    """What was logged since the last forget()."""
    global follower
    if follower is None or follower.poll() is not None:
        follower = subprocess.Popen(["adb", "logcat", "-v", "threadtime", "-T", "1"], stdout=said.open("ab"), stderr=subprocess.DEVNULL)
        time.sleep(1)
    with said.open("rb") as file:
        file.seek(start)
        return file.read().decode("utf-8", "replace").replace("\r\n", "\n")


def forget():
    global start
    log(); time.sleep(0.5)  # for what is still on its way
    start = said.stat().st_size


def calm():
    """Android's question about a program that is not responding gets "Wait", as from a person: this machine
    is slow, and games wait for the focus that the question takes, whichever program it is about."""
    if "Not Responding" in sh("dumpsys window | grep mCurrentFocus"):
        print("not responding, waiting:", sh("dumpsys window | grep mCurrentFocus").strip()[:160], flush=True)
        tap("aerr_wait")


def until(pattern, seconds, meanwhile=lambda: None):
    end, seen, calmed = time.monotonic() + seconds, 0, time.monotonic()
    while time.monotonic() < end:
        meanwhile()
        text = log()
        if re.search(pattern, text[max(0, seen - 500):]): return True
        seen = len(text)
        if time.monotonic() > calmed + 6: calm(); calmed = time.monotonic()
        time.sleep(1)
    return False


def shot(name):
    """Keeps what the screen shows. A busy emulator sometimes hands out nothing at first."""
    for _ in range(4):
        png = adb("exec-out", "screencap", "-p", raw=True)
        if png.startswith(b"\x89PNG"): return (out / f"{name}.png").write_bytes(png)
        time.sleep(3)
    print(f"no picture of {name}", flush=True)


def picture(name):
    """The same, and what colour is where."""
    shot(name)
    for _ in range(4):
        raw = adb("exec-out", "screencap", raw=True)
        w, h = struct.unpack_from("<II", raw) if len(raw) > 8 else (0, 0)
        if w * h and len(raw) >= w * h * 4:
            body = raw[len(raw) - w * h * 4:]
            return w, h, lambda x, y: tuple(body[(int(y) * w + int(x)) * 4:][:3])
        time.sleep(3)
    return 0, 0, None


def orders(**extras):
    forget()
    sh(f"am start -n {APP}/.Orders " + " ".join(f"--es {k} '{v}'" for k, v in extras.items()))


def push(file):
    sh(f"mkdir -p {DROP}; chmod 755 {DROP}")
    adb("push", str(file), f"{DROP}/{file.name}")
    sh(f"chmod 644 {DROP}/{file.name}")
    return f"{DROP}/{file.name}"


def keep(name):
    text = log()
    (out / f"{name}-log.txt").write_text(text, encoding="utf-8")
    lines = text.splitlines()
    print(f"--- {name}", flush=True)
    for line in [l for l in lines if re.search(r" (FlatPlay|FlatPhone|FlatDemo) *:", l)][:60]: print("  " + line[31:230])
    ours = set(re.findall(r"Start proc (\d+):" + re.escape(APP), text))
    mine = [l for l in lines if l.split()[2:3] and l.split()[2] in ours]
    for line in [l for l in mine if re.search(r"AndroidRuntime: |F DEBUG|F libc|Accessing hidden", l)][:40]: print("  ! " + line[31:260])
    return text


# Where the demo's squares are, for eyes 1.6 m up and a 75 degree view.
SQUARES = {"red ahead": ((255, 0, 0), (0, 1.65, -3)), "the left eye's room": ((39, 48, 69), (0.45, 2.35, -3)), "white panel": ((255, 255, 255), (0.9, 2.08, -3)),
           "orange panel": ((255, 149, 0), (0.9, 1.92, -3)), "flipped panel": ((255, 149, 0), (-0.9, 2.08, -3))}
SURFACE = {"Android's surface": ((0, 200, 100), (0, 2.68, -3)), "its lower half": ((150, 0, 200), (0, 2.52, -3))}  # not the older system's
SKY = {"the sky ahead": ((255, 149, 0), (0, 1.9, -1)), "its lower half": ((255, 0, 0), (0, 1.3, -1)), "its right side": ((0, 255, 255), (0.65, 2.1, -1))}
CURVED = {"curved panel": ((255, 0, 255), (0, 2.8, -3)), "its lower half": ((0, 255, 255), (0, 2.6, -3))}  # only the older system's


def squares(name, wanted=None, eyes=1.6):
    w, h, at = picture(name)
    if not at: return bad.append(f"{name}: the emulator gave no picture")
    if w <= h: return bad.append(f"{name}: the game is not on its side")
    half = h / 2 / math.tan(math.radians(37.5))
    for what, (color, (x, y, z)) in (wanted or {**SQUARES, **(CURVED if "vrapi" in name else SURFACE)}).items():
        seen = at(w / 2 + x / -z * half, h / 2 - (y - eyes) / -z * half)
        if "left eye" in what and re.search(r"left eye's own picture starts with (?!3\d 4\d [67]\d)", log()):
            print(f"{name}: this emulator draws the right eye over the left one"); continue
        if all(abs(a - b) <= 12 for a, b in zip(seen, color)): continue
        line = f"{name}: {what} should be {color}, it is {seen}"
        if not wanted and what in SURFACE and android < 31: print(line, "(Android 11's emulator shows no such picture)")
        else: bad.append(line)


def demo(source, package, name):
    orders(add=source, open=package)
    if not until(r"FlatDemo.*(frame 120|game failed)|FATAL EXCEPTION.*\n.*Process: com.flatplay|the game stopped", 90) or not re.search("FlatDemo.*frame 120", log()):
        picture(f"{name}-stuck")
        keep(name)
        return bad.append(f"{name}: it did not run")
    squares(name)
    if "vrapi" not in name: led(name)
    elif "the rules of its age hold" not in log(): bad.append(f"{name}: Android holds it to the rules of newer programs: {re.findall(r'FlatDemo *: (failed: .*)', log())}")
    if "vulkan" in name: crouches(name, 158, 124)
    for _ in range(2):  # opens and closes
        sh("input keyevent KEYCODE_BACK"); time.sleep(2)
    if not until(r"FlatPlay *: the menu opens", 5): bad.append(f"{name}: Back does not open the menu")
    hidden(name)
    forget()  # a game may have been away for a moment while it started
    sh("input keyevent KEYCODE_HOME")
    left = time.monotonic()
    if until(r"FlatDemo.*state 6", 60): print(f"{name}: left after {time.monotonic() - left:.0f}s")
    else:
        (out / f"{name}-leaving.txt").write_text(log(), encoding="utf-8"); picture(f"{name}-leaving")
        bad.append(f"{name}: leaving did not stop its session")
    orders(); time.sleep(4)
    if not tap_text("Continue"): bad.append(f"{name}: the game cannot be continued")
    elif not until(r"FlatDemo.*state 5", 30): bad.append(f"{name}: continuing did not bring it back")
    pid = sh(f"pidof {APP}:game").strip()
    print(f"{name}: game process {pid}")
    hidden(name)
    keep(name)


def hidden(name):
    """All of a demo's code is ours, as the app's is: none of it may call what Android hides."""
    ours = sh(f"pidof {APP} {APP}:game").split()
    for line in log().splitlines():
        if "Accessing hidden" in line and line.split()[2] in ours: bad.append(f"{name}: a hidden Android call: {line[31:200]}")


def crouches(name, x, y):
    """The button that is x and y dp from the lower right corner: a tap takes the player down, the next one up again."""
    w, h, _ = picture(f"{name}-up")
    d = int(re.search(r"(\d+)\s*$", sh("wm density")).group(1)) / 160
    ahead = {what: SQUARES[what] for what in ("red ahead", "white panel", "orange panel", "flipped panel")}
    for step, eyes in (("crouched", 0.6 * 1.6), ("up-again", 1.6)):
        sh(f"input tap {w - x * d:.0f} {h - y * d:.0f}"); time.sleep(1.5)
        squares(f"{name}-{step}", ahead, eyes)


def led(name):
    """Did the demo find its files by the places that games write by hand?"""
    said = log()
    wrong = re.findall(r"FlatDemo *: (failed: .*)", said)
    if not wrong and "paths written by hand lead to the game's folders" in said: return True
    if wrong or re.search(r"FlatPlay *: opening ", said): bad.append(f"{name}: paths written by hand lead nowhere: {wrong}")
    else: print(f"{name}: the log does not go back to its start")
    return False


def starts(times):
    """Some games ask for their files as soon as they run: are they led there however busy the phone is?"""
    orders(add="demo", open="com.flatplay.demo.vulkan")
    if not until(r"FlatDemo *: state 1", 60): return bad.append("starts: the demo did not run")
    seen = []
    for i in range(times):
        sh(f"am force-stop {APP}"); time.sleep(1)
        load = subprocess.Popen(["adb", "shell", "for i in 1 2 3 4 5 6 7 8; do timeout 12 sh -c 'while :; do :; done' & done; wait"])
        orders(open="com.flatplay.demo.vulkan")
        until(r"FlatDemo *: (paths written by hand|failed:|state 1)", 40)
        seen.append("ok" if led(f"start {i + 1}") else "NO")
        load.wait()
    print("busy starts:", *seen, flush=True)


def sky(source, package, name):
    """A cube around the player, which few games draw and many native ones insist on."""
    sh("setprop debug.flatdemo.show cube")
    orders(add=source, open=package)
    if until(r"FlatDemo.*(frame 120|game failed)", 90): squares(name, SKY)
    else: bad.append(f"{name}: it did not run")
    keep(name)
    sh("setprop debug.flatdemo.show ''")


def tap(what):
    """Presses a button of Android's own by its name in the layout, or by a pattern for it, until it is gone: a question that is still
    on its way in feels nothing."""
    end, pressed = time.monotonic() + 40, 0
    while time.monotonic() < end and pressed < 6:
        # Without the last one: what an earlier step saw is no place to press now.
        sh("rm -f /data/local/tmp/ui.xml; uiautomator dump /data/local/tmp/ui.xml >/dev/null 2>&1")
        seen = sh("cat /data/local/tmp/ui.xml")
        found = re.search(r'resource-id="[^"]*' + what + r'"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', seen)
        if found:
            x0, y0, x1, y1 = map(int, found.groups())
            sh(f"input tap {(x0 + x1) // 2} {(y0 + y1) // 2}"); pressed += 1
        elif pressed and "<hierarchy" in seen: return True
        time.sleep(1)
    return pressed > 0


def see(what, seconds=30):
    """Where something with this text or description is on the screen now; None when it does not come."""
    end = time.monotonic() + seconds
    while True:
        sh("rm -f /data/local/tmp/ui.xml; uiautomator dump /data/local/tmp/ui.xml >/dev/null 2>&1")
        found = re.search(r'(?:text|content-desc)="' + what + r'"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', sh("cat /data/local/tmp/ui.xml"))
        if found:
            x0, y0, x1, y1 = map(int, found.groups())
            return (x0 + x1) // 2, (y0 + y1) // 2
        if time.monotonic() > end: return None
        time.sleep(1)


def tap_text(what):
    at = see(what)
    if at: sh(f"input tap {at[0]} {at[1]}")
    else: picture("no-" + re.sub(r"\W+", "-", what).strip("-").lower())
    return bool(at)


def screens():
    """The settings and the button maker, as a player uses them: a profile of their own, a button more, the figure that does
    what it says, and a game played with it."""
    step = 0
    def look(name):
        nonlocal step
        step += 1
        shot(f"screens-{step:02}-{name}")
    def go(what, name="", wait=1.5):
        if not tap_text(what): return bad.append(f"screens: there is no {what}")
        time.sleep(wait)
        if name: look(name)
    d = int(re.search(r"(\d+)\s*$", sh("wm density")).group(1)) / 160
    orders(add="demo", open="com.flatplay.demo.vulkan")
    if not until(r"FlatDemo.*frame 120", 90): bad.append("screens: the demo did not run")
    w, h, _ = picture("screens-size"); w /= d; h /= d  # in dp, held sideways as the game is
    corner = lambda x, y: f"{(w - x) * d:.0f} {(h - y) * d:.0f}"
    sh(f"am force-stop {APP}"); orders(); time.sleep(4); look("library")
    go("Settings", "settings")
    go('[^"]*Make your own', "name"); go("OK", "like")
    go('[^"]*like Shooter', "editor", 4)
    go('[^"]*Add', "picker"); go("Lie down", "lies"); go("Guns"); go("Reload", "reloads", 0.5); go("Body"); go("Lie down"); go("Use this", "button")
    go("\u2713"); go("Hands", "hands"); go("\u2713")
    go('[^"]*Try'); sh(f"input tap {corner(262, 110)}"); time.sleep(1); look("tried")
    go('[^"]*Go on changing'); go('[^"]*Done', "profile", 3)
    go("Use it for a game", "games"); go('[^"]*[Dd]emo[^"]*'); go("OK", "chosen")
    kept = sh(f"su 0 cat /data/data/{APP}/files/controls/my-controls.txt /data/data/{APP}/files/controls/games")
    print(kept)
    for wanted in ("name My controls", "tap lie", "like shooter", "com.flatplay.demo.vulkan=my-controls"):
        if wanted not in kept: bad.append(f"screens: the profile was not kept: {wanted}")
    orders(open="com.flatplay.demo.vulkan")
    if not until(r"FlatDemo.*frame 120", 90): bad.append("screens: the demo did not run with it")
    time.sleep(3); look("game")
    crouches("screens-game", 262, 110)
    # Over a game the app's own window cannot be read: by where things are (PhoneMenu, PadEditor), in dp.
    press = lambda x, y, name="", wait=1.5: (sh(f"input tap {x * d:.0f} {y * d:.0f}"), time.sleep(wait), name and look(name))
    low, wide = h / 2 + 139, w - 40  # the last line of the editor's card
    press(w / 2, 36, "menu"); press(w / 2 + 96, 159, "game-editor"); press(w / 2, low - 138, "game-picker")
    press(14 + (wide * 1.9 / 2.9 - 24) / 8, 97, "game-crouches"); press(26 + wide * 2.4 / 2.9, h - 32, "game-button")
    sh("input keyevent KEYCODE_BACK"); time.sleep(1.5); press(w / 2, low - 184, "game-changed", 3)
    kept = sh(f"su 0 cat /data/data/{APP}/files/controls/my-controls.txt")
    if kept.count("tap crouch") != 2: bad.append("screens: the button made over the game was not kept")
    crouches("screens-game-again", 262, 110)
    press(w / 2, 36); press(w / 2 - 98, 159, "profiles")
    for i in range(1, 9): sh(f"input swipe {w * d / 2:.0f} {h * d * 0.83:.0f} {w * d / 2:.0f} {h * d * 0.28:.0f} 300"); time.sleep(0.7)
    look("profiles-end")
    keep("screens")


def unity(apk):
    """A game that starts as Unity's do: it checks its surroundings, then asks for the microphone itself."""
    sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow")
    file = push(apk)
    data = "main.7.com.flatplay.demo.unity.obb"
    sh(f"head -c 3000000 /dev/urandom > {DROP}/{data}; chmod 644 {DROP}/{data}")
    for answer, button in (("refused", DENY), ("allowed", "permission_allow_foreground_only_button")):
        # The second time only the game is new: its data file stays.
        orders(add=f"{DROP}/{data},{file}" if answer == "refused" else file, open="com.flatplay.demo.unity")
        name = f"unity-{answer}"
        if not until(r"REQUEST_PERMISSIONS|FATAL EXCEPTION.*\n.*Process: com.flatplay", 60): bad.append(f"{name}: it did not ask")
        if not tap(button): bad.append(f"{name}: Android showed no question")
        if not until(r"checks held, \d+ failed, microphone " + answer, 60): bad.append(f"{name}: it did not get its answer")
        if f"data files: [{data}]" not in log(): bad.append(f"{name}: it does not find its data file")
        time.sleep(1); picture(name)
        sh("input keyevent KEYCODE_BACK")
        if not until(r"FlatDemo *: asked to go back", 10): bad.append(f"{name}: Back does not reach the game's own screen")
        for line in re.findall(r"FlatDemo *: (FAILED .*)", keep(name)): bad.append(f"{name}: {line}")
    # It starts itself anew, by a screen that ends the game's process; and one that ends at once is not opened over and over.
    sh("setprop debug.flatdemo.do restart"); orders(open="com.flatplay.demo.unity")
    if not until(r"FlatDemo *: started anew with a word for the next time", 90): bad.append("unity-anew: it did not start itself anew"); shot("unity-anew")
    keep("unity-anew")
    def woken(name):
        """Now and then Android begins the game's process by itself and has no screen for it: that ends again."""
        # Within 15 seconds after the last start it would count as Android's repeating of that (Running.repeats).
        sh(f"am force-stop {APP}"); time.sleep(16)
        orders(wake="1")
        if not until(r"no screen came: this process ends", 40): bad.append(f"{name}: a process without a screen stays")
        time.sleep(3)
        if sh(f"pidof {APP}:game").strip(): bad.append(f"{name}: the process is still there")
        keep(name)
    # A set-up in a process of its own outlives the end of the game's first one, which begins anew afterwards (PhoneScreen.outlives).
    # An emulator's ARM layer hides the library from us by which Android ends a process.
    for how, place in (("setup", "used"), ("setup-exit", "new"), ("setup-both", "new")) if args.arm else ():
        sh(f"setprop debug.flatdemo.do {how}; am force-stop {APP}"); time.sleep(5)
        orders(open="com.flatplay.demo.unity")
        if not until(r"FlatDemo *: started anew with after the set-up", 90): bad.append(f"unity-{how}: the game did not begin after its set-up"); shot(f"unity-{how}")
        for line in (f"the set-up is still there, in a {place} process", "the game begins in a new process"):
            if line not in log(): bad.append(f'unity-{how}: nothing says "{line}"')
        for line in re.findall(r"FlatDemo *: (FAILED .*)", keep(f"unity-{how}")): bad.append(f"unity-{how}: {line}")
    if args.arm:
        # When the player quits the game long after its set-up closed, that is not the late end of the set-up's process, and an error never is.
        for how, last in (("setup-crash", "the game stopped with an error in main"), ("setup-quit", "the player quits")):
            sh(f"setprop debug.flatdemo.do {how}; am force-stop {APP}"); time.sleep(5)
            orders(open="com.flatplay.demo.unity")
            if not until(last, 90): bad.append(f"unity-{how}: the game did not get that far"); shot(f"unity-{how}")
            time.sleep(8)
            if "goes on in another" in log() or sh(f"pidof {APP}:game").strip(): bad.append(f"unity-{how}: the game is not over then")
            keep(f"unity-{how}")
        woken("unity-wake-later")
        # A menu stays while its options, which end a process of their own each time, are open three times.
        sh(f"setprop debug.flatdemo.do options; am force-stop {APP}"); time.sleep(5)
        orders(open="com.flatplay.demo.unity")
        if not until(r"FlatDemo *: the menu is there, its options were open 3 times", 60): bad.append("unity-options: the menu is gone"); shot("unity-options")
        keep("unity-options")
    for how in ("quit", "leave"):  # before there is a screen, and with the first one
        sh(f"setprop debug.flatdemo.do {how}; am force-stop {APP}"); time.sleep(5)
        orders(open="com.flatplay.demo.unity"); time.sleep(12)
        count = len(re.findall(rf"Start proc \d+:{re.escape(APP)}:game", log()))
        if count > 2: bad.append(f"unity-{how}: Android opened it {count} times")
        if not see('[^"]*closed itself before it showed a picture[^"]*', 20): bad.append(f"unity-{how}: the library does not say why it is back")
        shot(f"unity-{how}"); keep(f"unity-{how}")
    # The library says afterwards what it said before.
    woken("unity-wake"); orders()
    if not see('[^"]*closed itself before it showed a picture[^"]*', 20): bad.append("unity-wake: the library does not say any more why the game closed")
    shot("unity-wake")
    sh("setprop debug.flatdemo.do ''")


def mod(apk):
    """A mod made with Frida does in here what it does in an installed game (tests/mod/mod.js)."""
    sh(f"am force-stop {APP}; appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; pm grant {APP} android.permission.RECORD_AUDIO")
    orders(add=push(apk), open="com.flatplay.demo.unity")
    until(r"FlatMod *: 14 held, 0 failed|>>> \S*flatplay\S* <<<", 60)
    text = keep(apk.stem)
    if ">>> com.flatplay.lab:game <<<" in text: bad.append(f"{apk.stem}: the game crashed with the mod in it")
    if not re.search(r"FlatMod *: 14 held, 0 failed", text): bad.append(f"{apk.stem}: not all that the mod tries worked")
    for line in re.findall(r"(?:FlatMod|FlatDemo) *: (FAILED .*)", text): bad.append(f"{apk.stem}: {line}")
    if "its word: changed by a mod, before: as its maker wrote it, its number: 8" not in text: bad.append(f"{apk.stem}: the mod changed nothing in the game")
    if "dlopen is Android's own" not in text: bad.append(f"{apk.stem}: a library of the game's does not find Android's dlopen while it is loaded")
    shot(apk.stem)


def parts(apks):
    """A game that a store cut into several APKs: in one archive, picked one by one with the base last, and one part alone."""
    folder = Path(tempfile.mkdtemp())
    with zipfile.ZipFile(apks) as archive: archive.extractall(folder)
    loose = sorted(folder.glob("split_*.apk"), reverse=True) + [folder / "base.apk"]
    for name, files in (("parts-archive", [apks]), ("parts-picked", loose)):
        sh(f"am force-stop {APP}; pm clear {APP}; appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow")
        time.sleep(6)  # Android is still busy with the end of its screens
        orders(add=",".join(push(file) for file in files), open="com.flatplay.demo.unity")
        tap(DENY)
        if not until(r"checks held, \d+ failed", 90): bad.append(f"{name}: it did not open"); shot(name)
        if "is ready, from 3 files" not in log(): bad.append(f"{name}: it was not put together from its base and two parts")
        for line in re.findall(r"FlatDemo *: (FAILED .*)", keep(name)): bad.append(f"{name}: {line}")
    sh(f"am force-stop {APP}; pm clear {APP}"); time.sleep(6)
    orders(add=push(loose[0]), open="com.flatplay.demo.unity")
    if not until(r"add: This is one part of a game that comes in several", 30): bad.append("parts: one alone is not told as such"); keep("parts-alone")
    shot("parts-alone")


def updated(before, old, apk):
    """Games that an older version of the app added, and what they saved, live through its update.
    That version gets the test game of its own time; it may not know what today's asks for."""
    files = f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow"
    adb("uninstall", APP)
    print("before:", install(before), flush=True); time.sleep(15); sh(files)
    orders(add=push(old), open="com.flatplay.demo.unity")
    tap(DENY)
    if not until(r"checks held", 60): bad.append("update: the older version did not open the game")
    keep("before-update")
    sh("input keyevent KEYCODE_HOME"); time.sleep(3)
    print("after:", install(args.app, "-r"), flush=True); time.sleep(10); sh(files)
    # As from Android's list of what was open last, before the library has seen the game again.
    forget(); sh(f"su 0 am start -n {APP}/.GameActivity")
    if not until(r"the game's start screen is up|FATAL EXCEPTION", 40): print("it did not open from outside the library")
    outside = log(); keep("after-update-outside"); sh(f"am force-stop {APP}"); time.sleep(3)
    orders(open="com.flatplay.demo.unity")
    tap(DENY)
    if not until(r"checks held", 60): bad.append("update: the game no longer opens"); shot("after-update")
    # The first opening after the update tells: it saves anew itself.
    if re.findall(r"saved before: (.*)", outside + log())[:1] != ["7 1 1"]: bad.append("update: what the older version saved is gone")
    for line in re.findall(r"FlatDemo *: (FAILED .*)", keep("after-update")): bad.append(f"update: {line}")
    orders(add=push(apk), open="com.flatplay.demo.unity")  # and the game is updated, too
    tap(DENY)
    if not until(r"checks held", 60): bad.append("update: the game's own update does not open")
    if "saved before: 7 1 1" not in log(): bad.append("update: what the game saved is gone")
    shot("updated")
    for line in re.findall(r"FlatDemo *: (FAILED .*)", keep("updated")): bad.append(f"update: {line}")
    adb("uninstall", APP)
    print("fresh:", install(args.app), flush=True); time.sleep(10)


def quake(apk):
    d = int(re.search(r"(\d+)\s*$", sh("wm density")).group(1)) / 160
    w, h = 1560, 720
    left = lambda x, y: f"{x * d:.0f} {h - y * d:.0f}"
    right = lambda x, y: f"{w - x * d:.0f} {h - y * d:.0f}"
    press = lambda at, ms=150: sh(f"input swipe {at} {at} {ms}")
    sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow; mkdir -p /sdcard/QuakeQuest")
    # An emulator's ARM layer does not pass on the folder Quake's own code sets.
    sh("echo 'quake -basedir /sdcard/QuakeQuest -condebug' > /sdcard/QuakeQuest/commandline.txt")
    orders(add=push(apk), open="com.drbeef.quakequest")
    if not until(r"FlatPhone.*session state 5|FATAL EXCEPTION.*\n.*Process: com.flatplay|the game stopped", 90) or "session state 5" not in log():
        picture("quake-stuck")
        keep("quake")
        return bad.append("quake: it did not start")
    time.sleep(12); picture("quake-1-start")
    press(f"{w / 2 + 56 * d:.0f} {36 * d:.0f}"); time.sleep(3); picture("quake-2-menu")
    press(right(56, 62)); time.sleep(3); press(right(56, 62)); time.sleep(16); picture("quake-3-new-game")  # A, in the Shooter profile
    sh(f"input swipe {left(96, 92)} {left(96, 137)} 2500"); time.sleep(1); picture("quake-4-walked")
    press(right(126, 112), 900); picture("quake-5-fired")
    sh(f"input swipe {w * 2 // 3} {h // 2} {w // 3} {h // 2} 800"); time.sleep(1); picture("quake-6-looked")
    keep("quake")
    if "player entered the game" not in sh("cat /sdcard/QuakeQuest/id1/qconsole.log"): bad.append("quake: no game was started")


def threads(name):
    """What every thread of the game is doing or waiting for."""
    (out / f"{name}.txt").write_text(sh(f"pid=$(pidof {APP}:game); su 0 debuggerd -b $pid; su 0 debuggerd -j $pid"), encoding="utf-8")


def again(times):
    """Opens the same game over and over: does it always get to its first picture?"""
    kept = out / "game-log.txt"
    found = re.search(r"FlatPlay *: opening .* \(([\w.]+)\)", kept.read_text(encoding="utf-8")) if times and kept.exists() else None
    took = []
    for i in range(times if found else 0):
        sh(f"am force-stop {APP}"); time.sleep(3)
        orders(open=found.group(1))
        begin = time.monotonic()
        if until("the game's picture is on the screen", 90):
            took.append(f"{time.monotonic() - begin:.0f}s")
            continue
        time.sleep(5); shot(f"again-{i}-stuck"); threads(f"again-{i}-threads"); keep(f"again-{i}")
        took.append("never")
        bad.append(f"start {i + 1} of {times} showed no picture")
    print("started again:", *took, flush=True)


def game(apk, data, flat=False):
    """Any game: does it reach the screen, does it live on, and what do its first minutes look like?
    A flat one starts with a menu of its own on the phone's screen, and plays in VR only later."""
    stick, a, trigger, menu = "168 559", "1374 612", "1455 331", "878 63"
    asked, wait = time.monotonic(), 240
    press = lambda at, ms=200: sh(f"input swipe {at} {at} {ms}")
    sh(f"appops set --uid {APP} MANAGE_EXTERNAL_STORAGE allow")
    orders(add=",".join([push(apk)] + [push(file) for file in data]), open="it", controls="standard")  # where the presses are
    over = r"FATAL EXCEPTION.*\n.*Process: com.flatplay|the game stopped|the game closed itself|Fatal signal|no way to open|could not be added|FlatPlay: add: This"
    ended = lambda: not sh(f"pidof {APP}:game").strip()
    weighed = []
    def weigh():
        """A game that takes memory without end: what do its threads do while it does?"""
        now = re.search(r"VmRSS:\s+(\d+)", sh(f"cat /proc/$(pidof {APP}:game)/status 2>/dev/null"))
        if now and int(now[1]) > 2_500_000 and len(weighed) < 3:
            weighed.append(int(now[1]) >> 10); print(f"it holds {weighed[-1]} MB", flush=True); threads(f"memory-{len(weighed)}")
    if flat:
        if until(over, 60) or ended(): bad.append("it ended")
        shot("1-menu"); keep("game")
        return
    # Unity says so where the graphics are software, as they are here, and goes on when it is told to.
    if not until(r"the game's picture is on the screen|" + over, 45, weigh) and see("Your device does not match the hardware requirements[^\"]*", 0): tap_text("(?:Continue|CONTINUE)")
    if not until(r"the game's picture is on the screen|" + over, wait, weigh) or "picture is on the screen" not in log():
        time.sleep(5)  # for what Android tells about a crash
        shot("1-stuck"); keep("game")
        if not ended(): threads("threads")
        return bad.append("it showed no picture")
    print(f"its first picture came after {time.monotonic() - asked:.0f}s", flush=True)
    time.sleep(15); shot("1-start")
    for i, (what, do) in enumerate((("waited", lambda: time.sleep(20)), ("pressed-a", lambda: press(a)), ("pressed-a-again", lambda: press(a)),
                                    ("trigger", lambda: press(trigger)), ("menu-button", lambda: press(menu)), ("a-third", lambda: press(a)),
                                    ("stick-up", lambda: sh(f"input swipe {stick} 168 480 4000")), ("stick-right", lambda: sh(f"input swipe {stick} 247 559 3000"))), 2):
        do(); time.sleep(6); calm()
        shot(f"{i}-{what}")
        if ended():
            bad.append(f"it ended after: {what}")
            break
    keep("game")
    if not re.search("Showing the game on the screen", log()): bad.append("no picture reached the screen")
    if ended() or bad: return
    # The player leaves it, for a call maybe, and comes back.
    sh("input keyevent KEYCODE_HOME"); time.sleep(8)
    orders(); time.sleep(3)
    if ended():
        time.sleep(5); keep("back")
        return bad.append("it ended while the player was away")
    if not tap_text("Continue"): bad.append("the library does not offer to go back to it")
    else:
        end = time.monotonic() + 90
        while "the game's picture is back" not in log() and not ended() and time.monotonic() < end: calm(); time.sleep(2)
        time.sleep(4); shot("10-back")
        if ended(): bad.append("it ended when the player came back")
        elif "the game's picture is back" not in log(): bad.append("no picture after the player came back"); threads("back-threads")
    keep("back")


def conformance(apk, plugins):
    """Khronos' own exam for an OpenXR runtime, opened as any game is. What needs a person is left out."""
    file = push(apk)
    for i, plugin in enumerate(plugins):
        sh(f"setprop debug.xr.conform.args 'exclude:[interactive] -G {plugin}'")
        if i: orders(open="org.khronos.openxr.cts")
        else: orders(add=file, open="it")
        until(r"Execution result|the game stopped|Fatal signal|could not be added", 1200)
        time.sleep(5)
        text = "\n".join(l[31:] for l in log().splitlines() if re.search(r" (OpenXR_Conformance|FlatPhone|FlatPlay|AndroidRuntime|DEBUG|libc) *:", l))
        (out / f"cts-{plugin}.txt").write_text(text, encoding="utf-8")
        result = re.search(r"Execution result .*", text)
        print(plugin, *re.findall(r"(?:test cases|assertions): .*", text), result.group(0) if result else "it did not finish", sep="\n  ", flush=True)
        if not result or " 0 failures" not in result.group(0).replace("(", " "): bad.append(f"{plugin}: {result.group(0) if result else 'it did not finish'}")


def drawn_by(angle):
    if angle: sh(f"settings put global angle_gl_driver_selection_pkgs {APP}; settings put global angle_gl_driver_selection_values angle")
    else: sh("settings delete global angle_gl_driver_selection_pkgs; settings delete global angle_gl_driver_selection_values")


def fetch(url, sha256):
    file = Path(url.rsplit("/", 1)[1])
    subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", str(file), url], check=True)
    with file.open("rb") as f: found = hashlib.file_digest(f, "sha256").hexdigest()
    if sha256 and found != sha256: raise ValueError(f"{url} is another file than it was: {found}")
    if not sha256: print(f"sha256 {found}  {url}", flush=True)  # a game that is only being looked at
    return file


def games(names):
    """Free games from their makers' own releases, each opened as it is in an app that was just installed."""
    global out, bad
    known = {g["name"]: g for g in json.loads(Path(__file__).with_name(args.list).read_text(encoding="utf-8"))}
    results, top, installed = {}, out, "arm64-v8a"
    sh("setprop debug.flatplay.vk 1")  # Vulkan is drawn in software here, and engines do not start with that (game_vulkan.h)
    time.sleep(20)  # until Android's sound service knows the app, too
    for name in names:
        print(f"=== {name}", flush=True)
        about, files = known[name], []
        out, bad = top / name, []
        out.mkdir(parents=True, exist_ok=True)
        try:
            files = [fetch(f["url"], f.get("sha256")) for f in [about, *about.get("data", [])]]
            cpu = "arm64-v8a" if args.arm else about.get("cpu", "arm64-v8a")
            app = args.app if cpu == "arm64-v8a" else args.app.with_stem(f"{args.app.stem}-{cpu}")
            grant = f"pm grant {APP} android.permission.RECORD_AUDIO"  # nobody is here to answer
            sh(f"am force-stop {APP}; pm clear {APP}; rm -rf {DROP}")
            if cpu != installed:
                print(install(app, "-r"), flush=True)
                time.sleep(20)
            installed = cpu
            sh(grant)
            drawn_by(about.get("angle", False))
            sh(f"setprop debug.venture.a32 '{args.trace or about.get('trace', '')}'")
            for name_, value in about.get("props", {}).items(): sh(f"setprop {name_} '{value}'")
            if "cts" in about: conformance(files[0], about["cts"])
            else: game(files[0], files[1:], about.get("flat", False))
            again(args.again)
            (out / "ends.txt").write_text(sh(f"dumpsys activity exit-info {APP}"), encoding="utf-8")
        except (subprocess.CalledProcessError, ValueError) as wrong: bad.append(str(wrong))
        for file in files: file.unlink()
        for name_ in about.get("props", {}): sh(f"setprop {name_} ''")
        results[name] = bad
        (top / "results.json").write_text(json.dumps(results, indent=1), encoding="utf-8")  # the next one may end the emulator
    out, bad = top, [f"{name}: {line}" for name, lines in results.items() for line in lines]
    for name, lines in results.items(): print(f"{name:14} {'; '.join(lines) or 'played'}")


p = argparse.ArgumentParser()
p.add_argument("app", type=Path); p.add_argument("out", type=Path)
p.add_argument("--demo", type=Path, action="append", default=[]); p.add_argument("--quake", type=Path)
p.add_argument("--mod", type=Path, action="append", default=[]); p.add_argument("--unity", type=Path); p.add_argument("--parts", type=Path); p.add_argument("--game", type=Path); p.add_argument("--data", type=Path, action="append", default=[])
p.add_argument("--angle", action="store_true"); p.add_argument("--arm", action="store_true"); p.add_argument("--games"); p.add_argument("--list", default="games.json"); p.add_argument("--trace", default=""); p.add_argument("--again", type=int, default=0); p.add_argument("--before", type=Path, nargs=2)
args = p.parse_args(); out = args.out; out.mkdir(parents=True, exist_ok=True)
sh("wm size 720x1560; wm density 280; settings put secure immersive_mode_confirmations confirmed")
print(install(args.app, "-r"))
drawn_by(args.angle)
android = int(sh("getprop ro.build.version.sdk"))
if args.games == "starts": starts(40)  # "Play some games" can look at this alone
elif args.games == "screens": screens()
elif args.games == "demos":  # what every build's run does with them, on whichever Android this is
    apks = args.app.parent
    args.demo, args.unity = [apks / "demo-gles.apk", apks / "demo-vrapi.apk"], apks / "demo-unity.apk"
    if (apks / "demo-parts.apks").exists(): args.parts = apks / "demo-parts.apks"
    demo("demo", "com.flatplay.demo.vulkan", "demo-vulkan")
elif args.games == "parts": parts(args.app.parent / "demo-parts.apks")
elif args.games: games(args.games.split())
elif args.game: game(args.game, args.data)
else: demo("demo", "com.flatplay.demo.vulkan", "demo-vulkan")
for apk in args.demo: demo(push(apk), "com.flatplay.demo." + apk.stem.split("-")[-1], apk.stem)
if args.demo:
    starts(6)
    sky("demo", "com.flatplay.demo.vulkan", "sky-vulkan")
    sky(push(args.demo[0]), "com.flatplay.demo.gles", "sky-gles")
    sky(push(args.demo[1]), "com.flatplay.demo.vrapi", "sky-vrapi")
    if not args.arm: screens()  # that one's screen does not turn back
if args.unity: unity(args.unity)
if args.parts: parts(args.parts)
for apk in args.mod: mod(apk)
# Android 11's emulator has an ARM layer that stops at one of Quake's instructions.
if args.quake and android > 30: quake(args.quake)
if args.before: updated(*args.before, args.unity)
orders(); time.sleep(3); picture("main-screen")
(out / "report.txt").write_text(sh(f"dumpsys activity exit-info {APP}"), encoding="utf-8")
for line in bad: print("FAIL", line)
print("passed" if not bad else f"{len(bad)} problems")
if follower: follower.terminate()
sys.exit(1 if bad else 0)
