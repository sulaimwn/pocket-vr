#!/usr/bin/env python3
"""One picture of all that a run saw: a row for each game, with its steps from left to right. sheet.py seen/"""
import json, sys
from pathlib import Path
from PIL import Image, ImageDraw

top, wide, high, line = Path(sys.argv[1]), 312, 144, 18
results = json.loads((top / "results.json").read_text()) if (top / "results.json").exists() else {}
rows = [(d.name, sorted(d.glob("*.png"), key=lambda p: (not p.name[0].isdigit(), p.name))[:9]) for d in sorted(top.iterdir()) if d.is_dir()]
if not rows: rows = [("", sorted(top.glob("*.png"))[:9]), ("", sorted(top.glob("*.png"))[9:18])]
rows = [(name, shots) for name, shots in rows if shots or name]
out = Image.new("RGB", (9 * wide, max(1, len(rows)) * (high + line)), "white")
draw = ImageDraw.Draw(out)
for i, (name, shots) in enumerate(rows):
    y = i * (high + line)
    draw.text((4, y + 3), f"{name}: {'; '.join(results.get(name, ['?'])) or 'played'}"[:400], fill="black")
    for k, shot in enumerate(shots):
        try: one = Image.open(shot).convert("RGB")
        except OSError: continue
        one.thumbnail((wide - 2, high))
        out.paste(one, (k * wide, y + line))
out.save(top / "sheet.jpg", quality=80)
