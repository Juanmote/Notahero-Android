/* Punto de entrada Android (SDL_main) */
#include "shim.h"
#include "SDL.h"
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/stat.h>

void rt_log_open(const char *path);
void rt_log(const char *fmt, ...);

/* ======== suspensión ========
 * Al suspender la consola (o salir a otra app) SDL para el hilo del juego, pero el sonido lo mezcla OpenAL en su
 * propio hilo y seguía sonando (y la consola no llegaba a dormir). NotAHeroActivity.onPause/onResume llaman aquí:
 * se pausa y se reanuda el dispositivo de OpenAL (extensión ALC_SOFT_pause_device de OpenAL Soft). */
#include <jni.h>
#include <dlfcn.h>
typedef void *(*alc_cur_t)(void);
typedef void *(*alc_dev_t)(void *);
typedef void (*alc_pause_t)(void *);
typedef void *(*alc_proc_t)(void *, const char *);
JNIEXPORT void JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeSuspend(JNIEnv *env, jclass cls, jint on) {
    static alc_cur_t cur; static alc_dev_t dev_of; static alc_pause_t pause, resume; static int loaded;
    static int paused;
    if (!loaded) {
        loaded = 1;
        void *h = dlopen("libopenal.so", RTLD_NOW);
        if (h) {
            cur = (alc_cur_t)dlsym(h, "alcGetCurrentContext");
            dev_of = (alc_dev_t)dlsym(h, "alcGetContextsDevice");
            pause = (alc_pause_t)dlsym(h, "alcDevicePauseSOFT");
            resume = (alc_pause_t)dlsym(h, "alcDeviceResumeSOFT");
            alc_proc_t gp = (alc_proc_t)dlsym(h, "alcGetProcAddress");
            if (gp && !pause) pause = (alc_pause_t)gp(NULL, "alcDevicePauseSOFT");
            if (gp && !resume) resume = (alc_pause_t)gp(NULL, "alcDeviceResumeSOFT");
        }
        if (!cur || !dev_of || !pause || !resume) rt_log("suspensión: sin pausa de OpenAL");
    }
    if (!cur || !dev_of || !pause || !resume) return;
    void *ctx = cur();
    void *dev = ctx ? dev_of(ctx) : NULL;
    if (!dev) return;
    if (on && !paused) { pause(dev); paused = 1; rt_log("suspensión: sonido en pausa"); }
    else if (!on && paused) { resume(dev); paused = 0; rt_log("suspensión: sonido reanudado"); }
}

static int g_argc; static char **g_argv;
static void *game_thread(void *p) {
    /* el hilo del juego hace todo (lógica y dibujo): prioridad alta para que el planificador no lo deje en
     * núcleos lentos ni lo retrase detrás de otros hilos (bajones momentáneos en consolas menos potentes) */
    int pr = setpriority(PRIO_PROCESS, 0, -10);
    rt_log("arrancando el juego (prioridad del hilo: %s)", pr == 0 ? "alta" : "normal");
    rt_run_main(g_argc, g_argv);
    return NULL;
}

int SDL_main(int argc, char **argv) {
    const char *dir = argc > 1 && argv[1] && argv[1][0] ? argv[1] : "/sdcard/NotAHero";
    const char *appdir = argc > 2 && argv[2] && argv[2][0] ? argv[2] : NULL;
    char path[1024];
    /* primero el log en Android/data (siempre se puede escribir), luego en la carpeta del juego */
    if (appdir) { mkdir(appdir, 0777); snprintf(path, sizeof path, "%s/notahero_log.txt", appdir); rt_log_open(path); }
    snprintf(path, sizeof path, "%s/notahero_log.txt", dir); rt_log_open(path);
    rt_log("Not a Hero recomp - inicio nativo");
    rt_log("carpeta del juego: %s", dir);
    if (appdir) rt_log("carpeta de la app: %s", appdir);
    if (chdir(dir) != 0) {
        rt_log("no puedo entrar en %s", dir);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Not a Hero", "No puedo acceder a la carpeta del juego.", NULL);
        return 1;
    }
    /* lo que el juego escribe por consola (cout/printf) también al log */
    snprintf(path, sizeof path, "%s/notahero_consola.txt", appdir ? appdir : dir);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) { dup2(fd, 1); dup2(fd, 2); close(fd); setvbuf(stdout, NULL, _IOLBF, 0); }
    setenv("HOME", dir, 1);
    setenv("LIBGL_ES", "2", 1);
    setenv("LIBGL_GL", "21", 1);
    setenv("LIBGL_NOBANNER", "1", 1);
    setenv("LIBGL_NPOT", "2", 1);
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "33554432");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    /* opciones del launcher */
    if (argc > 3 && argv[3][0]) setenv("NAH_LANG", argv[3], 1);
    if (argc > 4 && argv[4][0]) setenv("NAH_SCALE", argv[4], 1);
    if (argc > 5 && argv[5][0]) setenv("NAH_SMOOTH", argv[5], 1);
    if (argc > 6 && argv[6][0]) setenv("NAH_FILTER", argv[6], 1);
    if (argc > 7 && argv[7][0]) setenv("NAH_COLOR", argv[7], 1);
    if (argc > 8 && argv[8][0]) setenv("NAH_BRIGHT", argv[8], 1);
    if (argc > 9 && argv[9][0]) setenv("NAH_FF", argv[9], 1);
    if (argc > 10 && argv[10][0]) setenv("NAH_DIALOG", argv[10], 1);
    if (argc > 11 && argv[11][0]) setenv("NAH_GOD", argv[11], 1);
    if (argc > 12 && argv[12][0]) setenv("NAH_AMMO", argv[12], 1);
    if (argc > 13 && argv[13][0]) setenv("NAH_ZOOM", argv[13], 1);
    if (argc > 14 && argv[14][0]) setenv("NAH_HUD", argv[14], 1);
    if (argc > 15 && argv[15][0]) setenv("NAH_ZBTN", argv[15], 1);
    if (argc > 16 && argv[16][0]) setenv("NAH_SHOTBTN", argv[16], 1);
    if (argc > 17 && argv[17][0]) setenv("NAH_DIFF", argv[17], 1);
    if (argc > 18 && argv[18][0]) setenv("NAH_PROFILE", argv[18], 1);
    /* argv[19]: antigua opción de campaña mezclada (quitada en la v0.20) */
    if (argc > 20 && argv[20][0]) setenv("NAH_PACE", argv[20], 1);
    if (appdir) setenv("NAH_APPDIR", appdir, 1);
    rt_log("opciones: idioma=%s escalado=%s filtro=%s", getenv("NAH_LANG") ? getenv("NAH_LANG") : "-",
           getenv("NAH_SCALE") ? getenv("NAH_SCALE") : "-", getenv("NAH_SMOOTH") ? getenv("NAH_SMOOTH") : "-");
    rt_log("cargando el ejecutable original");
    rt_init_image();
    { extern void ov_apply_startup(void); ov_apply_startup(); }
    rt_log("ejecutable cargado");
    static char *args[] = { "NotAHero", NULL };
    g_argc = 1; g_argv = args;
    /* pila grande: las funciones recompiladas anidan como el original */
    pthread_attr_t at; pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256u << 20);
    pthread_t th;
    if (pthread_create(&th, &at, game_thread, NULL) != 0) { rt_log("no se pudo crear el hilo del juego"); return 1; }
    pthread_join(th, NULL);
    return 0;
}

/* trazas de Java (pantalla, botones, pausa) también en notahero_log.txt */
JNIEXPORT void JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeLog(JNIEnv *env, jclass cls, jstring s) {
    if (!s) return;
    const char *c = (*env)->GetStringUTFChars(env, s, NULL);
    if (!c) return;
    rt_log("java: %s", c);
    (*env)->ReleaseStringUTFChars(env, s, c);
}
