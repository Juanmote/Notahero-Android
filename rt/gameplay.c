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
        rt_log("carga: %s: %llu imágenes descomprimidas (%.1f MB) en %.0f ms; %llu texturas preparadas en %.0f ms", what,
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

uint64_t rt_callback(Cpu *c, uint64_t fn, int n, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3);

/* ---------------- línea final de los créditos del juego (pantalla 16): "- Ported by Juanmote -"
 * Las tarjetas (Creds_358, lista Frames+0x4f38) suben solas; su valor A (+0x50) es el borde de abajo. La última
 * tarjeta es la que muestra el fotograma 34 (como en el evento 4050). La línea nueva va debajo de la
 * última tarjeta y sube con ella (la dibuja filters.c encima de la imagen). El evento 4050 vuelve al menú (pantalla
 * 13) cuando la última tarjeta sale por arriba: se retrasa hasta que también haya salido la línea. */
#define FR_NEXT 0x6048
#define CR_LIST 0x4f38
#define CR_LASTFRAME 34
#define CR_GAP 26.0
#define CR_H 18.0                 /* alto de la línea (coordenadas del juego): lo usa filters.c */
static struct { int on, has, held; double y, vy, last_a; } cr;

/* posición (borde de arriba, coordenadas del juego) de la línea; 0 si no hay que dibujarla */
int nah_credits_line(float *y) {
    if (!cr.on || !cr.has) return 0;
    if (cr.y > 460 || cr.y + CR_H < -2) return 0;
    *y = (float)cr.y;
    return 1;
}

static void credits_update(uint64_t f) {
    int fi = (int)LD32(f + 0x18);
    if (fi != 16) { memset(&cr, 0, sizeof cr); return; }
    if (!cr.on) { memset(&cr, 0, sizeof cr); cr.on = 1; rt_log("créditos: pantalla de créditos"); }
    /* la última tarjeta es la que muestra el fotograma 34 (lo mismo que mira el evento 4050) */
    uint64_t base = LD64(f + CR_LIST);
    int n = (int)LD64(f + CR_LIST + 8);
    double a_last = 0;
    int found = 0;
    if (base && n > 1 && n < 400)
        for (int i = 1; i < n; i++) {
            uint64_t o = LD64(base + 16 * (uint64_t)i);
            if (!o || !LD64(o + 0x20)) continue;
            int fr = (int16_t)LD16(o + 0xa6);
            if (fr == -1) fr = (int16_t)LD16(o + 0xa4);
            if (fr != CR_LASTFRAME) continue;
            a_last = LDF64(LD64(o + 0x20) + 0x50);
            found = 1;
            break;
        }
    if (found) {
        if (cr.has) { double d = a_last - cr.last_a; if (d < 0 && d > -20) cr.vy = d; }
        cr.last_a = a_last;
        cr.y = a_last + CR_GAP;
        if (!cr.has) { cr.has = 1; rt_log("créditos: última tarjeta, línea final preparada"); }
    } else if (cr.has) cr.y += cr.vy < 0 ? cr.vy : -1.0;
    if (!cr.has) return;
    int next = (int)LD32(f + FR_NEXT);
    if (cr.y + CR_H > -2) {
        /* aún se ve (o está por salir): el fin de los créditos por la última tarjeta espera */
        if (next == 13 && (!found || a_last < 0)) {
            ST32(f + FR_NEXT, 0xffffffffu);
            if (!cr.held) rt_log("créditos: fin retrasado hasta que salga la línea final");
            cr.held = 1;
        }
    } else if (cr.held && next == -1) {
        ST32(f + FR_NEXT, 13);
        cr.held = 0;
        rt_log("créditos: fin, con la línea final");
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
    credits_update(self);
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
