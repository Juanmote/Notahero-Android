/* Entrada y vibración.
 *
 * Controles táctiles: el overlay de Java manda una máscara de botones SDL_GameController (nativeTouch).
 * El juego (Chowdren) solo lee un mando, el último que se conecta (selected_joy), y lo consulta cada
 * frame con SDL_GameControllerGetButton/GetAxis. Por eso:
 *   - al iniciar los mandos se conecta un mando virtual, para que el juego tenga mando aunque no haya ninguno;
 *   - GetButton/GetAxis devuelven la suma de TODOS los mandos abiertos más los táctiles, así da igual
 *     cuál haya elegido el juego (el virtual o el físico).
 *
 * Vibración: el juego usa SDL_Haptic sobre el mando, que en Android no existe para mandos.
 * Se simula un dispositivo háptico y SDL_HapticRumblePlay se pasa a Java (NotAHeroActivity.rumble). */
#include "shim.h"
#include "SDL.h"
#include <string.h>
#ifdef __ANDROID__
#include <jni.h>
#endif

#define A0 c->r[7]
#define A1 c->r[6]
#define RET(v) (c->r[0] = (uint64_t)(v))

static volatile int touch_mask;
static int virt_index = -1;
/* vibraciones extra: botón SDL de deslizar y de recargar (según Profile.ini), -1 = ninguna */
static volatile int vib_slide = -1, vib_reload = -1;
static void rumble(float strength, unsigned ms);
int nah_playing(void); /* zoom.c: 1 si se está jugando (no en menús, pausa ni carga) */
int nah_ff_enabled(void); /* gameplay.c: los gatillos son del avance rápido */
int nah_zoom_hides_axis(int a); /* zoom.c: stick derecho y gatillos son del zoom */
int nah_zoom_hides_button(int b);

int nah_action_button(int act); /* gameplay.c: botón SDL de cada acción según el juego */

/* Consolas de seis botones (Retroid Pocket Classic, Arc...): C y Z llegan desde Java como RB y LB del juego
 * (cz_mask, máscara de botones SDL) y los gatillos físicos L1/R1/L2/R2 quedan solo para el port (zoom, zoom de
 * visión y captura): el juego no los ve. Se activa al pulsar C o Z por primera vez (y se recuerda en la consola). */
static volatile int cz_mask, six_mode;

/* El remapeo de botones del juego no mira qué botón está pulsado sino el "último pulsado" del mando elegido
 * (selected_joy+0x28, botón SDL), que el juego apunta al recibir cada evento de botón. C y Z no generan eventos
 * (se mandan directamente al juego), así que al pulsarlos se apunta aquí (en el hilo del juego, una vez por
 * actualización, desde WR_frame_update). Sin esto el remapeo cogía el último botón real para los dos. */
#define G_SELECTED_JOY 0xdaf580ull
void nah_cz_frame(void) {
    static int last;
    int m = cz_mask;
    int rise = m & ~last;
    last = m;
    if (!rise) return;
    uint64_t j = LD64(G_SELECTED_JOY);
    if (!j) return;
    ST32(j + 0x28, (rise >> SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) & 1 ? SDL_CONTROLLER_BUTTON_RIGHTSHOULDER : SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
}

#ifdef __ANDROID__
JNIEXPORT void JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeTouch(JNIEnv *env, jclass cls, jint mask) {
    touch_mask = mask;
}
JNIEXPORT void JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeCZ(JNIEnv *env, jclass cls, jint mask) {
    cz_mask = mask;
}
JNIEXPORT void JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeSixButtons(JNIEnv *env, jclass cls, jint on) {
    if (on && !six_mode) rt_log("mando de seis botones: C y Z para el juego (RB y LB); L1, R1, L2 y R2 solo para zoom y captura");
    six_mode = on != 0;
}
JNIEXPORT void JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeVibe(JNIEnv *env, jclass cls, jint slide, jint reload) {
    vib_slide = slide;
    vib_reload = reload;
}
#endif

/* SDL_InitSubSystem: tras iniciar los mandos, conecta el virtual (una vez) */
void X_SDL_InitSubSystem(Cpu *c) {
    Uint32 flags = (Uint32)A0;
    int r = SDL_InitSubSystem(flags);
    if (r == 0 && (flags & SDL_INIT_JOYSTICK) && virt_index < 0) {
        SDL_VirtualJoystickDesc d;
        SDL_zero(d);
        d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
        d.naxes = SDL_CONTROLLER_AXIS_MAX;
        d.nbuttons = SDL_CONTROLLER_BUTTON_MAX;
        d.name = "Controles tactiles";
        virt_index = SDL_JoystickAttachVirtualEx(&d);
        rt_log("mando virtual (táctil): %s (índice %d)", virt_index >= 0 ? "conectado" : SDL_GetError(), virt_index);
        for (int i = 0; i < SDL_NumJoysticks(); i++)
            rt_log("  mando %d: %s%s", i, SDL_JoystickNameForIndex(i), SDL_IsGameController(i) ? "" : " (sin mapeo de mando)");
    }
    RET(r);
}

/* recorre los mandos que el juego tiene abiertos */
#define FOR_PADS(gc) \
    for (int _i = 0, _n = SDL_NumJoysticks(); _i < _n; _i++) \
        for (SDL_GameController *gc = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(_i)); gc; gc = NULL)

void X_SDL_GameControllerGetButton(Cpu *c) {
    int b = (int)A1;
    int v = 0;
    int shoulder = b == SDL_CONTROLLER_BUTTON_LEFTSHOULDER || b == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER;
    if (b >= 0 && b < 32 && ((touch_mask | cz_mask) >> b) & 1) v = 1;   /* táctiles y C/Z: siempre llegan */
    else if (six_mode && shoulder) v = 0;                                /* L1/R1 físicos: solo del port */
    else if (nah_zoom_hides_button(b)) v = 0;
    else {
        if (A0) v = SDL_GameControllerGetButton((SDL_GameController *)A0, (SDL_GameControllerButton)b);
        if (!v) FOR_PADS(gc) if (SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)b)) { v = 1; break; }
    }
    /* al empezar a pulsar deslizar: vibración larga; recargar: una breve. El botón de cada acción se lee del
     * juego en cada pulsación (sigue a los cambios en las opciones); si no se sabe, el del Profile.ini. */
    static unsigned char last[32];
    if (b >= 0 && b < 32) {
        if (v && !last[b] && (vib_slide >= 0 || vib_reload >= 0) && nah_playing()) {
            int s = nah_action_button(1), r = nah_action_button(2);
            if (s < 0) s = vib_slide;
            if (r < 0) r = vib_reload;
            if (b == s) rumble(0.55f, 420);
            else if (b == r) rumble(0.35f, 45);
        }
        last[b] = (unsigned char)v;
    }
    RET(v);
}

void X_SDL_GameControllerGetAxis(Cpu *c) {
    int a = (int)A1;
    /* con el avance rápido activado, RT es el botón de avance: el juego no ve los gatillos */
    if ((a == SDL_CONTROLLER_AXIS_TRIGGERLEFT || a == SDL_CONTROLLER_AXIS_TRIGGERRIGHT) && (nah_ff_enabled() || six_mode)) { RET(0); return; }
    if (nah_zoom_hides_axis(a)) { RET(0); return; }
    int best = A0 ? SDL_GameControllerGetAxis((SDL_GameController *)A0, (SDL_GameControllerAxis)a) : 0;
    FOR_PADS(gc) {
        int v = SDL_GameControllerGetAxis(gc, (SDL_GameControllerAxis)a);
        if ((v < 0 ? -v : v) > (best < 0 ? -best : best)) best = v;
    }
    int m = touch_mask;
    if (a == SDL_CONTROLLER_AXIS_LEFTX) {
        if (m & (1 << SDL_CONTROLLER_BUTTON_DPAD_LEFT)) best = -32768;
        if (m & (1 << SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) best = 32767;
    } else if (a == SDL_CONTROLLER_AXIS_LEFTY) {
        if (m & (1 << SDL_CONTROLLER_BUTTON_DPAD_UP)) best = -32768;
        if (m & (1 << SDL_CONTROLLER_BUTTON_DPAD_DOWN)) best = 32767;
    }
    RET((int64_t)(int16_t)best);
}

/* ================= vibración ================= */
static void rumble(float strength, unsigned ms) {
    static int logged;
    /* en los menús, la pausa y la carga no vibra (solo jugando) */
    if (strength > 0 && ms > 0 && !nah_playing()) return;
    if (logged < 3) { logged++; rt_log("vibración: fuerza %.2f, %u ms", strength, ms); }
#ifdef __ANDROID__
    static jclass cls; static jmethodID mid;
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    if (!env) return;
    if (!cls) {
        jobject act = (jobject)SDL_AndroidGetActivity();
        if (!act) return;
        jclass k = (*env)->GetObjectClass(env, act);
        cls = (jclass)(*env)->NewGlobalRef(env, k);
        mid = (*env)->GetStaticMethodID(env, cls, "rumble", "(FI)V");
        (*env)->DeleteLocalRef(env, k);
        (*env)->DeleteLocalRef(env, act);
        if (!mid) { (*env)->ExceptionClear(env); rt_log("vibración: no encuentro NotAHeroActivity.rumble"); return; }
    }
    if (!mid) return;
    if (ms == SDL_HAPTIC_INFINITY || ms > 1500) ms = 1500;
    (*env)->CallStaticVoidMethod(env, cls, mid, (jfloat)strength, (jint)ms);
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
#endif
}

/* el mando "tiene" vibración: el juego usa el camino simple (RumbleInit + RumblePlay) */
void X_SDL_JoystickIsHaptic(Cpu *c) { RET(1); }
void X_SDL_HapticOpenFromJoystick(Cpu *c) { RET(A0 ? A0 : 1); }
void X_SDL_HapticClose(Cpu *c) { RET(0); }
void X_SDL_HapticEffectSupported(Cpu *c) { RET(0); }
void X_SDL_HapticNewEffect(Cpu *c) { RET(-1); }
void X_SDL_HapticRunEffect(Cpu *c) { RET(-1); }
void X_SDL_HapticUpdateEffect(Cpu *c) { RET(-1); }
void X_SDL_HapticRumbleSupported(Cpu *c) { RET(1); }
void X_SDL_HapticRumbleInit(Cpu *c) { RET(0); }
void X_SDL_HapticRumblePlay(Cpu *c) { rumble(c->x[0].f32[0], (unsigned)A1); RET(0); }
