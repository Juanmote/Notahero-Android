#!/usr/bin/env python3
"""Sustituye el texto inglés del libro de arte por la traducción de art_es.py."""
import json, re, sys, shutil, os
import pymupdf as fitz

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from art_es import T, MERGE

SRC, DST = sys.argv[1], sys.argv[2]
FD = "/tmp/artfonts"
os.makedirs(FD, exist_ok=True)
FILES = {
    "FiraSans-Regular.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-Regular.ttf",
    "FiraSans-Italic.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-Italic.ttf",
    "FiraSans-SemiBold.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-SemiBold.ttf",
    "FiraSans-SemiBoldItalic.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-SemiBoldItalic.ttf",
    "FiraSans-Bold.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-Bold.ttf",
    "FiraSans-BoldItalic.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-BoldItalic.ttf",
    "FiraSans-ExtraBold.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-ExtraBold.ttf",
    "FiraSans-ExtraBoldItalic.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/firasans/FiraSans-ExtraBoldItalic.ttf",
    "ArchivoBlack.ttf": "/usr/share/fonts/truetype/google-fonts/ofl/archivoblack/ArchivoBlack-Regular.ttf",
    "LMDemi.otf": "/usr/share/texmf/fonts/opentype/public/lm/lmromandemi10-regular.otf",
}
for k, v in FILES.items():
    shutil.copy(v, f"{FD}/{k}")
arch = fitz.Archive(FD)
CSS = """
@font-face {font-family: M; src: url(FiraSans-Regular.ttf);}
@font-face {font-family: M; src: url(FiraSans-Italic.ttf); font-style: italic;}
@font-face {font-family: M; src: url(FiraSans-SemiBold.ttf); font-weight: 600;}
@font-face {font-family: M; src: url(FiraSans-SemiBoldItalic.ttf); font-weight: 600; font-style: italic;}
@font-face {font-family: M; src: url(FiraSans-Bold.ttf); font-weight: bold;}
@font-face {font-family: M; src: url(FiraSans-BoldItalic.ttf); font-weight: bold; font-style: italic;}
@font-face {font-family: X; src: url(FiraSans-ExtraBold.ttf);}
@font-face {font-family: X; src: url(FiraSans-ExtraBoldItalic.ttf); font-style: italic;}
@font-face {font-family: K; src: url(ArchivoBlack.ttf);}
@font-face {font-family: D; src: url(LMDemi.otf);}
* {margin: 0; padding: 0;}
"""
MEAS = {k: fitz.Font(fontfile=f"{FD}/{k}") for k in FILES}

units = {u["id"]: u for u in json.load(open(os.path.join(os.path.dirname(SRC) or ".", "art_units.json")))}


def base_css(b):
    fam, w, it, size = b["fam"], b["w"], b["it"], b["size"]
    if fam == "intro":
        if w == "k":
            return dict(family="K", weight="normal", size=size * 0.86, lh=0.98, meas="ArchivoBlack.ttf", it=False)
        return dict(family="X", weight="normal", size=size * 0.95, lh=1.05, meas="FiraSans-ExtraBold.ttf", it=it)
    if fam == "brush":
        return dict(family="K", weight="normal", size=size * 0.7, lh=1.0, meas="ArchivoBlack.ttf", it=True)
    wt = {"r": "normal", "s": "600", "b": "bold", "k": "bold"}[w]
    meas = {"r": "FiraSans-Regular.ttf", "s": "FiraSans-SemiBold.ttf", "b": "FiraSans-Bold.ttf", "k": "FiraSans-Bold.ttf"}[w]
    if it:
        meas = meas.replace(".ttf", "Italic.ttf").replace("Regular", "")
        if meas == "FiraSans-Italic.ttf" or os.path.exists(f"{FD}/{meas}"):
            pass
        else:
            meas = "FiraSans-Italic.ttf"
    return dict(family="M", weight=wt, size=size * 0.93, lh=1.18, meas=meas, it=it)


def to_html(text, big=False):
    h = (text.replace("&", "&amp;"))
    rs = "font-size:9pt;vertical-align:super;" if big else ""
    h = re.sub(r"<r>(.*?)</r>", lambda m: f'<span style="font-family:M;font-weight:bold;font-style:normal;color:#d2232a;{rs}">{m.group(1)}</span>', h)
    h = re.sub(r"<z 83\.0>(.*?)</z>", r'<span style="font-family:D;font-size:80pt;line-height:0.82">\1</span>', h)
    h = re.sub(r"<z ([\d.]+)>", lambda m: f'<span style="font-size:{float(m.group(1))*0.93:.1f}pt;vertical-align:super">', h)
    h = h.replace("</z>", "</span>")
    h = h.replace("<b>", '<span style="font-weight:bold">').replace("</b>", "</span>")
    h = h.replace("<s>", '<span style="font-weight:600">').replace("</s>", "</span>")
    h = h.replace("<w>", '<span style="font-weight:normal">').replace("</w>", "</span>")
    h = h.replace("<i>", '<span style="font-style:italic">').replace("</i>", "</span>")
    h = h.replace("<n>", '<span style="font-style:normal">').replace("</n>", "</span>")
    h = re.sub(r"<c (#[0-9a-f]{6})>", r'<span style="color:\1">', h).replace("</c>", "</span>")
    return h.replace("\n", "<br>")


def plain(text):
    return re.sub(r"<[^>]*>", "", text)


def job_list():
    jobs = []
    used = set()
    for m in MERGE:
        us = [u for k, u in units.items() if any(k.startswith(p) for p in m["ids"])]
        used |= {u["id"] for u in us}
        main = max(us, key=lambda u: len(u["text"]))
        bb = [min(u["bbox"][0] for u in us), min(u["bbox"][1] for u in us), max(u["bbox"][2] for u in us), max(u["bbox"][3] for u in us)]
        jobs.append(dict(page=main["page"], units=us, bbox=bb, base=m.get("base", main["base"]), align=m["align"], text=m["text"], merged=True,
                         dx=m.get("dx", 0), dy=m.get("dy", 0)))
    for k, t in T.items():
        if k in used:
            continue
        u = units[k]
        extra = {}
        if isinstance(t, dict):
            extra = t; t = t["text"]
        jobs.append(dict(page=u["page"], units=[u], bbox=u["bbox"], base=u["base"], align=extra.get("align", u["align"]), text=t, merged=False,
                         dx=extra.get("dx", 0), dy=extra.get("dy", 0), cover=extra.get("cover", False)))
    return jobs


def main():
    doc = fitz.open(SRC)
    jobs = job_list()
    by_page = {}
    for j in jobs:
        by_page.setdefault(j["page"], []).append(j)
    allboxes = {}
    for u in units.values():
        allboxes.setdefault(u["page"], []).append(u["bbox"])
    for pno, js in sorted(by_page.items()):
        page = doc[pno - 1]
        for j in js:
            if j.get("cover"):
                continue
            for u in j["units"]:
                for r in u["lines"]:
                    rr = fitz.Rect(r)
                    mid, hh = (rr.y0 + rr.y1) / 2, (rr.y1 - rr.y0)
                    rr.y0, rr.y1 = mid - hh * 0.17, mid + hh * 0.17
                    page.add_redact_annot(rr, fill=False)
        page.apply_redactions(images=fitz.PDF_REDACT_IMAGE_NONE, graphics=fitz.PDF_REDACT_LINE_ART_NONE,
                              text=fitz.PDF_REDACT_TEXT_REMOVE)
        W, H = page.rect.width, page.rect.height
        for j in js:
            if j.get("cover"):
                for u in j["units"]:
                    for r in u["lines"]:
                        rr = fitz.Rect(r); h = rr.height
                        rr.y0 += h * 0.12; rr.y1 -= h * 0.1
                        page.draw_rect(rr, color=None, fill=(1, 1, 1), overlay=True)
        for j in js:
            b = base_css(j["base"])
            x0, y0, x1, y1 = j["bbox"]
            x0 += j["dx"]; x1 += j["dx"]; y0 += j["dy"]; y1 += j["dy"]
            explicit = "\n" in j["text"] or len(j["units"][0]["lines"]) == 1 and not j["merged"]
            font = MEAS[b["meas"]]
            if explicit:
                need = max(font.text_length(plain(l), fontsize=b["size"]) for l in j["text"].split("\n"))
                if "<z 83" in j["text"]:
                    need = max(need, MEAS["LMDemi.otf"].text_length("BUNNY", fontsize=80))
                width = max(x1 - x0, need * 1.04 + 3)
            else:
                width = x1 - x0 + 3
            if j["align"] == "right":
                rx1 = x1 + 1; rx0 = rx1 - width
            elif j["align"] == "center":
                cx = (x0 + x1) / 2; rx0 = cx - width / 2; rx1 = cx + width / 2
            else:
                rx0 = x0 - 0.5; rx1 = rx0 + width
            rx0 = max(rx0, 2); rx1 = min(rx1, W - 2)
            # altura: hasta la siguiente caja de abajo que se solape en horizontal (o +60%)
            limit = min(H - 20, y1 + max(30, (y1 - y0) * 0.9))
            mine = [u["bbox"] for u in j["units"]]
            for ob in allboxes[pno]:
                if ob in mine:
                    continue
                if ob[1] >= y1 - 1 and ob[0] < rx1 and ob[2] > rx0:
                    limit = min(limit, ob[1] - 2)
            rect = fitz.Rect(rx0, y0 - 1, rx1, max(limit, y1 + 2))
            style = (f"font-family:{b['family']};font-weight:{b['weight']};font-style:{'italic' if b['it'] else 'normal'};"
                     f"font-size:{b['size']:.2f}pt;line-height:{b['lh']};color:{j['base']['color']};text-align:{j['align']};")
            html = f'<div style="{style}">{to_html(j["text"], j["base"]["size"] > 14)}</div>'
            spare, scale = page.insert_htmlbox(rect, html, css=CSS, archive=arch, scale_low=0.55)
            if spare < 0 or scale < 0.85:
                print(f"p{pno} {j['units'][0]['id']}: escala {scale:.2f} sobra {spare:.1f}")
    doc.subset_fonts()
    doc.save(DST, garbage=4, deflate=True)


main()
