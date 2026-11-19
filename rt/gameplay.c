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
 *   - Munición infinita: C = B en cada actualización.
 *   - Invulnerable: A no baja nunca del máximo visto para ese objeto.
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

/* ---------------- opciones (variables de entorno puestas por android_main.c) */
static int opt_read, opt_ff = 0, opt_dialog = 1, opt_god, opt_ammo;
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
static struct { uint64_t obj; double max; } hp[32];
static int hp_n;
static unsigned last_loop;

static void apply_cheats(uint64_t frame) {
    if (!opt_god && !opt_ammo) return;
    int fi = (int)LD32(frame + 0x18);
    uint64_t list;
    if (fi == 3) list = frame + 0x3eb0;
    else if (fi == 22) list = frame + 0x5330;
    else return;
    unsigned loop = LD32(frame + FRAME_LOOP_COUNT);
    if (loop < last_loop) hp_n = 0;         /* pantalla nueva o reinicio del nivel */
    last_loop = loop;
    uint64_t items = LD64(list + 8);
    int n = (int)LD64(list + 0x10);
    if (!items || n < 2 || n > 64) return;
    for (int i = 1; i < n; i++) {
        uint64_t obj = LD64(items + 16 * (uint64_t)i);
        if (!obj) continue;
        uint64_t alt = LD64(obj + 0x20);
        if (!alt) continue;
        if (opt_ammo) {
            double mx = LDF64(alt + ALT_MAXAMMO);
            if (mx > 0 && LDF64(alt + ALT_AMMO) < mx) STF64(alt + ALT_AMMO, mx);
        }
        if (opt_god) {
            double h = LDF64(alt + ALT_HEALTH);
            int k;
            for (k = 0; k < hp_n && hp[k].obj != obj; k++) ;
            if (k == hp_n) {
                if (hp_n >= 32 || h <= 0) continue;
                hp[k].obj = obj; hp[k].max = h; hp_n++;
                static int logged;
                if (logged++ < 4) rt_log("invulnerable: jugador con vida %.0f", h);
            }
            if (h > hp[k].max) hp[k].max = h;
            else if (h < hp[k].max) STF64(alt + ALT_HEALTH, hp[k].max);
        }
    }
}

/* memoria en uso (para valorar el rebobinado): se apunta en cada cambio de pantalla */
static void log_memory(int fi) {
    struct mallinfo mi = mallinfo();
    rt_log("memoria: pantalla %d, %.1f MB en uso", fi, mi.uordblks / 1048576.0);
}

/* ---------------- envoltorio de Frame::update */
static uint64_t call_orig(Cpu *c, uint64_t self) {
    c->r[7] = self;
    c->r[4] -= 8; ST64(c->r[4], 0);   /* dirección de retorno falsa: el original hace ret */
    F_635490_orig(c);
    return c->r[0];
}

void WR_frame_update(Cpu *c) {
    uint64_t self = c->r[7];
    read_options();
    static int last_fi = -2;
    int fi = (int)LD32(self + 0x18);
    if (fi != last_fi) { last_fi = fi; log_memory(fi); }
    int n = speed_factor();
    uint64_t r = call_orig(c, self);
    apply_cheats(self);
    for (int k = 1; k < n && (r & 0xff); k++) {
        if ((int)LD32(self + 0x18) != fi) break;
        clear_once_inputs();
        r = call_orig(c, self);
        apply_cheats(self);
    }
    c->r[0] = r;
    c->r[4] += 8;                        /* ret del envoltorio */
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
    char path[1024];
    const char *dir = getenv("NAH_APPDIR");
    snprintf(path, sizeof path, "%s/logros.txt", dir && *dir ? dir : ".");
    if (already_unlocked(path, id)) return;
    FILE *f = fopen(path, "a");
    if (f) {
        char stamp[32];
        time_t t = time(NULL);
        strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M", localtime(&t));
        fprintf(f, "%s %s%s\n", id, stamp, (opt_god || opt_ammo) ? " trucos" : "");
        fclose(f);
    }
    rt_log("LOGRO desbloqueado: %s", id);
    notify_java(id);
}
