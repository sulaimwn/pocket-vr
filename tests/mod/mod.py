#!/usr/bin/env python3
"""Builds a mod into a game, as players do with a game of their own: Frida's official gadget, its settings and a script are laid beside the game's
libraries, one of these is told to load it, and the file is signed anew.

  mod.py game.apk out.apk --gadget frida-gadget.so --script mod.js [--by libword.so, or none when the game's Java code loads it] [--name libfrida-gadget.so]
"""
import argparse, json, os, shutil, subprocess, tempfile, zipfile
from pathlib import Path

p = argparse.ArgumentParser(); p.add_argument("game", type=Path); p.add_argument("out", type=Path)
p.add_argument("--gadget", type=Path, required=True); p.add_argument("--script", type=Path, required=True)
p.add_argument("--by", default="libmain.so"); p.add_argument("--name", default="libfrida-gadget.so")
a = p.parse_args()
home = os.environ.get("ANDROID_HOME")
tools = sorted(Path(home, "build-tools").iterdir())[-1] if home else None
def tool(name): return tools / name if tools else shutil.which(name)
with tempfile.TemporaryDirectory() as folder, zipfile.ZipFile(a.game) as game:
    work = Path(folder)
    abi = next(n.split("/")[1] for n in game.namelist() if n.startswith("lib/") and (a.by == "none" or n.endswith("/" + a.by)))
    new = {a.name: a.gadget.read_bytes(), a.name[:-3] + ".config.so": json.dumps({"interaction": {"type": "script", "path": "libmod.js.so"}}).encode(), "libmod.js.so": a.script.read_bytes()}
    carrier = work / a.by
    if a.by != "none":
        carrier.write_bytes(game.read(f"lib/{abi}/{a.by}"))
        subprocess.run(["patchelf", "--page-size", "16384", "--add-needed", a.name, carrier], check=True)
    with zipfile.ZipFile(work / "new.apk", "w") as out:
        for item in game.infolist():
            if item.filename.startswith("META-INF/") and item.filename.endswith((".SF", ".RSA", ".DSA", ".EC", ".MF")): continue
            data = carrier.read_bytes() if item.filename == f"lib/{abi}/{a.by}" else game.read(item)
            out.writestr(zipfile.ZipInfo(item.filename, (2026, 1, 1, 0, 0, 0)), data, item.compress_type)
        for name, data in new.items(): out.writestr(f"lib/{abi}/{name}", data, zipfile.ZIP_DEFLATED)
    key = work / "key"
    subprocess.run(["keytool", "-genkeypair", "-keystore", key, "-storepass", "for-this-run", "-alias", "key", "-keyalg", "RSA", "-validity", "30", "-dname", "CN=a mod"], check=True, capture_output=True)
    for pages in (["-P", "16"], ["-p"]):  # Ubuntu's own is older
        if not subprocess.run([tool("zipalign"), "-f", *pages, "4", work / "new.apk", work / "aligned.apk"], capture_output=True).returncode: break
    subprocess.run([tool("apksigner"), "sign", "--ks", key, "--ks-pass", "pass:for-this-run", "--ks-key-alias", "key", "--out", a.out, work / "aligned.apk"], check=True)
print(a.out, a.out.stat().st_size)
