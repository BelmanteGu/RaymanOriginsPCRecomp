#!/usr/bin/env python3
"""The online co-op flow as a mock-up in the launcher's look: private/netplay_mock/online_mock.html (one file).

The pictures come from the user's own copy, as for tools/launcher_mock.py (whose helpers it uses): the game's Options
panels, planks, tabs and font02 from private/launcher_study (MAIN=<checkout> to read them from another checkout),
and a capture of two players in a level (private/cooptest_full, tools/netplay/cooptest.sh) as the game behind.
usage: python3 -I tools/netplay/online_mock.py   (numpy and Pillow)
"""
import importlib.util
import json
import os

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MAIN = os.environ.get("MAIN", ROOT)
spec = importlib.util.spec_from_file_location("lm", os.path.join(ROOT, "tools", "launcher_mock.py"))
lm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lm)
lm.S = os.path.join(MAIN, "private", "launcher_study")
lm.PNG = os.path.join(lm.S, "png")

tex = {n: lm.uri(Image.open(os.path.join(lm.PNG, n + ".png"))) for n in (
    "settingsbackbut", "settingscontrolbut", "settingscontrolbutsel", "settingscontrolsbg1", "settingsdisplaybg",
    "settingsplayerbut", "settingsplayerbutsel", "settingssoundbg", "settingscontrolsbg3")}
shot = os.path.join(ROOT, "private", "cooptest_full", "host", "frame_05500.ppm")
bg = Image.open(shot if os.path.exists(shot) else os.path.join(lm.S, "cap6", "frame_01300.ppm")).convert("RGB")
bg = bg.resize((2340, 1080), Image.LANCZOS)
# the room's layout on the 2340x1080 stage: each texture placed so that its opaque part fills the box (lm.place)
RY = [400 + i * 112 for i in range(4)]              # the four players' rows
geo = {
    "head": lm.place("settingscontrolsbg1", (430, 150, 1410, 286)),
    "panel": lm.place("settingscontrolsbg3", (430, 310, 1410, 860)),
    "side": lm.place("settingssoundbg", (1480, 310, 2000, 640)),
    "tab": [lm.place("settingsplayerbut", (478, y - 38, 590, y + 38)) for y in RY],
    "tabsel": [lm.place("settingsplayerbutsel", (478, y - 38, 590, y + 38)) for y in RY],
    "field": [lm.place("settingscontrolbut", (618, y - 34, 1362, y + 34)) for y in RY],
    "fieldsel": [lm.place("settingscontrolbutsel", (618, y - 34, 1362, y + 34)) for y in RY],
    "ipfield": lm.place("settingscontrolbutsel", (700, 340, 1640, 450)),
    "ry": RY,
}
fnt, fnt_png = lm.font()
html = open(os.path.join(ROOT, "tools", "netplay", "online_mock.html")).read()
for k, v in {"__BG__": lm.uri(bg, "JPEG", 88), "__FONT__": json.dumps(fnt), "__FONTPNG__": fnt_png,
             "__TEX__": json.dumps(tex), "__GEO__": json.dumps(geo)}.items():
    html = html.replace(k, v)
out = os.path.join(ROOT, "private", "netplay_mock", "online_mock.html")
os.makedirs(os.path.dirname(out), exist_ok=True)
open(out, "w").write(html)
print(out, len(html) // 1024, "KB")
