/* Punto de entrada Android (SDL_main) */
#include "shim.h"
#include "SDL.h"
#include <unistd.h>
#include <pthread.h>
#include <sys/resource.h>

static int g_argc; static char **g_argv;
static void *game_thread(void *p) {
    rt_run_main(g_argc, g_argv);
    return NULL;
}

int SDL_main(int argc, char **argv) {
    const char *dir = argc > 1 && argv[1] && argv[1][0] ? argv[1] : "/sdcard/NotAHero";
    if (chdir(dir) != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Not a Hero", "No puedo acceder a la carpeta del juego.", NULL);
        return 1;
    }
    rt_log_open("notahero_log.txt");
    rt_log("carpeta del juego: %s", dir);
    setenv("HOME", dir, 1);
    setenv("LIBGL_ES", "2", 1);
    setenv("LIBGL_GL", "21", 1);
    setenv("LIBGL_NOBANNER", "1", 1);
    setenv("LIBGL_NPOT", "2", 1);
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_THREAD_STACK_SIZE, "33554432");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    rt_init_image();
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
