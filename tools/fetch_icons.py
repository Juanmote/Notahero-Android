# Descarga los iconos de los 17 logros de la página de estadísticas de Steam (se ejecuta en GitHub Actions)
import re, sys, urllib.request, html, os
NAMES = {"KEY TO THE CITY":"MAYOR","HEAD OF STATE":"PRIMINISTER","I'M THE KING":"KING_OF_ENGLAND","MEGALORD":"MEGALORD",
 "LIKE A BOSS":"LIKE_A_BOSS","PACIFISTING":"PACIFISTING","GET THE CHOPPA!":"GET_THE_CHOPPA","RABBIT RAMPAGE":"RABBIT_RAMPAGE",
 "MYSTERY DOOR":"MYSTERY_DOOR","YIPPEE-KAI-AY":"YIPPEE_KAI_AY","EASTERN PROMISE":"EASTERN_PROMISE","OVERKILL":"KILL_BOGDAN",
 "BARE CARDIO":"KILL_UPGRAYDD","EXECUTIONER":"EXECUTIONER","DEAD EYE":"DEAD_EYE","SELF-HELP 101":"SELF_HELP_101",
 "SELF-HELP DIPLOMA":"SELF_HELP_DIPLOMA"}
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
req = urllib.request.Request("https://steamcommunity.com/stats/274270/achievements/?l=english", headers={"User-Agent": "Mozilla/5.0"})
page = urllib.request.urlopen(req, timeout=60).read().decode("utf-8", "replace")
rows = re.findall(r'<img src="([^"]+\.jpg)"[^>]*>.*?<h3>(.*?)</h3>', page, re.S)
print(len(rows), "filas")
got = 0
for url, name in rows:
    name = html.unescape(name).strip().upper()
    if name not in NAMES: print("?", name); continue
    data = urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"}), timeout=60).read()
    p = os.path.join(out, "logro_" + NAMES[name].lower() + ".jpg")
    open(p, "wb").write(data); got += 1
    print(NAMES[name], url, len(data))
print(got, "iconos")
