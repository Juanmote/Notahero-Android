# Not a Hero — Android (recomp nativo)

Port nativo ARM64 de **Not a Hero** (versión Steam con el DLC *Me, Myself and BunnyLord*).
No es emulación: el ejecutable de Linux (`bin64/Chowdren`) se traduce instrucción a instrucción a C y se compila para Android.

## Uso
1. Instala la APK de la última Release.
2. Copia el contenido de la versión **Linux** de Steam en `/sdcard/NotAHero/`
   (`Assets.dat`, `bin64/Chowdren`, `Audio`, `Bin`, `Src`, `menu`, ...).
3. Abre la app, concede "Acceso a todos los archivos" y pulsa "Comprobar de nuevo".

La APK no lleva nada del juego: código y datos se leen de tu copia.
Si algo falla, en la carpeta del juego queda `notahero_log.txt`.

## Compilar
Actions → **Compilar APK** → *Run workflow* con el número de versión. La APK se sube directamente a la Release (sin artefactos).
El binario de Linux está en `game/bin64/Chowdren` (repo privado; es tu copia).

## Estructura
- `tools/recomp.py` — recompilador x86_64 → C
- `tools/gen_imports.py` — puentes a librerías del sistema (libc, SDL2, GL, OpenAL)
- `rt/` — runtime (carga del binario, shims de glibc, Steam, GL)
- `android/` — launcher, manifest y empaquetado sin Gradle
- `scripts/` — dependencias (SDL2 2.30.9, gl4es parcheado, OpenAL 1.23.1) y proceso completo
