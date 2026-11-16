/* Sustituciones de funciones concretas del juego (direcciones del Chowdren de Linux de Steam).
 * Se generan en tools/recomp.py (OVERRIDES): F_<dir> llama aquí en lugar del código original. */
#include "shim.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "SDL.h"

void rt_log(const char *fmt, ...);
uint64_t rt_callback(Cpu *c, uint64_t fn, int n, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);

#define A0 c->r[7]
#define RET(v) (c->r[0] = (uint64_t)(v))

/* direcciones del binario */
#define G_STEAM_LANGUAGE   0xdd2570ull  /* std::string steam_language */
#define G_STRING_ASSIGN    0x980730ull  /* std::string::assign(const char*, size_t) */
#define G_SCALE_TYPE       0xdaf0a0ull  /* int scale_type: 0 ajustar, 1 entero, 2 estirar */
#define G_IS_FULLSCREEN    0xdaf6d0ull  /* bool is_fullscreen */
#define G_WINDOW           0xdaf6f0ull  /* SDL_Window *global_window */
#define G_NO_RESIZE_SHADER 0xdaf640ull  /* bool disable_resize_shader */

/* El DLC "Me, Myself and BunnyLord" lo comprueba Steam: aquí siempre está. */
void OV_has_app(Cpu *c) {
    static int once;
    if (!once++) rt_log("Steam: comprobación de DLC %u -> disponible", (unsigned)A0);
    RET(1);
}

/* Idioma: el launcher pasa NAH_LANG (English, Spanish, French, German, Italian, Portuguese, Russian, Polish, Japanese) */
void OV_get_steam_language(Cpu *c) {
    static int done;
    if (!done) {
        done = 1;
        static char lang[32];
        const char *e = getenv("NAH_LANG");
        snprintf(lang, sizeof lang, "%s", e && *e ? e : "English");
        rt_log("idioma: %s", lang);
        rt_callback(c, G_STRING_ASSIGN, 3, G_STEAM_LANGUAGE, (uint64_t)lang, strlen(lang), 0);
    }
    RET(G_STEAM_LANGUAGE);
}

/* El juego pone "estirar" al arrancar; si el launcher eligió un modo, manda el del launcher. */
void OV_set_scale_type(Cpu *c) {
    int v = (int)A0;
    const char *e = getenv("NAH_SCALE");
    if (e && *e >= '0' && *e <= '2') v = *e - '0';
    ST32(G_SCALE_TYPE, v);
    rt_log("escalado: %d (%s)", v, v == 0 ? "ajustar" : v == 1 ? "entero" : "estirar");
}

/* En Android no hay ventana: siempre pantalla completa (así también se oculta la barra de notificaciones). */
void OV_set_fullscreen(Cpu *c) {
    SDL_Window *w = (SDL_Window *)LD64(G_WINDOW);
#ifdef __ANDROID__
    ST8(G_IS_FULLSCREEN, 1);
    if (w) SDL_SetWindowFullscreen(w, SDL_WINDOW_FULLSCREEN_DESKTOP);
#else
    int on = (int)(A0 & 0xff);
    ST8(G_IS_FULLSCREEN, on);
    if (w) SDL_SetWindowFullscreen(w, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#endif
}

/* se llama al crear la ventana y tras cargar el ejecutable */
void ov_after_window(void) { ST8(G_IS_FULLSCREEN, 1); }
void ov_apply_startup(void) {
    const char *e = getenv("NAH_SMOOTH");
    if (e && *e == '0') { ST8(G_NO_RESIZE_SHADER, 1); rt_log("filtro de escalado: desactivado (píxel duro)"); }
}
