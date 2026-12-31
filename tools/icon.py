"""Draws the icon, a scene like the game's 3D view: res/icon.png and res/skyroads.ico.

Only needed after a change here. Takes a C compiler (cc), Pillow and NumPy. The ship comes
from src/ship.c; everything else is drawn here, and nothing from the game's files is used.
Each size is drawn anew with its own pixels; 256 is 128 with doubled pixels."""
import ctypes, os, re, subprocess, sys, tempfile
import numpy as np
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GREY, RED, BROWN = (142, 142, 162), (222, 48, 88), (128, 108, 88)


def ship(width, above):
    """The ship, about so many pixels wide. Pixels are square here, unlike the game's."""
    room = width * 2 + 8
    with tempfile.TemporaryDirectory() as d:
        for name in 'ship.c', 'ship.h', 'x86.h':
            text = open(os.path.join(ROOT, 'src', name)).read()
            text = re.sub(r'SPRITE_WIDE = \d+, SPRITE_HIGH = \d+', 'SPRITE_WIDE = %d, SPRITE_HIGH = %d' % (room, room), text)
            open(os.path.join(d, name), 'w').write(text.replace('* 1.2f * size', '* size'))
        lib = os.path.join(d, 'ship.so')
        subprocess.check_call(['cc', '-O2', '-w', '-shared', '-fPIC', '-o', lib, os.path.join(d, 'ship.c'), '-lm'])
        c = ctypes.CDLL(lib)
        c.ship_sprite.argtypes = [ctypes.c_float] * 5 + [ctypes.c_void_p]
        c.ship_flames.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
        a, b = np.zeros((room, room), np.uint32), np.zeros((room, room), np.uint32)
        c.ship_sprite(above, 0, 0, 0, 30 / width, a.ctypes.data)
        c.ship_flames(a.ctypes.data, 1 if width > 20 else 0, b.ctypes.data)
    rgba = np.stack([b >> 16 & 255, b >> 8 & 255, b & 255, b >> 24], -1).astype(np.uint8)
    im = Image.fromarray(rgba)
    return im.crop(im.getbbox())


def noise(u, v, seed):
    """Smooth random spots, from -1 to 1."""
    grid = np.random.default_rng(seed).uniform(-1, 1, (64, 64))
    total, size = 0, 1.0
    for k in range(5):
        x, y = u * 2 ** k + 7 * k, v * 2 ** k + 3 * k
        i, j = np.floor(x).astype(int), np.floor(y).astype(int)
        s, t = x - i, y - j
        s, t = s * s * (3 - 2 * s), t * t * (3 - 2 * t)
        g = lambda a, b: grid[(j + b) % 64, (i + a) % 64]
        total = total + size * ((g(0, 0) * (1 - s) + g(1, 0) * s) * (1 - t) + (g(0, 1) * (1 - s) + g(1, 1) * s) * t)
        size *= 0.55
    return total / 1.6


def ramp(x, colours):
    """Whole steps through a few colours, as with a palette."""
    many = np.array([[np.interp(i / 11, np.linspace(0, 1, len(colours)), [c[k] for c in colours]) for k in range(3)] for i in range(12)])
    return many[np.clip(x * 12, 0, 11).astype(int)]


def sky(n):
    y, x = (np.mgrid[0:n, 0:n] + 0.5) / n
    cloud = noise(x * 3 + 5, y * 3, 4)
    out = ramp(np.clip(cloud * 0.9 + 0.25, 0, 1), [(6, 5, 14), (14, 10, 30), (58, 38, 84), (104, 84, 140)])
    r = np.hypot(x - 0.40, y - 0.34) / 0.41
    fire = 0.52 + (0.62 if n >= 48 else 0.35) * noise(x * 6, y * 6, 11) - 0.25 * r ** 6 + 0.12 * (0.6 - r)
    glow = ramp(np.clip(1.35 - r + 0.5 * cloud, 0, 0.5), [(6, 5, 14), (120, 14, 10), (190, 40, 10)])
    out = np.where((r < 1.32 + 0.4 * cloud)[..., None], np.maximum(out, glow), out)
    sun = ramp(np.clip(fire, 0, 1), [(120, 10, 4), (196, 30, 8), (232, 84, 16), (246, 140, 36), (255, 206, 98)])
    out = np.where((r < 1)[..., None], sun, out)
    if n >= 48:
        m = np.hypot(x - 0.84, y - 0.25) / 0.115
        out = np.where((m < 1)[..., None], (10, 8, 14), out)
        out = np.where(((m >= 1) & (m < 1 + 2.4 / n / 0.23) & (x < 0.86))[..., None], (214, 120, 74), out)
        for a, b in ((0.93, 0.07), (0.72, 0.05), (0.95, 0.47), (0.05, 0.05)):
            out[int(b * n), int(a * n)] = (216, 216, 236)
    return Image.fromarray(out.astype(np.uint8))


def scene(n):
    im = sky(n)
    draw = ImageDraw.Draw(im)
    small = n < 48
    eye, far, focus = 2.15, 0.40, 0.98             # height of the eye, where the roads meet, zoom

    def at(x, y, z):
        return (n * (0.5 + focus * x / z), n * (far + focus * (eye - y) / z))

    def face(colour, light, *points):
        draw.polygon([(round(x - 0.5), round(y - 0.5)) for x, y in (at(*p) for p in points)], tuple(min(255, int(c * light)) for c in colour))

    def box(colour, x0, x1, y0, y1, z0, z1):
        z0 = max(z0, 0.9)
        if x0 > 0: face(colour, 0.62, (x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1))
        if x1 < 0: face(colour, 0.62, (x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1))
        face(colour, 1.0 if y1 <= 0 else 1.14, (x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1))
        face(colour, 0.78, (x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0))

    middle = 0.62 if not small else 0.75
    for z in range(40, 0, -1):                      # far to near
        for s in (-1, 1):
            side = sorted((s * 1.35, s * 2.05))
            if not small or z < 9: box(GREY, *side, -0.22, 0, z, z + 1.02)
            if z % 5 == 3: box(BROWN, *sorted((s * middle, s * 1.35)), -0.22, 0, z, z + 1)
            if z % 5 == 3: box(RED, *side, 0, 0.75, z, z + 1)
        box(GREY, -middle, middle, -0.22, 0, z, z + 1.02)

    width = round(n * (0.34 if not small else 0.56))
    s = ship(width, 0.55)
    x, foot = (n - s.width) // 2, round(n * (0.89 if not small else 0.94))
    if n >= 32:                                     # its shadow, flat below it
        flat = s.resize((s.width, max(2, s.height // 3)), Image.NEAREST)
        im.paste((66, 66, 82), (x, foot - flat.height + max(1, n // 24)), flat.getchannel('A').point(lambda a: 255 if a else 0))
    im.paste(s, (x, foot - s.height), s.getchannel('A').point(lambda a: 255 if a else 0))

    im = im.convert('RGBA')                         # corners cut in whole pixels
    r = n * 0.14
    y, x = np.mgrid[0:n, 0:n] + 0.5
    dx, dy = np.maximum(r - np.minimum(x, n - x), 0), np.maximum(r - np.minimum(y, n - y), 0)
    im.putalpha(Image.fromarray(np.where(np.hypot(dx, dy) <= r, 255, 0).astype(np.uint8)))
    return im


if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'res')
    sizes = [scene(n) for n in (128, 64, 48, 32, 24, 20, 16)]
    sizes.insert(0, sizes[0].resize((256, 256), Image.NEAREST))
    sizes[0].save(os.path.join(out, 'icon.png'))
    sizes[0].save(os.path.join(out, 'skyroads.ico'), sizes=[i.size for i in sizes], append_images=sizes[1:], bitmap_format='bmp')
