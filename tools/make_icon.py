"""Draw the icon: assets/hocho.ico for the exe, and assets/hocho.png for the README.

Needs Pillow. The same knife as draw_logo in src/widgets.cpp.
"""
import pathlib

from PIL import Image, ImageDraw

ASSETS = pathlib.Path(__file__).resolve().parents[1] / "assets"
SIZE = 1024
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]
BACKGROUND = "#2F2D28"
EDGE = "#9C6B17"
STEEL = "#F0EEE8"
SHADE = "#C9C6BD"
HANDLE = "#C8883A"


def at(x: float, y: float) -> tuple[float, float]:
    """From the 16 by 16 grid of draw_logo, with a margin around it."""
    return (SIZE * (0.13 + 0.74 * x / 16), SIZE * (0.13 + 0.74 * y / 16))


def main() -> None:
    image = Image.new("RGBA", (SIZE, SIZE))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((8, 8, SIZE - 8, SIZE - 8), 190, BACKGROUND, EDGE, 40)
    draw.line([at(11.4, 3.8), at(15.0, 0.7)], HANDLE, 170)
    for end in (at(15.0, 0.7),):
        draw.ellipse((end[0] - 84, end[1] - 84, end[0] + 84, end[1] + 84), HANDLE)
    draw.polygon([at(1, 14.4), at(2.2, 9), at(9.6, 2.6), at(12.4, 5.9)], STEEL)
    draw.polygon([at(1, 14.4), at(12.4, 5.9), at(11.7, 5.1), at(1.35, 12.9)], SHADE)
    ASSETS.mkdir(exist_ok=True)
    image.resize((256, 256), Image.LANCZOS).save(ASSETS / "hocho.png")
    image.resize((256, 256), Image.LANCZOS).save(ASSETS / "hocho.ico", sizes=[(s, s) for s in SIZES])


if __name__ == "__main__":
    main()
