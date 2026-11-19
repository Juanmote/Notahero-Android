# Descarga los iconos de los 17 logros de Steam (se ejecuta en GitHub Actions, workflow iconos.yml).
# La página de estadísticas lleva los datos en JSON: api_name, icon_achieved, icon_unachieved.
import re, sys, urllib.request, os
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
H = {"User-Agent": "Mozilla/5.0"}
page = urllib.request.urlopen(urllib.request.Request("https://steamcommunity.com/stats/274270/achievements/?l=english", headers=H), timeout=60).read().decode("utf-8", "replace")
page = page.replace('\\"', '"')
base = "https://shared.fastly.steamstatic.com/community_assets/images/apps/274270/"
got = 0
for m in re.finditer(r'"api_name":"([A-Z0-9_]+)".*?"icon_achieved":"([0-9a-f]+\.jpg)","icon_unachieved":"([0-9a-f]+\.jpg)"', page):
    api, on, off = m.groups()
    for h, suf in ((on, ""), (off, "_gris")):
        data = urllib.request.urlopen(urllib.request.Request(base + h, headers=H), timeout=60).read()
        open(os.path.join(out, "logro_" + api.lower() + suf + ".jpg"), "wb").write(data)
    got += 1
    print(api, on, off)
print(got, "logros")
if got < 17: sys.exit(1)
