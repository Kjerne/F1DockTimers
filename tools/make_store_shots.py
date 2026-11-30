"""Microsoft Store screenshots (1920x1080): a headline next to real app screenshots.

    python tools/make_store_shots.py

Reads docs/screenshots/*.png (made by tools/readme_shots.cpp) and writes
packaging/store/listing/screenshots/store-<n>-<name>.png. Upload them in Partner Center >
Store listings > Screenshots; the first one is the picture on the Store card.
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent
SHOTS = ROOT / "docs" / "screenshots"
OUT = ROOT / "packaging" / "store" / "listing" / "screenshots"
W, H = 1920, 1080
FONTS = Path("C:/Windows/Fonts")
RED = (225, 6, 0)
ACCENT = (190, 196, 255)   # the app's own lavender accent


def font(name: str, size: int) -> ImageFont.FreeTypeFont:
    for f in name.split("|"):
        p = FONTS / f
        if p.exists():
            return ImageFont.truetype(str(p), size)
    raise FileNotFoundError(name)


BOLD = "seguibl.ttf|segoeuib.ttf"
SEMI = "seguisb.ttf|segoeuib.ttf"
REG = "segoeui.ttf"


def background() -> Image.Image:
    img = Image.new("RGB", (W, H))
    px = img.load()
    for y in range(H):
        for x in range(0, W):
            t = (x / W) * 0.6 + (y / H) * 0.4
            px[x, y] = (int(14 + 18 * t), int(14 + 10 * t), int(24 + 26 * t))
    # Red speed stripes from the bottom right, softly blurred.
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(glow)
    for i, (off, width, alpha) in enumerate([(0, 90, 150), (130, 26, 120), (190, 10, 100), (-120, 14, 70)]):
        x0 = 1050 + off
        d.polygon([(x0, H), (x0 + width, H), (x0 + width + 900, 0), (x0 + 900, 0)], fill=RED + (alpha,))
    glow = glow.filter(ImageFilter.GaussianBlur(3))
    halo = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(halo).ellipse((1000, 150, 1900, 1050), fill=(120, 110, 255, 60))
    halo = halo.filter(ImageFilter.GaussianBlur(160))
    out = img.convert("RGBA")
    out.alpha_composite(halo)
    out.alpha_composite(glow)
    # Darken the stripes a little so the panels stay the focus.
    out.alpha_composite(Image.new("RGBA", (W, H), (10, 10, 18, 70)))
    return out


def rounded(img: Image.Image, r: int) -> Image.Image:
    img = img.convert("RGBA")
    mask = Image.new("L", img.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, img.width - 1, img.height - 1), r, fill=255)
    img.putalpha(mask)
    return img


def place(canvas: Image.Image, shot: Image.Image, xy, height: int, angle: float = 0, radius: int = 14):
    w = round(shot.width * height / shot.height)
    s = rounded(shot.resize((w, height), Image.LANCZOS), radius)
    if angle:
        s = s.rotate(angle, resample=Image.BICUBIC, expand=True)
    shadow = Image.new("RGBA", (s.width + 120, s.height + 120), (0, 0, 0, 0))
    shadow.paste((0, 0, 0, 170), (60, 80), s.split()[3])
    shadow = shadow.filter(ImageFilter.GaussianBlur(28))
    canvas.alpha_composite(shadow, (xy[0] - 60, xy[1] - 60))
    canvas.alpha_composite(s, xy)


def headline(canvas: Image.Image, kicker: str, lines: list[str], sub: str, chips: list[str], top: int = 250):
    d = ImageDraw.Draw(canvas)
    x = 120
    d.rounded_rectangle((x, top, x + 10, top + 40), 3, fill=RED)
    d.text((x + 26, top - 2), kicker.upper(), font=font(SEMI, 30), fill=ACCENT)
    y = top + 70
    big = font(BOLD, 92)
    for line in lines:
        d.text((x, y), line, font=big, fill=(245, 245, 250))
        y += 108
    y += 22
    for line in sub.split("\n"):
        d.text((x, y), line, font=font(REG, 36), fill=(190, 192, 210))
        y += 50
    y += 36
    cx = x
    f = font(SEMI, 28)
    layer = Image.new("RGBA", canvas.size, (0, 0, 0, 0))   # translucent chips need their own layer
    ld = ImageDraw.Draw(layer)
    for c in chips:
        tw = ld.textlength(c, font=f)
        ld.rounded_rectangle((cx, y, cx + tw + 44, y + 56), 28, fill=(255, 255, 255, 22), outline=(255, 255, 255, 70), width=2)
        ld.text((cx + 22, y + 9), c, font=f, fill=(235, 235, 245, 255))
        cx += tw + 60
    canvas.alpha_composite(layer)


def taskbar(canvas: Image.Image, y: int, x0: int = 0, x1: int = W):
    """The Noctalia pill row of taskbar-styles.png on a Windows-like taskbar strip."""
    styles = Image.open(SHOTS / "taskbar-styles.png").convert("RGBA")
    row = styles.crop((360, 8, 1040, 92))           # pill + tray clock, without the label
    bar = Image.new("RGBA", (x1 - x0, 84), (32, 32, 36, 245))
    ImageDraw.Draw(bar).line((0, 0, bar.width, 0), fill=(255, 255, 255, 40), width=1)
    bar.alpha_composite(row, (bar.width - row.width - 20, 0))
    canvas.alpha_composite(bar, (x0, y))


def shot(name: str) -> Image.Image:
    return Image.open(SHOTS / f"{name}.png")


def slide_hero() -> Image.Image:
    c = background()
    headline(c, "F1DockTimers", ["Every F1 session,", "in your taskbar."],
             "Countdown, schedule, live timing and standings\none click from your desktop.",
             ["Live timing", "Standings", "Weather", "Free"])
    place(c, shot("panel-schedule"), (1010, 190), 700, angle=5)
    place(c, shot("panel-live"), (1290, 90), 820)
    taskbar(c, H - 84)
    return c


def slide_live() -> Image.Image:
    c = background()
    headline(c, "Live timing", ["Watch the order", "change live."],
             "Positions, gaps and track flags during practice,\nqualifying and the race, with team colours.",
             ["OpenF1", "Grid", "Results"])
    place(c, shot("panel-grid"), (990, 200), 720, angle=5)
    place(c, shot("panel-live"), (1250, 100), 860)
    return c


def slide_taskbar() -> Image.Image:
    c = background()
    headline(c, "Your taskbar", ["Always one", "glance away."],
             "A countdown pill that docks next to the clock.\nMatch the taskbar or pick your own colours.",
             ["3 styles", "Spoiler-free", "Start with Windows"], top=220)
    styles = Image.open(SHOTS / "taskbar-styles.png")
    place(c, styles, (1010, 140), 260, radius=12)
    place(c, shot("settings-taskbar"), (1320, 450), 590)
    return c


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    for i, (name, make) in enumerate([("hero", slide_hero), ("live", slide_live), ("taskbar", slide_taskbar)], 1):
        path = OUT / f"store-{i}-{name}.png"
        make().convert("RGB").save(path, optimize=True)
        print(path.relative_to(ROOT))


if __name__ == "__main__":
    main()
