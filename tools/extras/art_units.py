#!/usr/bin/env python3
"""Agrupa el texto del libro de arte en unidades (párrafos o etiquetas) con su estilo.
Escribe art_units.json: id, página, caja, estilo base, alineación y el texto con marcas:
  <b>..</b> negrita, <i>..</i> cursiva, <s>..</s> seminegrita, <r>N</r> número rojo volado,
  <c #hex>..</c> color distinto del base.
"""
import json, sys
import pymupdf as fitz
from collections import Counter

SKIP_PAGES = set()


def style(span):
    f = span["font"].split("+")[-1]
    w = "r"
    if "Black" in f: w = "k"
    elif "Bold" in f: w = "b"
    elif "Semibold" in f: w = "s"
    it = "It" in f or "Italic" in f
    fam = "intro" if f.startswith("Intro") else ("bodoni" if "Bodoni" in f else ("brush" if "Brush" in f else ("other" if ("Koz" in f or "Times" in f) else "myriad")))
    return fam, w, it, round(span["size"], 1), span["color"]


def units_of(doc):
    units = []
    for pi, page in enumerate(doc):
        if pi + 1 in SKIP_PAGES:
            continue
        for bi, b in enumerate(page.get_text("dict")["blocks"]):
            if b["type"] != 0:
                continue
            groups = []
            for l in b["lines"]:
                spans = [s for s in l["spans"] if s["text"].strip() or s["text"] == " "]
                if not "".join(s["text"] for s in spans).strip():
                    continue
                x0, y0, x1, y1 = l["bbox"]
                sz = max(s["size"] for s in spans)
                g = groups[-1] if groups else None
                if g and abs(g["lx0"] - x0) < 25 and -0.6 * sz <= y0 - g["ly1"] < 0.9 * sz and abs(g["lx1"] - x1) < 400:
                    g["lines"].append(spans); g["ly1"] = y1; g["lx0"] = x0; g["lx1"] = x1
                    g["bbox"] = [min(g["bbox"][0], x0), g["bbox"][1], max(g["bbox"][2], x1), y1]
                    g["lb"].append(l["bbox"])
                else:
                    groups.append(dict(lines=[spans], lx0=x0, lx1=x1, ly1=y1, bbox=[x0, y0, x1, y1], lb=[l["bbox"]]))
            for gi, g in enumerate(groups):
                cnt = Counter()
                for spans in g["lines"]:
                    for s in spans:
                        cnt[style(s)] += len(s["text"].strip())
                base = cnt.most_common(1)[0][0]
                txt = []
                for spans in g["lines"]:
                    for s in spans:
                        st = style(s)
                        t = s["text"]
                        if st == base or not t.strip():
                            txt.append(t); continue
                        if st[1] in "bk" and st[4] in (0xd2232a, 0xef433f, 0xee2a59) and t.strip().isdigit():
                            txt.append(f"<r>{t.strip()}</r>" + (" " if t.endswith(" ") else "")); continue
                        tag = t
                        if st[4] != base[4]:
                            tag = f"<c #{st[4]:06x}>{tag}</c>"
                        if st[2] and not base[2]: tag = f"<i>{tag}</i>"
                        if not st[2] and base[2]: tag = f"<n>{tag}</n>"
                        if st[1] != base[1]:
                            tag = {"b": "<b>%s</b>", "k": "<b>%s</b>", "s": "<s>%s</s>", "r": "<w>%s</w>"}[st[1]] % tag
                        if abs(st[3] - base[3]) > 1:
                            tag = f"<z {st[3]}>{tag}</z>"
                        txt.append(tag)
                    txt.append("\n")
                text = "".join(txt).strip()
                # alineación
                lb = g["lb"]
                if len(lb) > 1:
                    lefts = [r[0] for r in lb]; rights = [r[2] for r in lb]; mids = [(r[0] + r[2]) / 2 for r in lb]
                    sp = lambda v: max(v) - min(v)
                    al = "left" if sp(lefts) < 3 else ("right" if sp(rights) < 3 else ("center" if sp(mids) < 4 else "left"))
                else:
                    al = "left"
                units.append(dict(id=f"{pi+1}-{bi}-{gi}", page=pi + 1, bbox=[round(v, 1) for v in g["bbox"]],
                                  lines=[[round(v, 1) for v in r] for r in lb],
                                  base=dict(fam=base[0], w=base[1], it=base[2], size=base[3], color=f"#{base[4]:06x}"),
                                  align=al, text=text))
    return units


if __name__ == "__main__":
    doc = fitz.open(sys.argv[1])
    u = units_of(doc)
    json.dump(u, open("art_units.json", "w"), ensure_ascii=False, indent=1)
    for x in u:
        print(f"## {x['id']} {x['base']['fam']}{x['base']['w']}{'i' if x['base']['it'] else ''}{x['base']['size']:g} {x['align']}\n{x['text']}")
