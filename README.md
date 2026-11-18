# Not a Hero — Android (recomp nativo)

Port nativo ARM64 de **Not a Hero** (versión Steam con el DLC *Me, Myself and BunnyLord*).
No es emulación: el ejecutable de Linux (`bin64/Chowdren`) se traduce instrucción a instrucción a C y se compila para Android.

## Uso
1. Instala la APK de la última Release.
2. Copia el contenido de la versión **Linux** de Steam en `/sdcard/NotAHero/`
   (`Assets.dat`, `bin64/Chowdren`, `Audio`, `Bin`, `Src`, `menu`, ...).
3. Abre la app, concede "Acceso a todos los archivos" y pulsa "Comprobar de nuevo".
4. Elige idioma, modo de pantalla y filtro, y pulsa **JUGAR**.

El DLC *Me, Myself and BunnyLord* está desbloqueado (la comprobación de Steam se sustituye).

### Controles
- **Táctiles**: cruceta y botones (DISPARAR, RECARGAR, DESLIZAR, LANZAR, RESET, MENU). En modo automático se ocultan al usar un mando físico y vuelven al tocar la pantalla. Cada botón pulsa el botón del mando que el juego tenga asignado a esa acción (lee `Bin/Profile.ini`, así que respetan lo que remapees en el juego).
- **Vibración**: la que pide el juego va al mando externo si tiene motor; si no, a la consola o al móvil. Se puede desactivar en el launcher.

La APK no lleva nada del juego: código y datos se leen de tu copia.
Si algo falla, los logs (`notahero_log.txt`, `notahero_consola.txt`, `notahero_logcat.txt`) quedan en la carpeta del juego y en `Android/data/com.notahero.recomp/files/`.

## Compilar
Actions → **Compilar APK** → *Run workflow* con el número de versión. La APK se sube directamente a la Release (sin artefactos).
El binario de Linux está en `game/bin64/Chowdren` (repo privado; es tu copia).

## Estructura
- `tools/recomp.py` — recompilador x86_64 → C
- `tools/gen_imports.py` — puentes a librerías del sistema (libc, SDL2, GL, OpenAL)
- `rt/` — runtime (carga del binario, shims de glibc, Steam, GL)
- `rt/input.c` — mando virtual para los táctiles, mezcla de mandos y vibración
- `rt/overrides.c` — funciones del juego sustituidas (DLC, idioma, escalado, pantalla completa); lista en `OVERRIDES` de `tools/recomp.py`
- `android/` — launcher, manifest y empaquetado sin Gradle
- `scripts/` — dependencias (SDL2 2.30.9, gl4es parcheado, OpenAL 1.23.1) y proceso completo
