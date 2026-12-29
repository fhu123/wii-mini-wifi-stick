# Erzeugt schrift.bin (I8-Textur 512x512, Wii-Kachelformat) und schrift.h aus Roboto (Apache 2.0)
import sys
from PIL import Image, ImageDraw, ImageFont
quelle, ziel = sys.argv[1:3]
W = 512
bild = Image.new('L', (W, W)); d = ImageDraw.Draw(bild); x = y = 2; hoch = 0; zeilen = []
for name, px, zeichen in (('klein', 40, [chr(c) for c in range(32, 127)] + list('äöüÄÖÜß°')), ('gross', 96, list('0123456789:'))):
    f = ImageFont.truetype(quelle, px); eintr = []
    for z in zeichen:
        l, o, r, u = d.textbbox((0, 0), z, font=f); b, h = r - l, u - o
        if x + b + 3 > W: x, y, hoch = 2, y + hoch + 3, 0
        assert y + h + 3 <= W, 'Atlas voll'
        d.text((x - l, y - o), z, font=f, fill=255)
        eintr.append('{%d,%d,%d,%d,%d,%d,%d,%.2ff}' % (ord(z), x, y, b, h, l, o, f.getlength(z))); x += b + 3; hoch = max(hoch, h)
    zeilen.append('static const Zeichen %s[] = {%s};\n#define N_%s %d\n#define PX_%s %d' % (name, ','.join(eintr), name, len(eintr), name, px)); x, y, hoch = 2, y + hoch + 3, 0
p = bild.load(); t = bytearray()
for ky in range(0, W, 4):
    for kx in range(0, W, 8):
        for j in range(4): t += bytes(p[kx + i, ky + j] for i in range(8))
open(ziel + '/schrift.bin', 'wb').write(t)
open(ziel + '/schrift.h', 'w', newline='\n').write('typedef struct { u16 c, x, y, b, h; s16 ox, oy; float w; } Zeichen;\n' + '\n'.join(zeilen) + '\n')
print('Atlas ok, belegt bis Zeile', y)
