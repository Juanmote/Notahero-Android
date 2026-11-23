/* Zoom de la zona de juego.
 *
 * El juego pinta a 700x450: la zona de juego es la franja de arriba (0..375) y la barra inferior (HUD,
 * hudbackdrop_99 en y = 375) los 75 píxeles de abajo. Con zoom se dibuja (rt/filters.c) solo un trozo de
 * la zona de juego centrado en el jugador, ampliado a toda la franja de arriba; la barra se deja igual.
 *
 * Solo se aplica jugando de verdad: pantalla de partida (índices 3 y 22) y el grupo de eventos del juego
 * activo (byte Frames+0x62b7). Ese grupo está apagado durante la pantalla de carga del nivel (se enciende
 * al empezar a jugar) y en la pausa (al pausar se apaga y se enciende el del menú, 0x6282).
 *
 * Controles (solo jugando; el juego no ve los botones que se usan aquí):
 *   - stick derecho arriba/abajo, o R2 (acercar) / L2 (alejar): zoom libre entre x1 y x3;
 *   - R3 y/o R1 (opción NAH_ZBTN: r3, r1, ambos): zoom a la distancia de visión de los enemigos (otra vez,
 *     vuelve al zoom libre);
 *   - L3 y/o L1 (opción NAH_SHOTBTN: l3, l1, ambos, no): captura de pantalla (rt/filters.c).
 *
 * Barra inferior (opción NAH_HUD): original | mini (se quita la barra; munición arriba a la derecha,
 * misiones arriba a la izquierda y barra de vida sobre la cabeza al recibir daño) | oculta (sin nada).
 *
 * Distancia de visión: los enemigos ven al jugador cuando sus detectores (objetos colocados en cada enemigo
 * con la orden "CHECKFORPLR", listas Frames+0x29f0 y Frames+0x24f0) chocan con él. Se mide la anchura de
 * la caja de colisión de los detectores y se deja ver un poco más que eso a cada lado del jugador.
 *
 * Opción NAH_ZOOM (launcher): 0 desactivado; 1, 1.5, 2 zoom inicial; auto = empieza en la distancia de visión. */
#include "shim.h"
#include "SDL.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

void rt_log(const char *fmt, ...);
int nah_in_game(void);
void nah_shot_poll(void);

#define G_MANAGER   0xd7e260ull
#define F_DISPLAY_X 0x6034    /* Frame: esquina de la vista (x, y) */
#define F_DISPLAY_Y 0x6038
#define SRC_W 700.0f
#define SRC_H 450.0f
#define HUD_H 75.0f           /* barra inferior */
#define PLAY_H (SRC_H - HUD_H)
#define ZMAX 3.0f
#define MARGIN 60.0f          /* píxeles de más que se ven respecto a los enemigos */

static int enabled = -1;      /* -1 sin leer */
static float zoom = 1, shown = 1, saved = 1;
static int automode;
static float cx = SRC_W / 2, cy = PLAY_H / 2;
static int have_center;
static float sight;           /* anchura del detector más grande de la pantalla (0 = no medido) */
static int hud_mode = -1;     /* 0 original, 1 mini, 2 oculta */
static int zbtn = 3;          /* bits: 1 R3, 2 R1 */
static int shotbtn = 3;       /* bits: 1 L3, 2 L1 */

static void read_view_options(void) {
    if (hud_mode >= 0) return;
    const char *h = getenv("NAH_HUD"), *z = getenv("NAH_ZBTN"), *b = getenv("NAH_SHOTBTN");
    hud_mode = h && !strcmp(h, "mini") ? 1 : h && !strcmp(h, "oculta") ? 2 : 0;
    zbtn = z && !strcmp(z, "r3") ? 1 : z && !strcmp(z, "r1") ? 2 : 3;
    shotbtn = b && !strcmp(b, "l3") ? 1 : b && !strcmp(b, "l1") ? 2 : b && !strcmp(b, "no") ? 0 : 3;
    rt_log("vista: barra=%d botón zoom=%d botón captura=%d", hud_mode, zbtn, shotbtn);
}
int nah_hud_mode(void) { read_view_options(); return hud_mode; }

/* jugando de verdad: pantalla de partida y grupo de juego activo (no en la carga ni en la pausa) */
int nah_playing(void) {
    static int last = -1;
    int p = 0;
    if (nah_in_game()) {
        uint64_t f = LD64(0xd7e260ull);
        p = f && LD8(f + 0x62b7) != 0;
    }
    if (p != last) { rt_log("jugando: %s", p ? "sí" : "no (carga, pausa o fin)"); last = p; }
    return p;
}

int nah_zoom_enabled(void) {
    if (enabled < 0) {
        const char *e = getenv("NAH_ZOOM");
        if (!e || !*e) e = "1";
        enabled = strcmp(e, "0") != 0;
        if (!strcmp(e, "auto")) automode = 1;
        else { float z = (float)atof(e); zoom = z >= 1 ? (z > ZMAX ? ZMAX : z) : 1; }
        shown = zoom; saved = zoom;
        rt_log("zoom: %s (inicial %s)", enabled ? "activado" : "desactivado", e);
    }
    return enabled;
}

/* ---------------- mandos: se abren aquí también (el juego solo abre uno) */
static SDL_JoystickID ids[8];
static SDL_GameController *pads[8];
static int npads;

static void open_pads(void) {
    static Uint32 last;
    Uint32 t = SDL_GetTicks();
    if (last && t - last < 1000) return;
    last = t;
    for (int i = 0; i < npads; i++)
        if (pads[i] && !SDL_GameControllerGetAttached(pads[i])) { SDL_GameControllerClose(pads[i]); pads[i] = pads[--npads]; ids[i] = ids[npads]; i--; }
    for (int i = 0, n = SDL_NumJoysticks(); i < n && npads < 8; i++) {
        if (!SDL_IsGameController(i)) continue;
        SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(i);
        int k;
        for (k = 0; k < npads && ids[k] != id; k++) ;
        if (k < npads) continue;
        SDL_GameController *gc = SDL_GameControllerOpen(i);
        if (gc) { ids[npads] = id; pads[npads++] = gc; rt_log("zoom: mando %s", SDL_GameControllerName(gc)); }
    }
}

static float axis(SDL_GameControllerAxis a) {
    int best = 0;
    for (int i = 0; i < npads; i++) {
        int v = SDL_GameControllerGetAxis(pads[i], a);
        if (abs(v) > abs(best)) best = v;
    }
    return best / 32767.0f;
}
static int button(SDL_GameControllerButton b) {
    for (int i = 0; i < npads; i++) if (SDL_GameControllerGetButton(pads[i], b)) return 1;
    return 0;
}

/* ---------------- jugador y detectores */
static uint64_t frame_ptr(void) { return LD64(G_MANAGER); }

/* posición en pantalla (coordenadas del juego, y hacia abajo) del jugador; 0 si no se encuentra */
static int player_screen(float *x, float *y) {
    uint64_t f = frame_ptr();
    if (!f) return 0;
    int fi = (int)LD32(f + 0x18);
    uint64_t obj = LD64(f + (fi == 3 ? 0x3eb0 : 0x5330));
    if (!obj) return 0;
    int gx = (int)LD32(obj + 8), gy = (int)LD32(obj + 0xc);
    uint64_t lay = LD64(obj + 0x10);
    if (lay) { gx += (int)LD32(lay); gy += (int)LD32(lay + 4); }
    float px = (float)(gx - (int)LD32(f + F_DISPLAY_X)), py = (float)(gy - (int)LD32(f + F_DISPLAY_Y));
    uint64_t box = LD64(obj + 0x28);
    if (box) { /* centro de la caja de colisión si cuadra con el punto de anclaje */
        float bx = ((int)LD32(box + 8) + (int)LD32(box + 0x10)) * 0.5f - (int)LD32(f + F_DISPLAY_X);
        float by = ((int)LD32(box + 0xc) + (int)LD32(box + 0x14)) * 0.5f - (int)LD32(f + F_DISPLAY_Y);
        if (fabsf(bx - px) < 120 && fabsf(by - py) < 120) { px = bx; py = by; }
    }
    if (px < -50 || px > SRC_W + 50 || py < -50 || py > SRC_H + 50) return 0;
    *x = px; *y = py;
    return 1;
}

static float detector_width(void) {
    uint64_t f = frame_ptr();
    if (!f) return 0;
    static const uint64_t lists[] = { 0x29f0, 0x24f0 };
    float best = 0;
    for (int l = 0; l < 2; l++) {
        uint64_t list = f + lists[l];
        uint64_t items = LD64(list + 8);
        int n = (int)LD64(list + 0x10);
        if (!items || n < 2 || n > 512) continue;
        for (int i = 1; i < n; i++) {
            uint64_t o = LD64(items + 16 * (uint64_t)i);
            if (!o) continue;
            uint64_t box = LD64(o + 0x28);
            if (!box) continue;
            int w = (int)LD32(box + 0x10) - (int)LD32(box + 8);
            if (w > best && w < 2000) best = (float)w;
        }
    }
    return best;
}

/* ---------------- actualización por dibujo.
 * Devuelve 1 si hay que dibujar con zoom: zr = trozo de la textura (x, y desde abajo, ancho, alto) que va
 * a la franja de juego y *hud = altura de la barra (en píxeles de la textura). */
int nah_zoom_update(float dt, float zr[4], float *hud) {
    read_view_options();
    if (!nah_playing()) { have_center = 0; return 0; }
    open_pads();
    if (dt > 0.1f) dt = 0.1f;

    /* medida de la distancia de visión (cambia poco: se mide cada medio segundo) */
    static float acc;
    acc += dt;
    if (acc > 0.5f || sight == 0) {
        acc = 0;
        float w = detector_width();
        if (w > 0 && fabsf(w - sight) > 1) {
            static int logs;
            if (logs++ < 12) rt_log("zoom: detectores de los enemigos de %.0f px de ancho", w);
            sight = w;
        }
    }

    /* mandos */
    float ry = axis(SDL_CONTROLLER_AXIS_RIGHTY), rt = axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT), lt = axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    float rate = 0;
    if (fabsf(ry) > 0.25f) rate -= (ry > 0 ? ry - 0.25f : ry + 0.25f) / 0.75f;
    if (rt > 0.15f) rate += (rt - 0.15f) / 0.85f;
    if (lt > 0.15f) rate -= (lt - 0.15f) / 0.85f;
    static int r3_last;
    int r3 = ((zbtn & 1) && button(SDL_CONTROLLER_BUTTON_RIGHTSTICK)) || ((zbtn & 2) && button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
    if (r3 && !r3_last) {
        automode = !automode;
        if (!automode) zoom = saved; else saved = zoom;
        rt_log("zoom: %s", automode ? "distancia de visión" : "libre");
    }
    r3_last = r3;
    if (!nah_zoom_enabled()) rate = 0, automode = 0, zoom = 1;
    if (rate != 0) {
        if (automode) { automode = 0; zoom = shown; }
        zoom *= expf(rate * 1.4f * dt);
    }
    if (automode && nah_zoom_enabled()) {
        float half = sight > 0 ? sight + MARGIN : 0;
        zoom = half > 0 ? (SRC_W / 2) / half : 1.5f;
    }
    if (zoom < 1) zoom = 1;
    if (zoom > ZMAX) zoom = ZMAX;
    shown += (zoom - shown) * (dt * 8 > 1 ? 1 : dt * 8);
    if (shown < 1.004f && zoom == 1) {
        shown = 1; have_center = 0;
        if (hud_mode == 0) return 0;
        /* sin zoom pero sin barra: la zona de juego entera */
        zr[0] = 0; zr[1] = HUD_H; zr[2] = SRC_W; zr[3] = PLAY_H;
        *hud = 0;
        return 1;
    }

    /* centro: el jugador, suavizado */
    float px, py;
    if (player_screen(&px, &py)) {
        if (!have_center || fabsf(px - cx) > 250 || fabsf(py - cy) > 200) { cx = px; cy = py; have_center = 1; }
        else { float k = dt * 10 > 1 ? 1 : dt * 10; cx += (px - cx) * k; cy += (py - cy) * k; }
    }
    float w = SRC_W / shown, h = PLAY_H / shown;
    float x0 = cx - w / 2, y0 = cy - h / 2;
    if (x0 < 0) x0 = 0;
    if (x0 > SRC_W - w) x0 = SRC_W - w;
    if (y0 < 0) y0 = 0;
    if (y0 > PLAY_H - h) y0 = PLAY_H - h;
    zr[0] = x0;
    zr[1] = SRC_H - (y0 + h);   /* la textura tiene la y hacia arriba */
    zr[2] = w;
    zr[3] = h;
    *hud = hud_mode == 0 ? HUD_H : 0;
    return 1;
}

/* ---------------- barra elegida también fuera del juego activo
 * En la pausa y en el menú de muerte (reiniciar, elegir nivel, cambiar personaje) el grupo de juego está apagado
 * y antes se volvía a la imagen original con la barra de serie. Ahora, si ya se ha jugado en esta pantalla, se
 * mantiene la barra elegida (mini u oculta) sin zoom. Durante la carga del nivel (aún no se ha jugado) se deja
 * la imagen original. Al reiniciar el nivel el contador de actualizaciones de la pantalla vuelve a empezar. */
int nah_hud_keep(float zr[4], float *hud) {
    read_view_options();
    static int fr = -2, started;
    static unsigned last_loop;
    uint64_t f = LD64(G_MANAGER);
    if (!f) return 0;
    int fi = (int)LD32(f + 0x18);
    unsigned loop = LD32(f + 0x604c);
    if (fi != fr || loop < last_loop) { fr = fi; started = 0; }
    last_loop = loop;
    if (!nah_in_game()) return 0;
    if (nah_playing()) { started = 1; return 0; }
    if (!started || hud_mode == 0) return 0;
    zr[0] = 0; zr[1] = HUD_H; zr[2] = SRC_W; zr[3] = PLAY_H;
    *hud = 0;
    return 1;
}

/* ---------------- botón de captura (lo lee filters.c) */
static int shot_req;
void nah_shot_poll(void) {
    static int last;
    open_pads();
    int b = ((shotbtn & 1) && button(SDL_CONTROLLER_BUTTON_LEFTSTICK)) || ((shotbtn & 2) && button(SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
    if (b && !last) shot_req = 1;
    last = b;
}
int nah_shot_take(void) { int r = shot_req; shot_req = 0; return r; }

/* ---------------- vida del jugador (para la barra sobre la cabeza)
 * La vida es el valor +0xb8 del objeto de Frames+0x11f0: máximo 5 (el juego la limita a 5 en el evento 2128 y la
 * regenera de 1 en 1 cada medio segundo sin recibir daño, evento 2124). Algunos eventos suman de golpe (+1, +5)
 * antes de que el límite la recorte, así que el máximo no se mide: es 5. Antes se tomaba el mayor valor visto y,
 * tras una de esas sumas, la barra ya no se llenaba nunca (5 de 6) y se quedaba en pantalla. */
#define LIFE_MAX 5.0
/* vida (0..5) o -1 si no se sabe; *hx, *hy = encima de la cabeza (coordenadas del juego) */
float nah_player_life(float *hx, float *hy) {
    uint64_t f = frame_ptr();
    if (!f) return -1;
    uint64_t lo = LD64(f + 0x11f0);
    if (!lo) return -1;
    uint64_t la = LD64(lo + 0x20);
    if (!la) return -1;
    double v = LDF64(la + 0xb8);
    int fi = (int)LD32(f + 0x18);
    uint64_t obj = LD64(f + (fi == 3 ? 0x3eb0 : 0x5330));
    if (!obj) return -1;
    uint64_t box = LD64(obj + 0x28);
    float x, top;
    if (box) {
        x = ((int)LD32(box + 8) + (int)LD32(box + 0x10)) * 0.5f;
        top = (float)(int)LD32(box + 0xc);
    } else {
        int gx = (int)LD32(obj + 8), gy = (int)LD32(obj + 0xc);
        uint64_t lay = LD64(obj + 0x10);
        if (lay) { gx += (int)LD32(lay); gy += (int)LD32(lay + 4); }
        x = (float)gx; top = gy - 40.0f;
    }
    *hx = x - (int)LD32(f + F_DISPLAY_X);
    *hy = top - (int)LD32(f + F_DISPLAY_Y);
    return (float)(v < 0 ? 0 : v > LIFE_MAX ? LIFE_MAX : v);
}

/* el juego no ve los controles del zoom (stick derecho, gatillos y R3) mientras se juega */
int nah_zoom_hides_axis(int a) {
    if (!nah_zoom_enabled() || !nah_playing()) return 0;
    return a == SDL_CONTROLLER_AXIS_RIGHTX || a == SDL_CONTROLLER_AXIS_RIGHTY ||
           a == SDL_CONTROLLER_AXIS_TRIGGERLEFT || a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
}
int nah_zoom_hides_button(int b) {
    read_view_options();
    if (b == SDL_CONTROLLER_BUTTON_LEFTSTICK) return (shotbtn & 1) != 0;
    if (b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER) return (shotbtn & 2) && nah_playing();
    if (!nah_zoom_enabled() || !nah_playing()) return 0;
    if (b == SDL_CONTROLLER_BUTTON_RIGHTSTICK) return (zbtn & 1) != 0;
    if (b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) return (zbtn & 2) != 0;
    return 0;
}
