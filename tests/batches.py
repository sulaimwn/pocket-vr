#!/usr/bin/env python3
"""Which free games a run on GitHub plays, a few to a machine: "batches=[...]" for the workflow.

[games] in the commit's message means all of games.json, [games: bugdom vip] these. A run
started by hand says so itself. Without a word every run plays a 32-bit one: the other tests have none. Two kinds only come when they are named: the conformance test
([games: cts]), and games that need more than the machine has: "beyond" says what GitHub's
emulator lacks, "beyond_arm" the same for the ARM machine, which plays most of the others.
One that spoils the emulator for others comes at the end of its machine ("last").
"""
import json, os, re
from pathlib import Path

about = json.loads(Path(__file__).with_name(os.environ.get("LIST") or "games.json").read_text(encoding="utf-8"))
known = [g["name"] for g in about]
message = os.environ.get("MESSAGE", "")
asked = os.environ.get("ASKED") or " ".join(m or "all" for m in re.findall(r"\[games(?:: *([^\]]*))?\]", message)) or ("" if "[build only]" in message else "rtcw")
lacks = "beyond_arm" if os.environ.get("ANDROID", "").startswith("arm") else "beyond"
names = [name for word in asked.split() for name in ([g["name"] for g in about if "cts" not in g and lacks not in g] if word == "all" else [word])]
if asked in ("demos", "screens", "starts", "parts"): raise SystemExit(print(f'batches=["{asked}"]'))  # no games, but tests of our own
unknown = [n for n in names if n not in known]
if unknown: raise SystemExit(f"not in the list: {unknown}")
machines, last = -(-len(names) // int(os.environ.get("EACH") or 5)), {g["name"] for g in about if g.get("last")}
print("batches=" + json.dumps([" ".join(sorted(names[i::machines], key=last.__contains__)) for i in range(machines)]))
