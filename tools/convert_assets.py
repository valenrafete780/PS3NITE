#!/usr/bin/env python3
"""Convierte PS3NITE_frenni.html -> archivos binarios big-endian para la PS3.
Uso: python3 tools/convert_assets.py PS3NITE_frenni.html pkg/USRDIR
Requiere: Pillow, numpy y ffmpeg en el PATH."""
import sys, re, json, base64, io, os, struct, subprocess
import numpy as np
from PIL import Image, ImageDraw, ImageFont

src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
os.makedirs(os.path.join(out, 'pir'), exist_ok=True)
s = open(src, encoding='utf-8').read()


def obj_after(marker):
    i = s.index(marker) + len(marker)
    d = 0
    j = i
    while True:
        c = s[j]
        if c == '{':
            d += 1
        elif c == '}':
            d -= 1
            if d == 0:
                break
        j += 1
    return json.loads(s[i:j + 1])


A = obj_after('const A=')
A['frenni'] = obj_after('A.frenni=')
b64 = lambda u: base64.b64decode(u.split(',', 1)[1] if u.startswith('data:') else u)


def half(h):
    h = h.astype(np.uint32)
    e = (h >> 10) & 31
    f = h & 1023
    sg = np.where(h & 32768, -1.0, 1.0)
    return np.where(e > 0, sg * np.power(2.0, e.astype(np.float64) - 15) * (1 + f / 1024.0),
                    sg * 6.1035e-5 * f / 1024.0).astype(np.float32)


def write_mesh(name, a, flipx_gun=False):
    P = np.frombuffer(b64(a['p']), dtype='<u2').reshape(-1, 3).astype(np.float64)
    N = np.frombuffer(b64(a['n']), dtype='i1').reshape(-1, 3).astype(np.float32) / 127
    U = half(np.frombuffer(b64(a['uv']), dtype='<u2')).reshape(-1, 2)
    I = np.frombuffer(b64(a['i']), dtype='<u2')
    mn = np.array(a['mn'])
    mx = np.array(a['mx'])
    pos = (mn + P / 65535.0 * (mx - mn)).astype(np.float32)
    n = len(pos)
    if flipx_gun:  # misma correccion que hace el juego con la escopeta
        L = pos[:, 2] > .3
        S = pos[:, 2] < -.3
        r = np.hypot(pos[:, 0], pos[:, 1])
        if (r[L].mean() if L.any() else 0) > (r[S].mean() if S.any() else 0):
            pos[:, 0] *= -1
            pos[:, 2] *= -1
            N[:, 0] *= -1
            N[:, 2] *= -1
    groups = a['g']
    bones = a.get('bones') or []
    skin = 'si' in a
    with open(os.path.join(out, name + '.msh'), 'wb') as f:
        f.write(b'MSH1')
        f.write(struct.pack('>5I', n, len(I), len(groups), len(bones), 1 if skin else 0))
        f.write(pos.astype('>f4').tobytes())
        f.write(N.astype('>f4').tobytes())
        f.write(U.astype('>f4').tobytes())
        f.write(I.astype('>u2').tobytes())
        if len(I) % 2:
            f.write(b'\0\0')
        for g in groups:
            f.write(struct.pack('>3I', g[0], g[1], g[2]))
        if skin:
            f.write(b64(a['si']))
            f.write(b64(a['sw']))
        for b in bones:
            f.write(struct.pack('>i3f', b['p'], *b['pos']))
    print(name, n, 'verts', len(I) // 3, 'tris', len(bones), 'bones')


def write_tex(name, img, maxs=1024, flip=False):
    img = img.convert('RGBA')
    if max(img.size) > maxs:
        k = maxs / max(img.size)
        img = img.resize((max(1, int(img.width * k)), max(1, int(img.height * k))), Image.LANCZOS)
    if flip:
        img = img.transpose(Image.FLIP_TOP_BOTTOM)
    a = np.asarray(img)
    argb = np.concatenate([a[..., 3:4], a[..., 0:3]], axis=-1)  # A8R8G8B8 en memoria big-endian
    with open(os.path.join(out, name + '.tex'), 'wb') as f:
        f.write(struct.pack('>2I', img.width, img.height))
        f.write(argb.tobytes())


def dec(u):
    return Image.open(io.BytesIO(b64(u)))


for k in ('jonesy', 'freddy', 'frenni', 'chest', 'chugjug'):
    write_mesh(k, A[k])
write_mesh('shotgun', A['shotgun'], flipx_gun=True)
for i, t in enumerate(A['jonesy']['tex']):
    write_tex(f'jonesy{i}', dec(t))
for i, t in enumerate(A['freddy']['tex']):
    write_tex(f'freddy{i}', dec(t), 512)
write_tex('frenni0', dec(A['frenni']['tex'][0]))
write_tex('shotgun0', dec(A['shotgun']['tex'][0]), 512)
write_tex('map', dec(A['map']['tex']), 1024, flip=True)  # el juego usa flipY=true en el terreno
write_tex('mini', dec(A['map']['mini']), 384)

# mapa de alturas
q = np.frombuffer(b64(A['map']['h']), dtype='<u2')
n = A['map']['n']
with open(os.path.join(out, 'map.hgt'), 'wb') as f:
    f.write(struct.pack('>I', n))
    f.write(q.astype('>u2').tobytes())
print('heightmap', n)

# logo y portadas de la tienda
pngs = [dec('data:image/png;base64,' + m)
        for m in re.findall(r'data:image/png;base64,([A-Za-z0-9+/=]+)', s)[:1]]
write_tex('logo', pngs[0], 512)
covers = re.findall(r'const COVER2?="(data:image/jpeg;base64,[^"]+)"', s)
for i, c in enumerate(covers[:2]):
    write_tex(f'cover{i}', dec(c), 128)

# fuente (atlas ASCII 32..126, 16x6 celdas de 32x40)
CW, CH = 32, 40
font = None
for p in ('/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf',
          '/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf'):
    if os.path.exists(p):
        font = ImageFont.truetype(p, 30)
        break
font = font or ImageFont.load_default()
atl = Image.new('RGBA', (CW * 16, CH * 6), (0, 0, 0, 0))
d = ImageDraw.Draw(atl)
for c in range(32, 127):
    k = c - 32
    x = (k % 16) * CW
    y = (k // 16) * CH
    d.text((x + 3, y + 2), chr(c), font=font, fill=(255, 255, 255, 255))
write_tex('font', atl, 1024)


# audio -> s16 big-endian estereo 24 kHz
def audio(name, b, rate):
    tmp = os.path.join(out, name + '.mp3')
    open(tmp, 'wb').write(b)
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', tmp, '-f', 's16be', '-ac', '2',
                    '-ar', str(rate), os.path.join(out, name + '.pcm')], check=True)
    os.remove(tmp)


for m in re.finditer(r'<audio id="(musaud2?|piraud)"[^>]*src="data:audio/mpeg;base64,([A-Za-z0-9+/=]+)"', s):
    audio({'musaud': 'song', 'musaud2': 'song2', 'piraud': 'pirate'}[m.group(1)],
          base64.b64decode(m.group(2)), 24000)

# animacion del token pirata (frames webp, 776x450 -> 388x225)
a0 = s.index('PIR_FR=[')
a1 = s.index('const pirAud', a0)
frames = re.findall(r'"data:image/webp;base64,([A-Za-z0-9+/=]+)"', s[a0:a1])
for i, fr in enumerate(frames):
    im = Image.open(io.BytesIO(base64.b64decode(fr))).convert('RGBA')
    im = im.resize((im.width // 2, im.height // 2), Image.LANCZOS)
    write_tex(f'pir/{i:03d}', im, 512)
open(os.path.join(out, 'pir', 'count.txt'), 'w').write(str(len(frames)))
print('pirate frames', len(frames))
