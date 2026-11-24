#!/usr/bin/env python3
"""Recoloca y reajusta los textos traducidos del cómic dentro de sus bocadillos.

Los textos traducidos son bloques BT..ET con /F_SANS, /F_ITAL o /F_MONO (Helvetica/Courier).
Para cada bloque: se mira el bocadillo en la página renderizada SIN textos, se busca la
combinación de cuerpo de letra y cortes de línea que cabe entera y se centra en su bocadillo.
"""
import re, sys, subprocess, tempfile, os, io
import numpy as np
from PIL import Image
from scipy import ndimage, signal
import pypdf
from pypdf.generic import ContentStream, NameObject
from reportlab.pdfbase.pdfmetrics import stringWidth

SRC, DST = sys.argv[1], sys.argv[2]
DEBUG = os.environ.get("DEBUG")
PX = 3.0  # píxeles por punto
OURS = {b"/F_SANS": "Helvetica-Bold", b"/F_ITAL": "Helvetica-BoldOblique", b"/F_MONO": "Courier-Bold"}

BT_RE = re.compile(rb"BT\s(.*?)\sET", re.S)


def parse_block(body):
    font = re.search(rb"(/F_\w+)\s+([\d.]+)\s+Tf", body)
    if not font or font.group(1) not in OURS:
        return None
    color = re.search(rb"([\d.]+\s+[\d.]+\s+[\d.]+\s+[\d.]+)\s+k", body)
    lines = []
    for m in re.finditer(rb"1 0\.0 0\.0 1 ([\d.\-]+) ([\d.\-]+) Tm\s*<([0-9a-fA-F]*)> Tj", body):
        lines.append((float(m.group(1)), float(m.group(2)), bytes.fromhex(m.group(3).decode()).decode("cp1252")))
    if not lines:
        return None
    return dict(font=font.group(1), fname=OURS[font.group(1)], size=float(font.group(2)),
                color=color.group(1) if color else b"0 0 0 1", lines=lines)


def text_box(b):
    s = b["size"]
    xs = [x for x, y, t in b["lines"]]
    xe = [x + stringWidth(t, b["fname"], s) for x, y, t in b["lines"]]
    ys = [y for x, y, t in b["lines"]]
    return min(xs), min(ys) - 0.22 * s, max(xe), max(ys) + 0.75 * s


def render(pdf_path, pageno):
    with tempfile.TemporaryDirectory() as d:
        subprocess.run(["pdftoppm", "-r", str(int(72 * PX)), "-f", str(pageno + 1), "-l", str(pageno + 1),
                        "-png", pdf_path, f"{d}/p"], check=True)
        f = [x for x in os.listdir(d)][0]
        return np.asarray(Image.open(f"{d}/{f}").convert("RGB")).astype(np.int16)


def wraps(words, maxlines):
    """Todas las formas de partir la lista de palabras en 1..maxlines líneas (palabras enteras)."""
    n = len(words)
    out = []
    def rec(i, acc):
        if len(acc) > maxlines:
            return
        if i == n:
            out.append(list(acc)); return
        for j in range(i + 1, n + 1):
            acc.append(" ".join(words[i:j])); rec(j, acc); acc.pop()
    if n <= 12:
        rec(0, [])
    else:
        seen = set()
        for target in range(8, 60):
            ls, cur = [], ""
            for w in words:
                if cur and len(cur) + 1 + len(w) > target:
                    ls.append(cur); cur = w
                else:
                    cur = (cur + " " + w).strip()
            ls.append(cur)
            if tuple(ls) not in seen:
                seen.add(tuple(ls)); out.append(ls)
    return out


def main():
    reader = pypdf.PdfReader(SRC)
    writer = pypdf.PdfWriter(clone_from=reader)
    # copia sin textos para medir bocadillos
    bare = pypdf.PdfWriter(clone_from=reader)
    pages_data = []
    for i, pg in enumerate(bare.pages):
        data = pg.get_contents().get_data()
        blocks = [(m.start(), m.end(), parse_block(m.group(1))) for m in BT_RE.finditer(data)]
        pages_data.append((data, blocks))
        keep = bytearray(); last = 0
        for s, e, b in blocks:
            if b:
                keep += data[last:s]; last = e
        keep += data[last:]
        o=pypdf.generic.DecodedStreamObject(); o.set_data(bytes(keep)); pg.replace_contents(o)
    tmp = tempfile.mktemp(suffix=".pdf"); bare.write(tmp)

    report = []
    for pi, pg in enumerate(writer.pages):
        data, blocks = pages_data[pi]
        ours = [(s, e, b) for s, e, b in blocks if b]
        if not ours:
            continue
        H_pt = float(pg.mediabox.height)
        img = render(tmp, pi)
        Hp, Wp, _ = img.shape
        taken = np.zeros((Hp, Wp), bool)
        new_blocks = {}
        for s_, e_, b_ in ours:
            if b_["font"] == b"/F_MONO" and b_["size"] > 12:
                x0, y0, x1, y1 = text_box(b_)
                taken[int((H_pt - y1) * PX) - 6:int((H_pt - y0) * PX) + 6, int(x0 * PX) - 6:int(x1 * PX) + 6] = True
        # bloques grandes primero (son los que menos sitio tienen)
        order = sorted(range(len(ours)), key=lambda k: -len("".join(t for _, _, t in ours[k][2]["lines"])))
        for k in order:
            s, e, b = ours[k]
            if b["font"] == b"/F_MONO" and b["size"] > 12:
                continue  # rótulos grandes de pantalla
            x0, y0, x1, y1 = text_box(b)
            cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
            px, py = int(cx * PX), int((H_pt - cy) * PX)
            # color de fondo del bocadillo: el más claro y frecuente en la caja del texto
            bx0, bx1 = max(0, int(x0 * PX)), min(Wp, int(x1 * PX))
            by0, by1 = max(0, int((H_pt - y1) * PX)), min(Hp, int((H_pt - y0) * PX))
            patch = img[by0:by1, bx0:bx1].reshape(-1, 3)
            light = patch[patch.sum(1) > patch.sum(1).max() - 60]
            seed_col = np.median(light, 0)
            sim = np.abs(img - seed_col).max(2) < 38
            lab, _ = ndimage.label(sim)
            sub = lab[by0:by1, bx0:bx1]
            ids, cnt = np.unique(sub[sub > 0], return_counts=True)
            if not len(ids):
                report.append((pi + 1, b["lines"][0][2], "sin bocadillo")); continue
            mask = lab == ids[np.argmax(cnt)]
            mask = ndimage.binary_fill_holes(mask)
            area_pt2 = mask.sum() / PX / PX
            if area_pt2 > 0.25 * Wp * Hp / PX / PX:
                report.append((pi + 1, b["lines"][0][2], "fondo abierto, se deja")); continue
            margin = int(2.2 * PX)
            inner = ndimage.binary_erosion(mask, iterations=margin) & ~taken
            words = " ".join(t for _, _, t in b["lines"]).split()
            lead_ratio = (b["lines"][0][1] - b["lines"][1][1]) / b["size"] if len(b["lines"]) > 1 else 1.17
            # ¿cabe ya tal cual y está centrado?
            best = None
            ys_, xs_ = np.nonzero(inner)
            for scale in [1.0, 0.95, 0.9, 0.85, 0.8, 0.75, 0.7]:
                size = b["size"] * scale
                lead = size * lead_ratio
                cands = []
                for ls in wraps(words, max(len(b["lines"]) + 2, 2)):
                    widths = [stringWidth(t, b["fname"], size) for t in ls]
                    cands.append((ls, widths))
                # preferir formas parecidas a la original y equilibradas
                cands.sort(key=lambda c: (abs(len(c[0]) - len(b["lines"])), max(c[1]) - min(c[1])))
                for ls, widths in cands[:60]:
                    n = len(ls)
                    hh = int(np.ceil((lead * (n - 1) + size * 0.97) * PX)) + 1
                    ww = int(np.ceil(max(widths) * PX)) + 1
                    shape = np.zeros((hh, ww), bool)
                    for li, w in enumerate(widths):
                        top = int(li * lead * PX); bot = int((li * lead + size * 0.97) * PX)
                        l = int((ww - w * PX) / 2)
                        shape[top:bot + 1, l:l + int(w * PX) + 1] = True
                    if hh > inner.shape[0] or ww > inner.shape[1]:
                        continue
                    # posiciones (centro) donde la forma cabe entera
                    conv = signal.fftconvolve(inner.astype(np.float32), shape[::-1, ::-1].astype(np.float32), mode="valid")
                    ok = conv > shape.sum() - 0.5
                    if not ok.any():
                        continue
                    labs, nl = ndimage.label(ok)
                    # componente más cercano a la posición original
                    oy, ox = py - hh // 2, px - ww // 2
                    cy_, cx_ = np.nonzero(ok)
                    d = (cy_ - oy) ** 2 + (cx_ - ox) ** 2
                    comp = labs[cy_[np.argmin(d)], cx_[np.argmin(d)]]
                    cyy, cxx = np.nonzero(labs == comp)
                    ty, tx = int(round(cyy.mean())), int(round(cxx.mean()))
                    if not ok[ty, tx]:
                        j = np.argmin((cyy - ty) ** 2 + (cxx - tx) ** 2); ty, tx = cyy[j], cxx[j]
                    best = (size, lead, ls, widths, ty, tx, hh, ww, shape)
                    break
                if best:
                    break
            if not best:
                report.append((pi + 1, b["lines"][0][2], "NO CABE")); continue
            size, lead, ls, widths, ty, tx, hh, ww, shape = best
            # posición nueva en puntos
            ccx = (tx + ww / 2) / PX
            top_pt = H_pt - ty / PX
            moved = abs(ccx - cx) + abs((top_pt - (lead * (len(ls) - 1) + size * 0.97) / 2) - cy)
            if size == b["size"] and ls == [t for _, _, t in b["lines"]] and moved < 2.0:
                taken[ty:ty + hh, tx:tx + ww] |= ndimage.binary_dilation(shape, iterations=3)
                continue
            taken[ty:ty + hh, tx:tx + ww] |= ndimage.binary_dilation(shape, iterations=3)
            out = [b"BT", b["color"] + b" k", b["font"] + b" %.2f Tf" % size]
            for li, (t, w) in enumerate(zip(ls, widths)):
                base = top_pt - li * lead - size * 0.75
                out.append(b"1 0 0 1 %.3f %.3f Tm" % (ccx - w / 2, base))
                out.append(b"<" + t.encode("cp1252").hex().encode() + b"> Tj")
            out.append(b"ET")
            new_blocks[s] = (e, b"\n".join(out))
            report.append((pi + 1, " ".join(ls), "%s %.1f→%.1f movido %.1fpt" % ("reflujo" if ls != [t for _, _, t in b["lines"]] else "", b["size"], size, moved)))
        if new_blocks:
            res = bytearray(); last = 0
            for s in sorted(new_blocks):
                e, nb = new_blocks[s]
                res += data[last:s] + nb; last = e
            res += data[last:]
            o = pypdf.generic.DecodedStreamObject(); o.set_data(bytes(res)); pg.replace_contents(o)
    writer.compress_identical_objects()
    writer.write(DST)
    for r in report:
        print(*r, sep=" | ")


main()
