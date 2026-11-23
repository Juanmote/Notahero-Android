/* Opciones de juego: avance rápido, diálogos rápidos, trucos y logros.
 *
 * Avance rápido: Frame::update (0x635490) está envuelta (WRAPS en tools/recomp.py). Cada vez que el juego
 * actualiza la pantalla, el envoltorio llama al original 1, 2, 3 o 4 veces. Solo se dibuja (y se espera
 * al vsync) una vez, así que el juego va más rápido sin tocar el reloj. Entre una actualización extra y la
 * siguiente se borran los "recién pulsado" del mando y el teclado, para que una pulsación no cuente varias veces.
 *   - Avance rápido: mientras se mantiene el gatillo derecho (RT). Los gatillos dejan de llegar al juego.
 *   - Diálogos rápidos: automático en las pantallas de sesión informativa y resumen de BunnyLord.
 *
 * Trucos: el jugador es la lista de objetos que lee .\Bin\Charactertypes.ini (eventos 1354 y 4409):
 *   valor alterable A = HEALTH (vida), B = MAXAMMO, C = munición actual (empieza igual que B).
 *   Pantalla de partida 4 (índice 3): lista en Frames+0x3eb0; pantalla 23 (índice 22, el DLC): Frames+0x5330.
 *   - Munición infinita: C = B en cada actualización. Armas especiales (granadas, etc.): valor U (+0xf0),
 *     el contador que pinta el HUD; no baja nunca del máximo visto (y como mínimo 2, para que no llegue a 0
 *     en la misma actualización en la que se lanza la última y el juego quite el arma).
 *   - Invulnerable: la vida de verdad no es A sino el valor N (+0xb8) del objeto de la lista Frames+0x11f0
 *     (el mismo en la partida y en el DLC). El daño de cada actualización se acumula en el valor +0xc0 del
 *     objeto de Frames+0x1270 y lo aplica Frames::event_func_301 (0x67d4e0, envuelta): con el truco se pone
 *     a 0 antes. Si N llega a ser negativo, el evento siguiente resta 10 a A (muerte). Además N y A no bajan
 *     nunca del máximo visto (por si hay daño por otras vías: explosiones, caídas...).
 *   - Dificultad (NAH_DIFF): el mismo acumulador de daño se multiplica (fácil x0,5, difícil x1,5, muy difícil x2,
 *     un toque x6). La vida máxima es 5 (se regenera de 1 en 1) y se muere al bajar de 0.
 *
 * Logros: SteamObject::unlock_achievement (0x92c710) está sustituida: guarda el logro en logros.txt
 * (carpeta de la app) y avisa a Java para mostrar el aviso en pantalla. */
#include "shim.h"
#include "SDL.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <malloc.h>
#ifdef __ANDROID__
#include <jni.h>
#endif

void rt_log(const char *fmt, ...);
int nah_frame_index(void);
void F_635490_orig(Cpu *c);

#define G_MANAGER        0xd7e260ull
#define M_KEYS           0x84         /* InputList del teclado */
#define M_MOUSE          0x10c        /* InputList del ratón */
#define M_JOY_PRESSED    0x1d4        /* botones recién pulsados (máscara) */
#define M_JOY_RELEASED   0x1d8        /* botones recién soltados */
#define FRAME_LOOP_COUNT 0x604c       /* actualizaciones desde que empezó la pantalla */

#define ALT_HEALTH 0x50
#define ALT_MAXAMMO 0x58
#define ALT_AMMO 0x60
#define ALT_SPECIALS 0xf0
#define FR_LIFE_LIST 0x11f0   /* objeto con la vida real en el valor +0xb8 */
#define FR_DMG_LIST  0x1270   /* acumulador de daño de la actualización en el valor +0xc0 */
#define ALT_LIFE 0xb8
#define ALT_DMG  0xc0

/* ---------------- opciones (variables de entorno puestas por android_main.c) */
static int opt_read, opt_ff = 0, opt_dialog = 1, opt_god, opt_ammo;
static double opt_dmg = 1.0;             /* dificultad: multiplicador del daño que recibe el jugador */
static const char *opt_diff = "normal";
int nah_profile_unlocked(void);          /* libc_shim.c */
static void read_options(void);
int nah_ff_enabled(void) { read_options(); return opt_ff > 1; }

static int envint(const char *n, int def) {
    const char *e = getenv(n);
    return e && *e ? atoi(e) : def;
}
static void read_options(void) {
    if (opt_read) return;
    opt_read = 1;
    opt_ff = envint("NAH_FF", 0);           /* 0/1 = sin avance rápido; 2..4 = factor con RT */
    opt_dialog = envint("NAH_DIALOG", 1);   /* 1 = normal; 2..4 = factor en diálogos */
    opt_god = envint("NAH_GOD", 0);
    opt_ammo = envint("NAH_AMMO", 0);
    const char *d = getenv("NAH_DIFF");
    if (d && *d) opt_diff = d;
    opt_dmg = !strcmp(opt_diff, "facil") ? 0.5 : !strcmp(opt_diff, "dificil") ? 1.5 : !strcmp(opt_diff, "muy") ? 2.0
            : !strcmp(opt_diff, "extremo") ? 6.0 : 1.0;
    rt_log("dificultad: %s (daño x%.1f), perfil: %s", opt_diff, opt_dmg, nah_profile_unlocked() ? "desbloqueado" : "principal");
    if (opt_ff > 4) opt_ff = 4;
    if (opt_dialog > 4) opt_dialog = 4;
    rt_log("juego: avance rápido %s, diálogos x%d, invulnerable %s, munición infinita %s",
           opt_ff > 1 ? (opt_ff == 2 ? "x2 (RT)" : opt_ff == 3 ? "x3 (RT)" : "x4 (RT)") : "no",
           opt_dialog < 1 ? 1 : opt_dialog, opt_god ? "sí" : "no", opt_ammo ? "sí" : "no");
}

/* pantallas con diálogos de BunnyLord: sesión informativa (pantallas 12 y 22) y resumen (13 y 24).
 * La selección de misión (8 y 21) no se acelera: es un menú y el cursor iría demasiado rápido. */
static int is_dialog_frame(int fi) {
    return fi == 11 || fi == 12 || fi == 21 || fi == 23;
}

/* gatillo derecho de cualquier mando (sin pasar por el filtro que se los oculta al juego) */
static int rt_held(void) {
    for (int i = 0, n = SDL_NumJoysticks(); i < n; i++) {
        SDL_GameController *gc = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (gc && SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) return 1;
    }
    return 0;
}

static int speed_factor(void) {
    int fi = nah_frame_index();
    if (opt_ff > 1 && rt_held()) return opt_ff;
    if (opt_dialog > 1 && is_dialog_frame(fi)) return opt_dialog;
    return 1;
}

/* entre dos actualizaciones extra: lo "recién pulsado" pasa a "mantenido" */
static void age_list(uint64_t list) {
    int n = (int)LD32(list + 4);
    if (n < 0 || n > 16) return;
    for (int i = 0; i < n; i++) {
        uint64_t e = list + 8 + 8 * (uint64_t)i;
        if (LD8(e + 4) == 0) ST8(e + 4, 1);
    }
}
static void clear_once_inputs(void) {
    age_list(G_MANAGER + M_KEYS);
    age_list(G_MANAGER + M_MOUSE);
    ST32(G_MANAGER + M_JOY_PRESSED, 0);
    ST32(G_MANAGER + M_JOY_RELEASED, 0);
}

/* ---------------- trucos */
static struct { uint64_t obj; double max, spmax; } hp[32];
static int hp_n;
static unsigned last_loop;
static double life_max;
static uint64_t life_obj;

static uint64_t first_alt(uint64_t frame, uint64_t list) {
    uint64_t obj = LD64(frame + list);
    if (!obj) return 0;
    return LD64(obj + 0x20);
}

static void apply_cheats(uint64_t frame) {
    if (!opt_god && !opt_ammo) return;
    int fi = (int)LD32(frame + 0x18);
    uint64_t list;
    if (fi == 3) list = frame + 0x3eb0;
    else if (fi == 22) list = frame + 0x5330;
    else return;
    unsigned loop = LD32(frame + FRAME_LOOP_COUNT);
    if (loop < last_loop) { hp_n = 0; life_max = 0; life_obj = 0; }  /* pantalla nueva o reinicio del nivel */
    last_loop = loop;
    if (opt_god) {
        uint64_t la = first_alt(frame, FR_LIFE_LIST);
        if (la) {
            if (la != life_obj) { life_obj = la; life_max = 0; }
            double v = LDF64(la + ALT_LIFE);
            if (v > life_max) {
                if (life_max == 0) rt_log("invulnerable: vida %.0f", v);
                life_max = v;
            } else if (v < life_max) STF64(la + ALT_LIFE, life_max);
        }
    }
    uint64_t items = LD64(list + 8);
    int n = (int)LD64(list + 0x10);
    if (!items || n < 2 || n > 64) return;
    for (int i = 1; i < n; i++) {
        uint64_t obj = LD64(items + 16 * (uint64_t)i);
        if (!obj) continue;
        uint64_t alt = LD64(obj + 0x20);
        if (!alt) continue;
        int k;
        for (k = 0; k < hp_n && hp[k].obj != obj; k++) ;
        if (k == hp_n) {
            if (hp_n >= 32) continue;
            hp[k].obj = obj; hp[k].max = LDF64(alt + ALT_HEALTH); hp[k].spmax = 0; hp_n++;
        }
        if (opt_ammo) {
            double mx = LDF64(alt + ALT_MAXAMMO);
            if (mx > 0 && LDF64(alt + ALT_AMMO) < mx) STF64(alt + ALT_AMMO, mx);
            double sp = LDF64(alt + ALT_SPECIALS);
            if (sp > hp[k].spmax) {
                if (hp[k].spmax == 0) rt_log("munición infinita: armas especiales %.0f", sp);
                hp[k].spmax = sp < 2 ? 2 : sp;
            }
            if (hp[k].spmax > 0 && sp < hp[k].spmax) STF64(alt + ALT_SPECIALS, hp[k].spmax);
        }
        if (opt_god) {
            double h = LDF64(alt + ALT_HEALTH);
            if (h > hp[k].max) hp[k].max = h;
            else if (h < hp[k].max) STF64(alt + ALT_HEALTH, hp[k].max);
        }
    }
}

/* ---------------- controles por defecto del port
 * El objeto de configuración del mando (Frames+0x370) guarda el botón de cada acción en sus valores alterables
 * (números de Chowdren: 1 A, 2 B, 3 X, 4 Y, 5 LB, 6 RB, 7 Back, 8 Start). Cuando el juego pone los suyos de
 * serie (sin configuración propia, SETUP=0, o con "restablecer" en las opciones) son X disparo, A deslizar,
 * B recargar, RB lanzar, LB cámara lenta: se cambian por los del port, que dejan libres R1 (zoom) y L3 (captura):
 *   Y disparo, B deslizar, X recargar, A lanzar (el resto igual). Al guardar, el juego los escribe en Profile.ini. */
#define CTRL_LIST 0x370
static const int ctl_off[7] = { 0x58, 0x60, 0x68, 0x70, 0x98, 0x78, 0x80 };  /* disparo, deslizar, recargar, lanzar, cámara lenta, reiniciar, pausa */
static const double ctl_game[7] = { 3, 1, 2, 6, 5, 7, 8 };
static const double ctl_port[7] = { 4, 2, 3, 1, 5, 7, 8 };
static void port_default_controls(uint64_t frame) {
    uint64_t o = LD64(frame + CTRL_LIST);
    if (!o) return;
    uint64_t a = LD64(o + 0x20);
    if (!a) return;
    for (int i = 0; i < 7; i++) if (LDF64(a + ctl_off[i]) != ctl_game[i]) return;
    for (int i = 0; i < 7; i++) STF64(a + ctl_off[i], ctl_port[i]);
    rt_log("controles: los de serie del juego cambiados por los del port (Y disparo, B deslizar, X recargar, A lanzar)");
}

/* Botón SDL asignado ahora mismo a una acción (0 disparo, 1 deslizar, 2 recargar, 3 lanzar, 4 cámara lenta,
 * 5 reiniciar, 6 pausa), leído del objeto de mando del juego: así la vibración sigue al botón aunque se cambie
 * en las opciones del juego. -1 si no se sabe (aún no hay pantalla, o valor raro). */
int nah_action_button(int act) {
    static const int sdl_of[11] = { -1, SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X,
        SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
        SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK };
    if (act < 0 || act > 6) return -1;
    uint64_t f = LD64(G_MANAGER);
    if (!f) return -1;
    uint64_t o = LD64(f + CTRL_LIST);
    if (!o) return -1;
    uint64_t a = LD64(o + 0x20);
    if (!a) return -1;
    double v = LDF64(a + ctl_off[act]);
    int n = (int)v;
    return (v == n && n >= 1 && n <= 10) ? sdl_of[n] : -1;
}

/* memoria en uso (para valorar el rebobinado): se apunta en cada cambio de pantalla */
static void log_memory(int fi) {
    struct mallinfo mi = mallinfo();
    rt_log("memoria: pantalla %d, %.1f MB en uso", fi, mi.uordblks / 1048576.0);
}

/* ---------------- tiempos de carga: las actualizaciones largas (cargas de pantalla y de nivel) se apuntan con lo
 * que se ha leído de disco en ellas (libc_shim.c), para saber si en las consolas lentas cuesta el disco o la CPU */
extern volatile uint64_t nah_io_open_n, nah_io_open_fail, nah_io_open_us, nah_io_read_bytes, nah_io_read_us, nah_io_read_n;
extern volatile uint64_t nah_zlib_us, nah_zlib_n, nah_zlib_out, nah_upload_us, nah_upload_n;   /* perf.c */
void nah_load_prof(int on);
static uint64_t mono_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + t.tv_nsec / 1000; }
typedef struct { uint64_t t, on, of, ous, rb, rus, rn, zus, zn, zout, uus, un; } IoSnap;
static void io_snap(IoSnap *s) {
    s->t = mono_us(); s->on = nah_io_open_n; s->of = nah_io_open_fail; s->ous = nah_io_open_us;
    s->rb = nah_io_read_bytes; s->rus = nah_io_read_us; s->rn = nah_io_read_n;
    s->zus = nah_zlib_us; s->zn = nah_zlib_n; s->zout = nah_zlib_out; s->uus = nah_upload_us; s->un = nah_upload_n;
}
static void io_log(const char *what, int fi, const IoSnap *a) {
    IoSnap b; io_snap(&b);
    rt_log("carga: %s (pantalla %d) %.0f ms; archivos abiertos %llu (%llu no existen) en %.0f ms; leídos %.1f MB en %llu lecturas, %.0f ms",
           what, fi, (b.t - a->t) / 1000.0, (unsigned long long)(b.on - a->on), (unsigned long long)(b.of - a->of),
           (b.ous - a->ous) / 1000.0, (b.rb - a->rb) / 1048576.0, (unsigned long long)(b.rn - a->rn), (b.rus - a->rus) / 1000.0);
    if (b.zn != a->zn || b.un != a->un)
        rt_log("carga: %s: %llu imágenes descomprimidas (%.1f MB) en %.0f ms; %llu texturas subidas en %.0f ms", what,
               (unsigned long long)(b.zn - a->zn), (b.zout - a->zout) / 1048576.0, (b.zus - a->zus) / 1000.0,
               (unsigned long long)(b.un - a->un), (b.uus - a->uus) / 1000.0);
}

/* ---------------- envoltorio de Frame::update */
static uint64_t call_orig(Cpu *c, uint64_t self) {
    c->r[7] = self;
    c->r[4] -= 8; ST64(c->r[4], 0);   /* dirección de retorno falsa: el original hace ret */
    F_635490_orig(c);
    return c->r[0];
}

/* ---------------- Bunny Lord y los héroes en las dos campañas (opción NAH_SWAP = si)
 * Las dos campañas comparten la lista de niveles (Src/LEVELS/SETTINGS.ini: 1..25 normales, 30..32 del DLC).
 * Pantallas (índice = número de frame - 1):
 *   11 sesión informativa normal -> 2 selección de personaje -> 5 transición -> 3 partida normal
 *   21 sesión informativa del DLC -> 22 partida de Bunny Lord (sin selección)
 *   5 (Frames::handle_frame_6_events) mira el nivel (valor +0x68 de Frames+0x6020): < 30 -> 3, >= 30 -> 22.
 * Selección de personaje (pantalla 2, handle_frame_3_events): cursor = valor A (+0x50) del objeto Frames+0x5f0,
 * 0..8 con vuelta (de 8 a 0 y de 0 a 8). Cada índice tiene su objeto (abajo) y pone el tipo de personaje en el
 * valor global +0x40 (lo lee la partida y Charactertypes.ini).
 * Con la opción:
 *   - En la selección se añade una casilla más, Bunny Lord, entre el último y el primero: se crea un Player2_463
 *     (el Bunny Lord jugable) en la pantalla. Mientras está elegido, el cursor del juego se queda en el último.
 *   - La sesión informativa del DLC pasa por la selección (21 -> 2) y "volver" vuelve al mapa del DLC (2 -> 20).
 *   - En la transición (5): con Bunny Lord elegido -> 22 (tipo 0, para que la pantalla 22 no cree también un
 *     héroe); con un héroe -> 3, sea el nivel que sea. */
#define FR_NEXT 0x6048
#define FR_CURSOR 0x5f0
#define FR_STRIP 0x730
#define FN_SET_VISIBLE 0x636df0ull
#define FN_FORCE_FRAME 0x914750ull
#define FN_STOP_ANIM 0x917a50ull
#define FN_START_ANIM 0x917a60ull
#define FN_CREATE_BL 0x5cfb50ull
#define FN_ADD_OBJECT 0x635880ull
uint64_t rt_callback(Cpu *c, uint64_t fn, int n, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);
static const int sel_obj[9] = { 0x630, 0x670, 0x870, 0x6f0, 0x8b0, 0x7f0, 0x6b0, 0x7b0, 0x830 };
static int opt_swap = -1;
static int pick_bl;          /* Bunny Lord elegido en la última selección */
static int dlc_route;        /* la selección se abrió desde la sesión del DLC */
static struct { uint64_t frame, bl; int in_bl, anchor, row; double last; } sel;

static double cursor_val(uint64_t self) {
    uint64_t o = LD64(self + FR_CURSOR);
    return o ? LDF64(LD64(o + 0x20) + 0x50) : -1;
}
static void set_cursor(Cpu *c, uint64_t self, int v) {
    uint64_t o = LD64(self + FR_CURSOR);
    if (!o) return;
    STF64(LD64(o + 0x20) + 0x50, (double)v);
    rt_callback(c, FN_FORCE_FRAME, 2, o, (uint64_t)v, 0, 0);
    uint64_t st = LD64(self + FR_STRIP);
    if (st) STF64(LD64(st + 0x20) + 0x58, 7.0 * v);
    for (int i = 0; i < 9; i++) { uint64_t h = LD64(self + sel_obj[i]); if (h) STF64(LD64(h + 0x20) + 0x60, 0.0); }
}

static void select_enter(Cpu *c, uint64_t self) {
    memset(&sel, 0, sizeof sel);
    sel.frame = self;
    sel.last = cursor_val(self);
    pick_bl = 0;
    int minx = 1 << 30, maxx = -(1 << 30), y = 0, n = 0;
    for (int i = 0; i < 9; i++) {
        uint64_t h = LD64(self + sel_obj[i]);
        if (!h) continue;
        int x = (int)LD32(h + 0x8); y += (int)LD32(h + 0xc); n++;
        if (x < minx) minx = x;
        if (x > maxx) maxx = x;
        rt_log("selección: casilla %d en %d,%d %s", i, x, (int)LD32(h + 0xc), (LD32(h + 0x18) & 1) ? "visible" : "oculta");
    }
    if (!n) return;
    y /= n;
    sel.row = maxx - minx > 200;
    int x = sel.row ? maxx + (maxx - minx) / 8 : LD32(LD64(self + sel_obj[8]) + 0x8);
    if (x > 680) x = 680;
    uint64_t bl = rt_callback(c, FN_CREATE_BL, 2, (uint64_t)(int64_t)x, (uint64_t)(int64_t)y, 0, 0);
    if (!bl) return;
    rt_callback(c, FN_ADD_OBJECT, 3, self, bl, 0, 0);
    sel.bl = bl;
    rt_callback(c, FN_STOP_ANIM, 1, bl, 0, 0, 0);
    if (!sel.row) rt_callback(c, FN_SET_VISIBLE, 2, bl, 0, 0, 0);
    rt_log("selección: Bunny Lord añadido en %d,%d (%s)", x, y, sel.row ? "fila" : "en el sitio del personaje elegido");
}

/* después de cada actualización de la pantalla de selección */
static void select_update(Cpu *c, uint64_t self) {
    if (!sel.bl) return;
    double now = cursor_val(self), prev = sel.last;
    if (now != prev) {
        int p = (int)prev, n = (int)now;
        if (!sel.in_bl) {
            if ((p >= 5 && n <= 3 && n < p) || (p <= 3 && n >= 5 && n > p)) {
                /* vuelta por un extremo: se entra en la casilla de Bunny Lord */
                sel.in_bl = 1;
                sel.anchor = n > p ? n : p;      /* el último índice, quede donde quede el cursor */
                if (n != sel.anchor) set_cursor(c, self, sel.anchor);
                rt_callback(c, FN_START_ANIM, 1, sel.bl, 0, 0, 0);
                rt_log("selección: Bunny Lord");
            }
        } else {
            sel.in_bl = 0;
            /* derecha: del último al primero (se queda); izquierda: al último */
            if (n > 3) set_cursor(c, self, sel.anchor);
            rt_callback(c, FN_STOP_ANIM, 1, sel.bl, 0, 0, 0);
            if (!sel.row) rt_callback(c, FN_SET_VISIBLE, 2, sel.bl, 0, 0, 0);
        }
        sel.last = cursor_val(self);
    }
    pick_bl = sel.in_bl;
    if (sel.in_bl) {
        uint64_t h = LD64(self + sel_obj[sel.anchor >= 0 && sel.anchor < 9 ? sel.anchor : 8]);
        if (h) {
            if (sel.row) rt_callback(c, FN_STOP_ANIM, 1, h, 0, 0, 0);
            else rt_callback(c, FN_SET_VISIBLE, 2, h, 0, 0, 0);
        }
        if (!sel.row) rt_callback(c, FN_SET_VISIBLE, 2, sel.bl, 1, 0, 0);
    }
}

static void swap_campaign(Cpu *c, uint64_t self, int fi, int fi_before) {
    if (opt_swap < 0) {
        const char *e = getenv("NAH_SWAP");
        opt_swap = e && *e && strcmp(e, "no") != 0;   /* "si" (y los valores antiguos bl/heroes/ambos) */
        rt_log("campaña: %s", opt_swap ? "Bunny Lord y héroes en las dos campañas" : "original");
    }
    if (!opt_swap) return;
    static int last = -1;
    (void)fi_before;
    if (fi == 2) {
        if (last != 2 || !sel.frame) select_enter(c, self);
        select_update(c, self);
    } else sel.frame = 0;
    last = fi;
    int next = (int)LD32(self + FR_NEXT);
    if (fi == 21 && next == 22) {
        ST32(self + FR_NEXT, 2); dlc_route = 1;
        rt_log("campaña: sesión del DLC -> selección de personaje");
    } else if (fi == 11 && next == 2) {
        dlc_route = 0;
    } else if (fi == 2 && next == 7 && dlc_route) {
        ST32(self + FR_NEXT, 20);
    } else if (fi == 5 && (next == 3 || next == 22)) {
        int to = pick_bl ? 22 : 3;
        uint64_t g = LD64(self + 0x6020);
        if (to == 22 && g) STF64(g + 0x40, 0.0);
        if (to != next) {
            ST32(self + FR_NEXT, (uint32_t)to);
            rt_log("campaña: nivel %.0f con %s", g ? LDF64(g + 0x68) : -1.0, to == 22 ? "Bunny Lord" : "un héroe");
        }
    }
}

void WR_frame_update(Cpu *c) {
    uint64_t self = c->r[7];
    read_options();
    static int last_fi = -2;
    static IoSnap level_start;
    static int level_wait;
    int fi = (int)LD32(self + 0x18);
    if (fi != last_fi) {
        last_fi = fi; log_memory(fi);
        /* entrada en la partida (3) o en la del DLC (22): se mide hasta que empieza a jugarse */
        int was = level_wait;
        level_wait = fi == 3 || fi == 22;
        if (level_wait) { io_snap(&level_start); nah_load_prof(1); }
        else if (was) nah_load_prof(0);
    }
    if (level_wait && LD8(self + 0x62b7)) { level_wait = 0; io_log("nivel listo para jugar", fi, &level_start); nah_load_prof(0); }
    { void nah_cz_frame(void); nah_cz_frame(); }
    int n = speed_factor();
    IoSnap up; io_snap(&up);
    uint64_t r = call_orig(c, self);
    if (mono_us() - up.t > 150000) io_log("actualización larga", (int)LD32(self + 0x18), &up);
    apply_cheats(self);
    port_default_controls(self);
    swap_campaign(c, self, (int)LD32(self + 0x18), fi);
    for (int k = 1; k < n && (r & 0xff); k++) {
        if ((int)LD32(self + 0x18) != fi) break;
        clear_once_inputs();
        r = call_orig(c, self);
        apply_cheats(self);
    }
    c->r[0] = r;
    c->r[4] += 8;                        /* ret del envoltorio */
}

/* daño de las balas al jugador (Frames::event_func_301) */
void F_67d4e0_orig(Cpu *c);
void WR_player_hit(Cpu *c) {
    uint64_t self = c->r[7];
    read_options();
    uint64_t da = first_alt(self, FR_DMG_LIST);
    if (da) {
        if (opt_god) STF64(da + ALT_DMG, 0.0);
        else if (opt_dmg != 1.0) {
            double d = LDF64(da + ALT_DMG);
            if (d > 0) STF64(da + ALT_DMG, d * opt_dmg);
        }
    }
    c->r[4] -= 8; ST64(c->r[4], 0);
    F_67d4e0_orig(c);
    c->r[4] += 8;
}

/* ---------------- créditos del juego (pantalla 16, frame 17)
 * Cada línea de los créditos es un objeto Creds_358 (un Active con una imagen por persona). Los eventos ponen a cada
 * uno su imagen (force_frame con un contador), miden su borde de abajo en el valor A y, cuando sube de 440, crean
 * el siguiente; los que salen por arriba se borran. Pero el constructor de Chowdren le da a todos los Creds los
 * MISMOS valores y marcas (global_data_1_creds, 0xd6e588): en cuanto la primera línea pone sus marcas, ninguna otra
 * recibe imagen ni crea la siguiente, y solo se ve una persona. Aquí cada línea nueva recibe sus propios valores. */
void F_5ae420_orig(Cpu *c);
void WR_create_creds(Cpu *c) {
    c->r[4] -= 8; ST64(c->r[4], 0);
    F_5ae420_orig(c);
    uint64_t o = c->r[0];
    if (o) {
        rt_callback(c, 0x636b80ull, 1, o, 0, 0, 0);   /* FrameObject::create_alterables */
        static int n;
        if (n++ < 3) rt_log("créditos: línea %d con valores propios", n);
    }
    c->r[0] = o;
    c->r[4] += 8;
}

/* ---------------- logros */
static void notify_java(const char *id) {
#ifdef __ANDROID__
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    if (!env) return;
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!act) return;
    jclass k = (*env)->GetObjectClass(env, act);
    jmethodID mid = (*env)->GetStaticMethodID(env, k, "achievement", "(Ljava/lang/String;)V");
    if (mid) {
        jstring s = (*env)->NewStringUTF(env, id);
        (*env)->CallStaticVoidMethod(env, k, mid, s);
        (*env)->DeleteLocalRef(env, s);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, k);
    (*env)->DeleteLocalRef(env, act);
#else
    (void)id;
#endif
}

static int already_unlocked(const char *path, const char *id) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[256];
    size_t n = strlen(id);
    int found = 0;
    while (fgets(line, sizeof line, f))
        if (!strncmp(line, id, n) && (line[n] == ' ' || line[n] == '\n' || line[n] == '\r' || !line[n])) { found = 1; break; }
    fclose(f);
    return found;
}

void OV_unlock_achievement(Cpu *c) {
    uint64_t str = c->r[6];
    const char *id = str ? (const char *)LD64(str) : NULL;
    if (!id || !*id) return;
    if (nah_profile_unlocked()) { rt_log("logro %s: no cuenta con el perfil desbloqueado", id); return; }
    char path[1024];
    const char *dir = getenv("NAH_APPDIR");
    snprintf(path, sizeof path, "%s/logros.txt", dir && *dir ? dir : ".");
    if (already_unlocked(path, id)) return;
    FILE *f = fopen(path, "a");
    if (f) {
        char stamp[32];
        time_t t = time(NULL);
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", localtime(&t));
        fprintf(f, "%s %s%s\n", id, stamp, (opt_god || opt_ammo) ? " trucos" : opt_dmg < 1.0 ? " facil" : "");
        fclose(f);
    }
    rt_log("LOGRO desbloqueado: %s", id);
    notify_java(id);
}
