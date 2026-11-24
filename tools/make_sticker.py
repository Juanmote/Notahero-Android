#!/usr/bin/env python3
"""Dibuja el rótulo «SUPER DEFINITIVE SNAZZY EDITION · BY JUANMOTE» en píxel art (PNG con transparencia)
para el launcher. Uso: make_sticker.py salida.png"""
import sys, math, random
from PIL import Image, ImageDraw

# letra de píxeles 5x7 (solo las que hacen falta)
G = {
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "J": ["00111", "00010", "00010", "00010", "00010", "10010", "01100"],
    "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "Z": ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
    "!": ["00100", "00100", "00100", "00100", "00100", "00000", "00100"],
    " ": ["00000"] * 7,
    "*": ["00100", "10101", "01110", "11111", "01110", "10101", "00100"],
}

BLACK = (12, 6, 16, 255)
PINK = (255, 40, 170, 255)
PINK_D = (170, 0, 110, 255)
PINK_L = (255, 140, 215, 255)
YELLOW = (255, 230, 0, 255)
YELLOW_D = (230, 150, 0, 255)
WHITE = (255, 255, 255, 255)
PURPLE = (115, 0, 128, 255)
PURPLE_L = (150, 30, 166, 255)
RED = (225, 20, 40, 255)
CYAN = (60, 230, 230, 255)


def text_px(s, sc, gap=1):
    """lista de (x, y) de los píxeles encendidos, a escala sc, y ancho total"""
    pts = []
    x = 0
    for ch in s:
        g = G[ch]
        for r, row in enumerate(g):
            for c, v in enumerate(row):
                if v == "1":
                    for dy in range(sc):
                        for dx in range(sc):
                            pts.append((x + c * sc + dx, r * sc + dy))
        x += (5 + gap) * sc
    return pts, x - gap * sc


def blit_text(im, s, x0, y0, sc, fill, outline=None, shadow=None, wobble=0, seed=1, shade=None):
    rnd = random.Random(seed)
    x = x0
    for i, ch in enumerate(s):
        dy = int(round(math.sin(i * 1.7 + seed) * wobble)) if wobble else 0
        pts, w = text_px(ch, sc)
        ox, oy = x, y0 + dy
        px = im.load()
        S = set(pts)
        if shadow:
            for (a, b) in pts:
                for k in range(1, sc + 2):
                    put(px, im, ox + a + k, oy + b + k, shadow)
        if outline:
            for (a, b) in pts:
                for dx in (-sc // 2 - 1, 0, sc // 2 + 1):
                    for dyy in (-sc // 2 - 1, 0, sc // 2 + 1):
                        put(px, im, ox + a + dx, oy + b + dyy, outline)
        for (a, b) in pts:
            col = fill
            if shade and b >= 4 * sc:
                col = shade
            put(px, im, ox + a, oy + b, col)
        x += 6 * sc
    return x - x0


def put(px, im, x, y, c):
    if 0 <= x < im.width and 0 <= y < im.height:
        px[x, y] = c


def starburst(d, cx, cy, r0, r1, n, fill, outline):
    pts = []
    for i in range(n * 2):
        a = math.pi * i / n - math.pi / 2
        r = r1 if i % 2 == 0 else r0
        pts.append((cx + r * math.cos(a) * 1.55, cy + r * math.sin(a)))
    d.polygon(pts, fill=outline)
    pts2 = []
    for i in range(n * 2):
        a = math.pi * i / n - math.pi / 2
        r = (r1 if i % 2 == 0 else r0) - 4
        pts2.append((cx + r * math.cos(a) * 1.55, cy + r * math.sin(a)))
    d.polygon(pts2, fill=fill)


def sparkle(im, x, y, s, col):
    px = im.load()
    for k in range(-s, s + 1):
        put(px, im, x + k, y, col)
        put(px, im, x, y + k, col)
    put(px, im, x, y, WHITE)


def main(out):
    W, H = 300, 170
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    # estrella de fondo (amarilla con borde negro), como una pegatina de oferta
    starburst(d, W // 2, H // 2 - 4, 58, 80, 14, YELLOW, BLACK)
    starburst(d, W // 2, H // 2 - 4, 50, 66, 14, (255, 245, 120, 255), YELLOW)

    # SUPER: blanco con sombra rosa, un poco inclinado por escalones
    sc = 3
    _, w = text_px("SUPER", sc)
    blit_text(im, "SUPER", (W - w) // 2 - 30, 18, sc, WHITE, outline=BLACK, shadow=PINK_D, wobble=2, seed=3)
    # DEFINITIVE: cinta roja, letra pequeña
    sc = 2
    _, w = text_px("DEFINITIVE", sc)
    rx0, ry0 = (W - w) // 2 + 14, 44
    d.rectangle([rx0 - 8, ry0 - 4, rx0 + w + 8, ry0 + 14 + 3], fill=BLACK)
    d.rectangle([rx0 - 6, ry0 - 2, rx0 + w + 6, ry0 + 14 + 1], fill=RED)
    d.polygon([(rx0 - 8, ry0 - 4), (rx0 - 18, ry0 + 6), (rx0 - 8, ry0 + 17)], fill=BLACK)
    d.polygon([(rx0 + w + 8, ry0 - 4), (rx0 + w + 18, ry0 + 6), (rx0 + w + 8, ry0 + 17)], fill=BLACK)
    blit_text(im, "DEFINITIVE", rx0, ry0, sc, WHITE)
    # SNAZZY: enorme, rosa con borde amarillo y negro, letras saltarinas
    sc = 6
    _, w = text_px("SNAZZY", sc)
    x0, y0 = (W - w) // 2, 68
    blit_text(im, "SNAZZY", x0, y0, sc, PINK, outline=BLACK, shadow=BLACK, wobble=3, seed=5, shade=PINK_D)
    # brillo en la parte de arriba de cada letra
    px = im.load()
    for yy in range(y0 - 4, y0 + 2 * sc):
        for xx in range(x0, x0 + w):
            if px[xx, yy] == PINK:
                px[xx, yy] = PINK_L
    # EDITION: blanco sobre barra negra (como el logo del juego)
    sc = 2
    _, w = text_px("EDITION", sc)
    ex0, ey0 = (W - w) // 2 + 26, 120
    d.rectangle([ex0 - 5, ey0 - 4, ex0 + w + 4, ey0 + 14 + 3], fill=BLACK)
    blit_text(im, "EDITION", ex0, ey0, sc, WHITE)
    # BY JUANMOTE: etiqueta morada torcida abajo a la izquierda
    sc = 2
    _, w = text_px("BY JUANMOTE", sc)
    bx0, by0 = 40, 146
    d.rectangle([bx0 - 6, by0 - 5, bx0 + w + 5, by0 + 14 + 4], fill=BLACK)
    d.rectangle([bx0 - 4, by0 - 3, bx0 + w + 3, by0 + 14 + 2], fill=PURPLE)
    d.rectangle([bx0 - 4, by0 - 3, bx0 + w + 3, by0 - 2], fill=PURPLE_L)
    blit_text(im, "BY JUANMOTE", bx0, by0, sc, YELLOW, shadow=BLACK)
    # destellos
    for (x, y, s) in [(30, 70, 4), (268, 52, 5), (250, 150, 3), (60, 30, 3), (232, 110, 3)]:
        sparkle(im, x, y, s, CYAN)
    # escalado sin suavizar
    im = im.resize((W * 4, H * 4), Image.NEAREST)
    im.save(out)


if __name__ == "__main__":
    main(sys.argv[1])
