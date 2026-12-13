#!/usr/bin/env python3
"""A launcher mock-up in the game's own look: private/launcher/launcher.html (one file, everything embedded).

What it is for: trying the new Android launcher's design on the PC before it is written in the app. The home screen is
the game's title menu (the scrolling red bars over the jungle), the settings screen is the game's Options screen
(Control / Display / Sound panels, Accept / Cancel), both with the port's own entries.
Where the pictures come from: the user's own copy of the game, never the repository. The jungle and the bars are
captures of the game running in this port (USF_HIDE_TEX skips the menu's atlases to get the scene behind it, see
docs/PROGRESS.md), the panels, fields, arrows, sliders, the font and the
logo / menu atlases are the game's textures and font02.fnt from bundle_PC.ipk; the logo and bar animations are the
game's own (tools/geo_anim.py: private/launcher/logo.json.gz, bars.json.gz); the music is the game's
mus_menu_main.wav (private/launcher/menu_music.ogg). The channel logo is runtime/assets/brand/canal_logo.jpg.
usage: python3 -I tools/launcher_mock.py   (a Python with numpy and Pillow)
"""
import base64
import io
import json
import os
import re
import shutil

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
S = os.path.join(ROOT, "private", "launcher_study")
PNG = os.path.join(S, "png")
OUT = os.path.join(ROOT, "private", "launcher", "launcher.html")


def uri(im, fmt="PNG", q=88):
    b = io.BytesIO()
    im.save(b, fmt, quality=q) if fmt == "JPEG" else im.save(b, fmt, optimize=True)
    return "data:image/%s;base64,%s" % (fmt.lower(), base64.b64encode(b.getvalue()).decode())


def opaque_box(im):
    a = np.asarray(im.convert("RGBA"))[..., 3] > 128
    ys, xs = np.nonzero(a.any(1))[0], np.nonzero(a.any(0))[0]
    return xs.min(), ys.min(), xs.max() + 1, ys.max() + 1


def place(name, box):
    """CSS box for texture `name` so that its opaque part covers `box` (x0, y0, x1, y1) on the 2340x1080 stage."""
    im = Image.open(os.path.join(PNG, name + ".png"))
    ox0, oy0, ox1, oy1 = opaque_box(im)
    sx, sy = (box[2] - box[0]) / (ox1 - ox0), (box[3] - box[1]) / (oy1 - oy0)
    return [round(box[0] - ox0 * sx, 1), round(box[1] - oy0 * sy, 1), round(im.width * sx, 1), round(im.height * sy, 1)]


def font():
    chars = {}
    for line in open(os.path.join(S, "misc", "fonts", "font02.fnt"), encoding="utf-8"):
        if line.startswith("char "):
            v = dict(re.findall(r"(\w+)=(-?\d+)", line))
            chars[int(v["id"])] = [int(v[k]) for k in ("x", "y", "width", "height", "xoffset", "yoffset", "xadvance")]
    a = Image.open(os.path.join(PNG, "font02_0.png")).convert("RGBA")
    return {"chars": chars, "line": 110, "base": 89}, uri(a)


def main():
    tex = {n: uri(Image.open(os.path.join(PNG, n + ".png"))) for n in (
        "settingsarrowleft", "settingsarrowleftsel", "settingsarrowright", "settingsarrowrightsel", "settingsbackbut",
        "settingscontrolbut", "settingscontrolbutsel", "settingscontrolsbg1", "settingscontrolsbg2", "settingscontrolsbg3",
        "settingsdisplaybg", "settingsplayerbut", "settingsplayerbutsel", "settingsslider", "settingssliderbg",
        "settingssliderbgsel", "settingsslidersel", "settingssoundbg", "settingswindowbut", "settingswindowbutsel")}
    bg = Image.open(os.path.join(S, "cap6", "frame_01300.ppm")).convert("RGB")
    bg_title = Image.open(os.path.join(S, "anim", "frame_01322.ppm")).convert("RGB")   # title scene, logo hidden
    L = os.path.join(ROOT, "private", "launcher")
    b64 = lambda path: base64.b64encode(open(path, "rb").read()).decode()
    geo = {   # measured on the game's Options screen at 2340x1080 (private/launcher_study/cap4)
        "ctrlhead": place("settingscontrolsbg1", (448, 184, 1094, 314)),
        "ctrllabels": place("settingscontrolsbg2", (444, 334, 658, 849)),   # one row taller (Screen): +50.75
        "ctrlvalues": place("settingscontrolsbg3", (672, 336, 1092, 849)),
        "display": place("settingsdisplaybg", (1144, 178, 1882, 404)),
        "sound": place("settingssoundbg", (1140, 428, 1878, 696)),
        "accept": place("settingsbackbut", (1158, 720, 1490, 796)),
        "brand": place("settingsbackbut", (40, 960, 560, 1044)),
        "cancel": place("settingsbackbut", (1544, 722, 1862, 794)),
        "field": [place("settingscontrolbut", (742, 342 + i * 50.75, 1020, 382 + i * 50.75)) for i in range(10)],
        "fieldsel": [place("settingscontrolbutsel", (742, 342 + i * 50.75, 1020, 382 + i * 50.75)) for i in range(10)],
        "tabs": [place("settingsplayerbut", (624 + i * 114, 252, 728 + i * 114, 294)) for i in range(4)],
        "tabsel": [place("settingsplayerbutsel", (624 + i * 114, 252, 728 + i * 114, 294)) for i in range(4)],
        "resfield": place("settingscontrolbutsel", (1396, 258, 1852, 332)),
        "resfield_off": place("settingscontrolbut", (1396, 258, 1852, 332)),
        "arrowl": place("settingsarrowleft", (1413, 282, 1465, 315)),
        "arrowr": place("settingsarrowright", (1780, 282, 1830, 315)),
        "check": place("settingswindowbut", (1774, 356, 1822, 390)),
        "checkon": place("settingswindowbutsel", (1774, 352, 1834, 392)),
        "slider": [place("settingssliderbg", (1474, 560 + i * 72, 1820, 570 + i * 72)) for i in range(2)],
        "slidersel": [place("settingssliderbgsel", (1474, 560 + i * 72, 1820, 570 + i * 72)) for i in range(2)],
        "knob": [place("settingsslider", (0, 542 + i * 72, 20, 582 + i * 72)) for i in range(2)],
    }
    fnt, fnt_png = font()
    html = open(os.path.join(ROOT, "tools", "launcher_mock.html")).read()
    for k, v in {"__BG__": uri(bg, "JPEG", 90), "__BGTITLE__": uri(bg_title, "JPEG", 90), "__FONT__": json.dumps(fnt),
                 "__FONTPNG__": fnt_png, "__TEX__": json.dumps(tex), "__GEO__": json.dumps(geo),
                 "__CANAL__": "data:image/jpeg;base64," + b64(os.path.join(ROOT, "runtime", "assets", "brand", "canal_logo.jpg")),
                 "__LOGO_A__": uri(Image.open(os.path.join(PNG, "logo_a.png"))), "__LOGO_B__": uri(Image.open(os.path.join(PNG, "logo_b.png"))),
                 "__LOGO_C__": uri(Image.open(os.path.join(PNG, "logo_c.png"))), "__BUBBLE__": uri(Image.open(os.path.join(PNG, "bubblemenu_a.png"))),
                 "__ANIM_LOGO__": b64(os.path.join(L, "logo.json.gz")), "__ANIM_BARS__": b64(os.path.join(L, "bars.json.gz")),
                 "__MUSIC__": b64(os.path.join(L, "menu_music.ogg"))}.items():
        html = html.replace(k, v)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    open(OUT, "w").write(html)
    print(OUT, len(html) // 1024, "KB")
    # the same pieces as files for the Android launcher (GameMenu.java): private/launcher/apk/launcher/, packed by
    # tools/android/build_apk.sh into the APK's assets (a personal build: they come from the player's copy)
    A = os.path.join(L, "apk", "launcher")
    os.makedirs(os.path.join(A, "tex"), exist_ok=True)
    bg.save(os.path.join(A, "bg_menu.jpg"), quality=90)
    bg_title.save(os.path.join(A, "bg_title.jpg"), quality=90)
    Image.open(os.path.join(PNG, "font02_0.png")).save(os.path.join(A, "font.png"))
    json.dump(fnt, open(os.path.join(A, "font.json"), "w"), separators=(",", ":"))
    json.dump(geo, open(os.path.join(A, "geo.json"), "w"), separators=(",", ":"))
    for n in list(tex) + ["logo_a", "logo_b", "logo_c", "bubblemenu_a"]:
        Image.open(os.path.join(PNG, n + ".png")).save(os.path.join(A, "tex", n + ".png"))
    for n in ("logo.json.gz", "bars.json.gz", "menu_music.ogg"):
        shutil.copy(os.path.join(L, n), os.path.join(A, n))
    print(A, sum(os.path.getsize(os.path.join(dp, f)) for dp, _, fs in os.walk(A) for f in fs) // 1024, "KB")


if __name__ == "__main__":
    main()
