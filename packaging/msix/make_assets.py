"""Draws the package images in Assets from the logo in branding. Needs Pillow."""
from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
ASSETS = Path(__file__).resolve().parent / "Assets"
FRAME = (94, 101, 1160, 1150)  # Where the rounded frame is in the drawing.

source = Image.open(ROOT / "branding/nurcade-icon.png").convert("RGB").crop(FRAME)
mask = Image.new("L", source.size, 0)
ImageDraw.Draw(mask).rounded_rectangle((0, 0, source.width - 1, source.height - 1), 96, fill=255)
player = source.convert("RGBA")
player.putalpha(mask)

# The editor has the same picture with a pencil over a corner.
editor = player.copy()
pencil = Image.new("RGBA", (640, 200), (0, 0, 0, 0))
draw = ImageDraw.Draw(pencil)
draw.polygon(((0, 100), (170, 0), (640, 0), (640, 200), (170, 200)), fill=(0, 0, 0, 255))
draw.polygon(((44, 100), (176, 22), (176, 178)), fill=(240, 214, 170, 255))
draw.polygon(((44, 100), (92, 72), (92, 128)), fill=(40, 40, 50, 255))
draw.rectangle((176, 22, 520, 178), fill=(255, 176, 0, 255))
draw.rectangle((520, 22, 618, 178), fill=(240, 90, 90, 255))
pencil = pencil.rotate(45, expand=True, resample=Image.Resampling.BICUBIC)
editor.alpha_composite(pencil, (editor.width - pencil.width, editor.height - pencil.height))
wordmark = Image.open(ROOT / "branding/nurcade-logo.png").convert("RGB")


def fitted(image, width, height):
    scale = min(width / image.width, height / image.height)
    return image.resize((round(image.width * scale), round(image.height * scale)), Image.Resampling.LANCZOS)


def tile(name, image, width, height, share, background=(0, 0, 0, 0)):
    canvas = Image.new("RGBA", (width, height), background)
    small = fitted(image, width * share, height * share).convert("RGBA")
    canvas.alpha_composite(small, ((width - small.width) // 2, (height - small.height) // 2))
    canvas.save(ASSETS / name, optimize=True)


ASSETS.mkdir(exist_ok=True)
for prefix, image in (("", player), ("Editor", editor)):
    for scale in (100, 200):
        for size, share in ((44, 1.0), (150, 0.66)):
            pixels = size * scale // 100
            tile(f"{prefix}Square{size}x{size}Logo.scale-{scale}.png", image, pixels, pixels, share)
    # The taskbar and the Start menu list use these, without a plate behind them.
    for size in (16, 24, 32, 48, 256):
        for form in ("", "_altform-unplated", "_altform-lightunplated"):
            tile(f"{prefix}Square44x44Logo.targetsize-{size}{form}.png", image, size, size, 1.0)
for scale in (100, 200):
    tile(f"StoreLogo.scale-{scale}.png", player, scale // 2, scale // 2, 1.0)
    tile(f"Square310x310Logo.scale-{scale}.png", player, 310 * scale // 100, 310 * scale // 100, 0.66)
    tile(f"Wide310x150Logo.scale-{scale}.png", wordmark, 310 * scale // 100, 150 * scale // 100, 0.94, (0, 0, 0, 255))
