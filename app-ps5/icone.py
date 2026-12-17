"""Gera icon0.png (512x512) da app Conquistas: degrade violeta, anel dourado e estrela. So biblioteca padrao."""
import math, struct, sys, zlib

T = 512

def png(caminho, px):
    def bloco(t, d):
        c = struct.pack('>I', len(d)) + t + d
        return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    raw = b''.join(b'\x00' + bytes(px[y * T * 3:(y + 1) * T * 3]) for y in range(T))
    with open(caminho, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + bloco(b'IHDR', struct.pack('>IIBBBBB', T, T, 8, 2, 0, 0, 0))
                + bloco(b'IDAT', zlib.compress(raw, 9)) + bloco(b'IEND', b''))

def mistura(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))

def dentro_estrela(x, y, cx, cy, r):
    v = []
    for i in range(10):
        a = -math.pi / 2 + i * math.pi / 5
        rr = r * (0.45 if i & 1 else 1)
        v.append((cx + math.cos(a) * rr, cy + math.sin(a) * rr))
    d = False
    j = 9
    for i in range(10):
        (xi, yi), (xj, yj) = v[i], v[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            d = not d
        j = i
    return d

px = bytearray(T * T * 3)
topo, baixo = (30, 14, 70), (88, 40, 170)
ouro, ouro2 = (255, 214, 90), (230, 150, 40)
c = T / 2
for y in range(T):
    for x in range(T):
        cor = mistura(topo, baixo, (x + y) / (2 * T))
        d = math.hypot(x + 0.5 - c, y + 0.5 - c)
        # brilho central
        g = max(0.0, 1 - d / 260) ** 2
        cor = mistura(cor, (150, 110, 255), g * 0.45)
        # anel
        cob = max(0.0, min(1.0, 182 - d + 0.5)) * max(0.0, min(1.0, d - 156 + 0.5))
        if cob:
            cor = mistura(cor, mistura(ouro, ouro2, y / T), cob)
        # estrela (com anti-aliasing por amostragem 2x2)
        s = sum(dentro_estrela(x + 0.25 + i * 0.5, y + 0.25 + j * 0.5, c, c + 6, 112) for i in range(2) for j in range(2)) / 4
        if s:
            cor = mistura(cor, mistura(ouro, ouro2, (y - 150) / 220), s)
        k = (y * T + x) * 3
        px[k:k + 3] = bytes(int(max(0, min(255, v))) for v in cor)

png(sys.argv[1], px)
print('icone gerado:', sys.argv[1])
