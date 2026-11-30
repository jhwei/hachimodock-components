"""Render tree background and overlay sprites as PNG, then convert with petui sprite."""
import os, subprocess, sys
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_PNG = os.path.join(HERE, 'png'); OUT_H = os.path.join(HERE, '..', 'src', 'sprites')
PETUI = os.environ.get('PETUI') or os.path.expanduser('~/.claw-pet/authoring/petui')
os.makedirs(OUT_PNG, exist_ok=True); os.makedirs(OUT_H, exist_ok=True)

BG = (14, 24, 34); EDGE = (46, 69, 87); NODE = (23, 35, 47); RING = (58, 84, 104)
AMBER = (255, 179, 64); RED = (255, 90, 79); CYAN = (79, 209, 197); CREAM = (242, 230, 201)
TREE = "  ETIANMSURWDKGOHVF L PJBXCYZQ  "
TOP = 48; ROW = 52; Y0 = 70; R = 16; S = 4  # supersample

def pos(n):
    L = n.bit_length() - 1
    k = n - (1 << L)
    return (k + 0.5) * 640 / (1 << L), Y0 + L * ROW

def save(img, name):
    img = img.resize((img.width // S, img.height // S), Image.LANCZOS) if S > 1 else img
    if img.mode == 'RGBA':  # hard alpha for the 1-bit transparency threshold
        a = img.getchannel('A').point(lambda v: 255 if v >= 128 else 0); img.putalpha(a)
    p = os.path.join(OUT_PNG, name + '.png'); img.save(p)
    subprocess.run([PETUI, 'sprite', p, os.path.join(OUT_H, name + '.h')], check=True, stdout=subprocess.DEVNULL)

def canvas(w, h, rgba=True):
    return Image.new('RGBA' if rgba else 'RGB', (w * S, h * S), (0, 0, 0, 0) if rgba else BG)

# Tree background covering y = TOP .. TOP + 248
H = 248
img = canvas(640, H, rgba=False); d = ImageDraw.Draw(img)
sc = lambda x, y: (x * S, (y - TOP) * S)
for n in range(2, 32):
    if TREE[n] == ' ': continue
    px, py = pos(n // 2); cx, cy = pos(n)
    d.line([sc(px, py), sc(cx, cy)], fill=EDGE, width=3 * S)
rx, ry = pos(1)
d.ellipse([sc(rx - 7, ry - 7), sc(rx + 7, ry + 7)], fill=RING)
for n in range(2, 32):
    if TREE[n] == ' ': continue
    x, y = pos(n)
    d.ellipse([sc(x - R, y - R), sc(x + R, y + R)], fill=NODE, outline=RING, width=2 * S)
save(img, 'tree_bg')

# Highlighted path edges per level (left child version; right is mirrored)
for L in range(1, 5):
    dx = 640 / (1 << (L + 1)); w = int(dx) + 6; h = ROW + 6
    for side, name in ((0, 'l'), (1, 'r')):
        im = canvas(w, h); dd = ImageDraw.Draw(im)
        a, b = (w - 3, 3), (3, h - 3)
        if side: a, b = (3, 3), (w - 3, h - 3)
        dd.line([(a[0] * S, a[1] * S), (b[0] * S, b[1] * S)], fill=AMBER, width=4 * S)
        save(im, f'edge{L}{name}')

def disc(name, size, fill, outline=None, width=0):
    im = canvas(size, size); dd = ImageDraw.Draw(im)
    dd.ellipse([width * S // 2, width * S // 2, size * S - 1 - width * S // 2, size * S - 1 - width * S // 2],
               fill=fill, outline=outline, width=width * S)
    save(im, name)

disc('node_hi', 2 * R, AMBER)
disc('node_bad', 2 * R, RED)
disc('node_ok', 2 * R, (92, 200, 120))
disc('root_hi', 14, AMBER)
disc('node_box', 2 * R + 12, None, CYAN, 3)
disc('lamp_on', 44, AMBER, (255, 222, 160), 3)
disc('lamp_off', 44, (40, 52, 62), RING, 3)

def arrow(name, pts):
    im = canvas(18, 18); dd = ImageDraw.Draw(im)
    dd.polygon([(x * S, y * S) for x, y in pts], fill=CREAM); save(im, name)

arrow('arr_l', [(3, 9), (15, 2), (15, 16)])
arrow('arr_r', [(15, 9), (3, 2), (3, 16)])
arrow('arr_u', [(9, 3), (2, 15), (16, 15)])
arrow('arr_d', [(9, 15), (2, 3), (16, 3)])
print('ok')
