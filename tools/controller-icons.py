"""Draws the icons of the headset controllers' buttons that the launcher puts in place of the game's
PlayStation button icons (launcher/src-tauri/src/icons.rs), and packs them into one file.

  python tools/controller-icons.py [--out launcher/src-tauri/assets/controller-icons.bin] [--sheet preview.png]

Needs Pillow and the launcher's font (run `npm install` in launcher/ first). The file holds
"FZHICON1", a count (u32), then for each icon: the length of its name (u8), the name
("<style>/<input>"), its width in pixels (u16, the icons are square), the length of its data (u32)
and the data: zlib of the rows, top to bottom, four bytes a pixel (blue, green, red, alpha).

Styles, after the game textures they replace: `menu` and `menu-select` (the confirm and cancel hints
of the menus), `interact` (the prompt in a match), `hud` (the spectator hints and the tutorial's
buttons) and `hud-large` (the same, twice as wide), `label` (the equipment labels of the weapon HUD)
and `dpad`, `dpad-right`, `dpad-down` (the directional buttons of the spectator cameras, named after
the input held while the right stick is pushed).

The tutorial's directional buttons are `direction` (a stick pushed that way, named after it: the
right one, or the left one for a left gun hand) or `pad-up`, `pad-down`, `pad-left`, `pad-right` (the
input held and the right stick pushed). Its
controller diagram is `diagram/touch` (the two controllers in lines) with `highlight` and
`highlight-half` (half as wide, drawn over the same square) lighting one input's control, or none.
"""
import argparse
import struct
import zlib
from functools import cache, reduce
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONT = ROOT / "launcher/node_modules/@fontsource/barlow/files/barlow-latin-800-normal.woff"
SCALE = 4

# The big sign of each input and the word under it.
INPUTS = {
    "a": ("A", ""),
    "b": ("B", ""),
    "x": ("X", ""),
    "y": ("Y", ""),
    "lgrip": ("L", "GRIP"),
    "rgrip": ("R", "GRIP"),
    "ltrigger": ("L", "TRIG"),
    "rtrigger": ("R", "TRIG"),
    "lstick": ("L", "STICK"),
    "rstick": ("R", "STICK"),
    "menu": ("", "MENU"),
    "rstickdown": ("R", "STICK"),
    "rstickup": ("R", "STICK"),
    "lstickdown": ("L", "STICK"),
    "lstickup": ("L", "STICK"),
}
# A stick pushed one way: its letter and the way (down the picture is +1).
PUSHED = {"rstickdown": ("R", 1), "rstickup": ("R", -1), "lstickdown": ("L", 1), "lstickup": ("L", -1)}
SHIFTS = ("rgrip", "lgrip", "menu", "rstick", "lstick")
WAYS = {"up": (0, -1), "down": (0, 1), "left": (-1, 0), "right": (1, 0)}
# Where each input is on the controllers: the side (+1 the right one) and the control.
CONTROLS = {
    "a": (1, "low"),
    "b": (1, "high"),
    "x": (-1, "low"),
    "y": (-1, "high"),
    "lgrip": (-1, "grip"),
    "rgrip": (1, "grip"),
    "ltrigger": (-1, "trigger"),
    "rtrigger": (1, "trigger"),
    "lstick": (-1, "stick"),
    "rstick": (1, "stick"),
    "menu": (-1, "menu"),
    "rstickdown": (1, "stick"),
    "rstickup": (1, "stick"),
    "lstickdown": (-1, "stick"),
    "lstickup": (-1, "stick"),
}

WHITE = (248, 248, 248, 255)
GREY = (190, 190, 190, 255)
BLUE = (184, 208, 248, 255)
CLEAR = (0, 0, 0, 0)


def font(px):
    return ImageFont.truetype(str(FONT), round(px * SCALE))


def canvas(size):
    return Image.new("RGBA", (size * SCALE, size * SCALE), CLEAR)


def shrink(image, size):
    return image.resize((size, size), Image.LANCZOS)


def scaled(*values):
    return [v * SCALE for v in values]


def text(draw, x, y, string, px, fill):
    draw.text((x * SCALE, y * SCALE), string, font=font(px), fill=fill, anchor="mm")


def bars(draw, x, y, width, fill):
    """The three bars of a menu button, centred on x, y."""
    height = width * 0.16
    for row in (-1, 0, 1):
        top = y + row * height * 1.9 - height / 2
        draw.rounded_rectangle(scaled(x - width / 2, top, x + width / 2, top + height), radius=height / 2 * SCALE, fill=fill)


def sign(draw, name, x, y, size, fill, word_fill):
    """The sign of an input in a square of `size` centred on x, y."""
    big, word = INPUTS[name]
    if name in PUSHED:
        pushed(draw, name, x, y, size, fill, word_fill)
    elif not word:
        text(draw, x, y - size * 0.02, big, size * 0.62, fill)
    elif not big:
        bars(draw, x, y - size * 0.10, size * 0.46, fill)
        text(draw, x, y + size * 0.27, word, size * 0.19, word_fill)
    else:
        text(draw, x, y - size * 0.12, big, size * 0.46, fill)
        text(draw, x, y + size * 0.25, word, size * 0.19, word_fill)


def pushed(draw, name, x, y, size, fill, word_fill):
    """A stick seen from above, its cap pushed off centre with its letter cut out, and an arrow."""
    letter, way = PUSHED[name]
    ring = size * 0.43
    draw.ellipse(scaled(x - ring, y - ring, x + ring, y + ring), outline=word_fill, width=round(size * 0.05 * SCALE))
    cap = ring * 0.52
    at = y + way * ring * 0.42
    draw.ellipse(scaled(x - cap, at - cap, x + cap, at + cap), fill=fill)
    text(draw, x, at - cap * 0.04, letter, cap * 1.25, CLEAR)
    arrow(draw, x, y + way * size * 0.55, 0, way, size * 0.10, fill)


def disc(size, name, radius, ring, face, fill, word_fill, ring_width=0.11, sign_size=1.45):
    image = canvas(size)
    draw = ImageDraw.Draw(image)
    x, y, r = size / 2, size / 2, size * radius
    draw.ellipse(scaled(x - r, y - r, x + r, y + r), fill=ring)
    inner = r * (1 - ring_width)
    draw.ellipse(scaled(x - inner, y - inner, x + inner, y + inner), fill=face)
    sign(draw, name, x, y, inner * sign_size, fill, word_fill)
    return shrink(image, size)


def menu(name, selected):
    # (The menus show these small: the sign fills the disc.)
    if selected:
        return disc(256, name, 0.318, (152, 152, 152, 255), (100, 100, 100, 255), WHITE, (220, 220, 220, 255), sign_size=1.8)
    return disc(256, name, 0.318, (80, 80, 80, 255), (28, 28, 28, 255), WHITE, (176, 176, 176, 255), sign_size=1.8)


def interact(name):
    grey = (96, 96, 96, 255)
    return disc(512, name, 0.391, grey, grey, BLUE, BLUE, ring_width=0)


def hud(name, size=256):
    return disc(size, name, 0.447, (24, 24, 24, 255), (64, 64, 64, 255), WHITE, GREY, ring_width=0.12)


def direction(way, letter="R"):
    """A stick in the interact prompt's colours, its cap pushed `way` with an arrow."""
    size = 256
    dx, dy = WAYS[way]
    image = canvas(size)
    draw = ImageDraw.Draw(image)
    x = y = size / 2
    ring, cap = 62, 32
    draw.ellipse(scaled(x - ring, y - ring, x + ring, y + ring), outline=(96, 96, 96, 255), width=8 * SCALE)
    at = (x + dx * 26, y + dy * 26)
    draw.ellipse(scaled(at[0] - cap, at[1] - cap, at[0] + cap, at[1] + cap), fill=BLUE)
    text(draw, at[0], at[1] - 1, letter, 40, CLEAR)
    arrow(draw, x + dx * 92, y + dy * 92, dx, dy, 16, BLUE)
    return shrink(image, size)


def touch(draw, cx, cy, s, side, lit=None):
    """One controller seen from above in lines (side +1 is the right one), with the control `lit`
    filled. Each shape clears what it covers, so the handle does not show through the face."""
    width = round(s * 0.022 * SCALE)

    def shape(kind, box, key=None, **kw):
        on = key is not None and key == lit
        getattr(draw, kind)(scaled(*box), fill=WHITE if on else CLEAR, outline=WHITE if on else GREY, width=width, **kw)

    def dot(x, y, r, key):
        shape("ellipse", (x - r, y - r, x + r, y + r), key)

    shape("rounded_rectangle", (cx - s * 0.06, cy - s * 0.50, cx + s * 0.06, cy - s * 0.36), "trigger", radius=s * 0.05 * SCALE)
    shape("rounded_rectangle", (cx - s * 0.14, cy, cx + s * 0.14, cy + s * 0.50), radius=s * 0.13 * SCALE)
    gx = cx - side * s * 0.15
    shape("rounded_rectangle", (gx - s * 0.045, cy + s * 0.20, gx + s * 0.045, cy + s * 0.40), "grip", radius=s * 0.04 * SCALE)
    shape("ellipse", (cx - s * 0.27, cy - s * 0.40, cx + s * 0.27, cy + s * 0.14))
    dot(cx - side * s * 0.10, cy - s * 0.22, s * 0.085, "stick")
    dot(cx + side * s * 0.05, cy - s * 0.02, s * 0.052, "low")
    dot(cx + side * s * 0.15, cy - s * 0.16, s * 0.052, "high")
    dot(cx - side * s * 0.13, cy + s * 0.02, s * 0.03, "menu")


@cache
def pair(name=None):
    """The two controllers, 1024 wide, with the control of input `name` lit."""
    size, k = 1024, 2
    side, lit = CONTROLS[name] if name else (0, None)
    image = canvas(size)
    draw = ImageDraw.Draw(image)
    touch(draw, 128 * k, 250 * k, 400 * k, -1, lit if side < 0 else None)
    touch(draw, 384 * k, 250 * k, 400 * k, 1, lit if side > 0 else None)
    return shrink(image, size)


def highlight(name, size):
    """What lighting the control of `name` changes in the diagram, alone: drawn over the diagram at
    the same square, it gives the diagram with that control lit."""
    base, lit = pair(), pair(name if name in CONTROLS else None)
    changed = [ImageChops.difference(a, b) for a, b in zip(base.split(), lit.split())]
    mask = reduce(ImageChops.lighter, changed).point(lambda v: 255 if v else 0)
    out = Image.new("RGBA", base.size, CLEAR)
    out.paste(lit, mask=mask)
    return out if size == base.size[0] else out.resize((size, size), Image.LANCZOS)


def label(name):
    """A white band with the name cut out of it, as the game's own L1 and L2."""
    size = 256
    big, word = INPUTS[name]
    string = " ".join(part for part in (big, word) if part)
    image = canvas(size)
    draw = ImageDraw.Draw(image)
    draw.rectangle(scaled(0, 75, size, 173), fill=WHITE)
    px = 84 if len(string) < 3 else 62 if len(string) < 7 else 52
    text(draw, size / 2, 124, string, px, CLEAR)
    return shrink(image, size)


def arrow(draw, x, y, dx, dy, size, fill):
    tip = (x + dx * size, y + dy * size)
    back = (x - dx * size * 0.45, y - dy * size * 0.45)
    side = size * 0.85
    draw.polygon(
        scaled(tip[0], tip[1], back[0] - dy * side, back[1] - dx * side, back[0] + dy * side, back[1] + dx * side),
        fill=fill,
    )


def dpad(shift, direction, size=128):
    """The input held, a plus, and the right stick with the way it is pushed."""
    k = size / 128
    image = canvas(size)
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle(scaled(3 * k, 40 * k, 55 * k, 88 * k), radius=12 * k * SCALE, fill=WHITE)
    sign(draw, shift, 29 * k, 64 * k, 44 * k, CLEAR, CLEAR)
    text(draw, 64 * k, 63 * k, "+", 24 * k, WHITE)
    x, y, r = 99 * k, 64 * k, 26 * k
    draw.ellipse(scaled(x - r, y - r, x + r, y + r), outline=WHITE, width=round(4 * k * SCALE))
    if direction == "all":
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            arrow(draw, x + dx * 13 * k, y + dy * 13 * k, dx, dy, 7 * k, WHITE)
    else:
        dx, dy = WAYS[direction]
        arrow(draw, x + dx * 2 * k, y + dy * 2 * k, dx, dy, 14 * k, WHITE)
    return shrink(image, size)


def icons():
    out = {}
    for name in INPUTS:
        out[f"menu/{name}"] = menu(name, False)
        out[f"menu-select/{name}"] = menu(name, True)
        out[f"interact/{name}"] = interact(name)
        out[f"hud/{name}"] = hud(name)
        out[f"hud-large/{name}"] = hud(name, 512)
        out[f"label/{name}"] = label(name)
        out[f"highlight/{name}"] = highlight(name, 1024)
        out[f"highlight-half/{name}"] = highlight(name, 512)
    out["highlight/none"] = highlight(None, 1024)
    out["highlight-half/none"] = highlight(None, 512)
    out["diagram/touch"] = pair()
    for shift in SHIFTS:
        out[f"dpad/{shift}"] = dpad(shift, "all")
        out[f"dpad-right/{shift}"] = dpad(shift, "right")
        out[f"dpad-down/{shift}"] = dpad(shift, "down")
        for way in WAYS:
            out[f"pad-{way}/{shift}"] = dpad(shift, way, 256)
    for way in WAYS:
        out[f"direction/rstick{way}"] = direction(way)
        out[f"direction/lstick{way}"] = direction(way, "L")
    return out


def pack(images):
    data = bytearray(b"FZHICON1")
    data += struct.pack("<I", len(images))
    for name, image in sorted(images.items()):
        r, g, b, a = image.split()
        pixels = bytearray(Image.merge("RGBA", (b, g, r, a)).tobytes())
        # A pixel that shows nothing holds nothing, whatever the drawing left in it.
        for at in range(3, len(pixels), 4):
            if pixels[at] == 0:
                pixels[at - 3:at] = b"\0\0\0"
        packed = zlib.compress(bytes(pixels), 9)
        raw = name.encode()
        data += struct.pack("<B", len(raw)) + raw + struct.pack("<HI", image.size[0], len(packed)) + packed
    return bytes(data)


def sheet(images, path):
    names = sorted(images)
    cell, columns = 132, 11
    rows = (len(names) + columns - 1) // columns
    out = Image.new("RGB", (columns * cell, rows * cell), (40, 40, 60))
    for at, name in enumerate(names):
        tile = Image.new("RGBA", images[name].size, (40, 40, 60, 255))
        tile.alpha_composite(images[name])
        out.paste(tile.convert("RGB").resize((cell - 4, cell - 4), Image.LANCZOS), ((at % columns) * cell + 2, (at // columns) * cell + 2))
    out.save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default=str(ROOT / "launcher/src-tauri/assets/controller-icons.bin"))
    parser.add_argument("--sheet")
    args = parser.parse_args()
    images = icons()
    data = pack(images)
    Path(args.out).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out).write_bytes(data)
    print(f"{args.out}: {len(images)} icons, {len(data)} bytes")
    if args.sheet:
        sheet(images, args.sheet)


if __name__ == "__main__":
    main()
