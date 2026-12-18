import sys
from PIL import Image, ImageDraw

def draw(size):
    s = size * 4
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    r = int(s * 0.22)
    d.rounded_rectangle([0, 0, s - 1, s - 1], radius=r, fill=(17, 19, 23, 255))
    m = int(s * 0.14)
    d.ellipse([m, m, s - m, s - m], fill=(0, 112, 209, 255))
    lw = max(4, int(s * 0.07))
    x0, x1 = int(s * 0.33), int(s * 0.67)
    for fy in (0.38, 0.5, 0.62):
        y = int(s * fy)
        d.rounded_rectangle([x0, y - lw // 2, x1, y + lw // 2], radius=lw // 2, fill=(242, 244, 247, 255))
    return img.resize((size, size), Image.LANCZOS)

sizes = [16, 24, 32, 48, 64, 128, 256]
big = draw(256)
big.save(sys.argv[1], format="ICO", sizes=[(n, n) for n in sizes], append_images=[draw(n) for n in sizes[:-1]])
