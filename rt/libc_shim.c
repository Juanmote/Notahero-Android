/* Implementaciones a mano de imports que no se pueden reenviar tal cual (glibc interno,
 * varargs, callbacks al código invitado, structs con distinto layout, Steam...) */
#define _GNU_SOURCE
#include "shim.h"
#include "../gen/decls.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <wchar.h>
#include <wctype.h>
#include <time.h>
#include <locale.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <pthread.h>
#include <unistd.h>
#include <errno.h>
#include "SDL.h"
#include <dlfcn.h>
void *rt_host_sym(const char *n);
#include "ctype_tables.h"

#define A0 c->r[7]
#define A1 c->r[6]
#define A2 c->r[2]
#define A3 c->r[1]
#define A4 c->r[8]
#define A5 c->r[9]
#define RET(v) (c->r[0] = (uint64_t)(v))
#define RETD(v) do { c->x[0].q[1] = 0; c->x[0].f64[0] = (v); } while (0)

uint64_t rt_fake_host_fn(gfn f);

/* ================= printf con argumentos del ABI x86_64 ================= */
typedef struct {
    uint64_t gpr[6]; int gi; int ng;      /* registros enteros disponibles */
    double fpr[8]; int fi; int nf;        /* xmm */
    uint64_t ov;                           /* área de desbordamiento (pila) */
    uint64_t va;                           /* si !=0: va_list x86 en memoria invitada */
} Args;
static uint64_t next_i(Args *a) {
    if (a->va) {
        uint32_t gp = LD32(a->va);
        if (gp < 48) { uint64_t v = LD64(LD64(a->va + 16) + gp); ST32(a->va, gp + 8); return v; }
        uint64_t p = LD64(a->va + 8); uint64_t v = LD64(p); ST64(a->va + 8, p + 8); return v;
    }
    if (a->gi < a->ng) return a->gpr[a->gi++];
    uint64_t v = LD64(a->ov); a->ov += 8; return v;
}
static double next_d(Args *a) {
    if (a->va) {
        uint32_t fp = LD32(a->va + 4);
        if (fp < 176) { double v = LDF64(LD64(a->va + 16) + fp); ST32(a->va + 4, fp + 16); return v; }
        uint64_t p = LD64(a->va + 8); double v = LDF64(p); ST64(a->va + 8, p + 8); return v;
    }
    if (a->fi < a->nf) return a->fpr[a->fi++];
    double v = LDF64(a->ov); a->ov += 8; return v;
}
static int gformat(char *out, size_t n, const char *fmt, Args *a) {
    size_t o = 0;
    char spec[64];
    char tmp[512];
    #define PUT(s, l) do { size_t L_ = (l); for (size_t q_ = 0; q_ < L_; q_++) { if (o + 1 < n) out[o] = (s)[q_]; o++; } } while (0)
    for (const char *p = fmt; *p; ) {
        if (*p != '%') { PUT(p, 1); p++; continue; }
        const char *st = p++;
        if (*p == '%') { PUT("%", 1); p++; continue; }
        while (strchr("-+ #0'", *p)) p++;
        int star_w = 0, star_p = 0, w = 0, pr = 0;
        if (*p == '*') { star_w = 1; w = (int)next_i(a); p++; } else while (*p >= '0' && *p <= '9') p++;
        if (*p == '.') { p++; if (*p == '*') { star_p = 1; pr = (int)next_i(a); p++; } else while (*p >= '0' && *p <= '9') p++; }
        int lng = 0; /* 0 int, 1 long/ll/z/j/t, 2 L */
        while (strchr("hlLqjzt", *p)) { if (*p == 'L') lng = 2; else if (*p != 'h') lng = 1; p++; }
        char conv = *p++;
        size_t sl = p - st; if (sl > 60) sl = 60;
        /* construir especificador sin modificadores de longitud */
        size_t k = 0;
        for (const char *q = st; q < p - 1 && k < 60; q++) if (!strchr("hlLqjzt", *q)) spec[k++] = *q;
        int t = 0;
        switch (conv) {
        case 'd': case 'i': spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0; {
            uint64_t v = next_i(a); long long x = lng ? (long long)v : (long long)(int)v;
            if (star_w && star_p) t = snprintf(tmp, sizeof tmp, spec, w, pr, x); else if (star_w) t = snprintf(tmp, sizeof tmp, spec, w, x); else if (star_p) t = snprintf(tmp, sizeof tmp, spec, pr, x); else t = snprintf(tmp, sizeof tmp, spec, x); } break;
        case 'u': case 'x': case 'X': case 'o': spec[k++] = 'l'; spec[k++] = 'l'; spec[k++] = conv; spec[k] = 0; {
            uint64_t v = next_i(a); unsigned long long x = lng ? v : (uint32_t)v;
            if (star_w && star_p) t = snprintf(tmp, sizeof tmp, spec, w, pr, x); else if (star_w) t = snprintf(tmp, sizeof tmp, spec, w, x); else if (star_p) t = snprintf(tmp, sizeof tmp, spec, pr, x); else t = snprintf(tmp, sizeof tmp, spec, x); } break;
        case 'c': spec[k++] = 'c'; spec[k] = 0; { int x = (int)next_i(a); t = star_w ? snprintf(tmp, sizeof tmp, spec, w, x) : snprintf(tmp, sizeof tmp, spec, x); } break;
        case 'p': { uint64_t v = next_i(a); t = snprintf(tmp, sizeof tmp, "0x%llx", (unsigned long long)v); } break;
        case 's': spec[k++] = 's'; spec[k] = 0; {
            const char *s = (const char *)(uintptr_t)next_i(a); if (!s) s = "(null)";
            char *big = NULL; size_t cap = strlen(s) + (size_t)(w > 0 ? w : 0) + 16;
            big = malloc(cap);
            if (star_w && star_p) t = snprintf(big, cap, spec, w, pr, s); else if (star_w) t = snprintf(big, cap, spec, w, s); else if (star_p) t = snprintf(big, cap, spec, pr, s); else t = snprintf(big, cap, spec, s);
            PUT(big, (size_t)t); free(big); t = -1; } break;
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': spec[k++] = conv; spec[k] = 0; {
            double x;
            if (lng == 2) { /* long double: 16 bytes en pila (80 bits) */
                if (a->va) { uint64_t pp = LD64(a->va + 8); pp = (pp + 15) & ~15ull; x = rt_ld80(pp); ST64(a->va + 8, pp + 16); }
                else { a->ov = (a->ov + 15) & ~15ull; x = rt_ld80(a->ov); a->ov += 16; }
            } else x = next_d(a);
            if (star_w && star_p) t = snprintf(tmp, sizeof tmp, spec, w, pr, x); else if (star_w) t = snprintf(tmp, sizeof tmp, spec, w, x); else if (star_p) t = snprintf(tmp, sizeof tmp, spec, pr, x); else t = snprintf(tmp, sizeof tmp, spec, x); } break;
        case 'n': { uint64_t pp = next_i(a); ST32(pp, (uint32_t)o); t = 0; } break;
        default: PUT(st, (size_t)(p - st)); t = -1;
        }
        if (t > 0) PUT(tmp, (size_t)(t < (int)sizeof tmp ? t : (int)sizeof tmp - 1));
    }
    if (n) out[o < n ? o : n - 1] = 0;
    return (int)o;
}
static void args_from_regs(Cpu *c, Args *a, int first) {
    memset(a, 0, sizeof *a);
    a->gpr[0] = A0; a->gpr[1] = A1; a->gpr[2] = A2; a->gpr[3] = A3; a->gpr[4] = A4; a->gpr[5] = A5;
    a->gi = first; a->ng = 6;
    for (int i = 0; i < 8; i++) a->fpr[i] = c->x[i].f64[0];
    a->nf = 8;
    a->ov = c->r[4] + 8;
}
void X___printf_chk(Cpu *c) {
    Args a; args_from_regs(c, &a, 2);
    char buf[4096]; int n = gformat(buf, sizeof buf, (const char *)A1, &a);
    fputs(buf, stdout); RET(n);
}
void X___sprintf_chk(Cpu *c) {
    Args a; args_from_regs(c, &a, 4);
    RET(gformat((char *)A0, (size_t)-1 >> 1, (const char *)A3, &a));
}
void X_vsnprintf(Cpu *c) {
    Args a; memset(&a, 0, sizeof a); a.va = A3;
    RET(gformat((char *)A0, (size_t)A1, (const char *)A2, &a));
}

/* ================= arranque / salida ================= */
static uint64_t atexit_fn[64], atexit_arg[64]; static int atexit_n;
void X___cxa_atexit(Cpu *c) { if (atexit_n < 64) { atexit_fn[atexit_n] = A0; atexit_arg[atexit_n++] = A1; } RET(0); }
static void run_atexit(void) {
    Cpu *c = rt_cur;
    while (atexit_n > 0) { atexit_n--; rt_callback(c, atexit_fn[atexit_n], 1, atexit_arg[atexit_n], 0, 0, 0); }
}
void X_exit(Cpu *c) { run_atexit(); fflush(stdout); exit((int)A0); }
void X_abort(Cpu *c) { rt_log("abort() llamado desde el juego"); abort(); }
void X___stack_chk_fail(Cpu *c) { rt_log("__stack_chk_fail"); abort(); }
void X___libc_start_main(Cpu *c) {
    uint64_t mainf = A0, argc = A1, argv = A2, init = A3;
    uint64_t envp = argv + 8 * (argc + 1);
    if (init) rt_callback(c, init, 3, argc, argv, envp, 0);
    uint64_t r = rt_callback(c, mainf, 3, argc, argv, envp, 0);
    run_atexit(); fflush(stdout);
    exit((int)r);
}

/* ================= locale glibc (lo que libstdc++ estático lee por dentro) ================= */
typedef struct {
    void *locales[13];
    const uint16_t *ctype_b; const int32_t *ctype_tolower; const int32_t *ctype_toupper;
    const char *names[13];
} glibc_locale;
static glibc_locale c_loc;
static const int32_t *p_tolower = ct_lo + 128;
static __thread uint64_t cur_loc;
static void init_loc(void) {
    if (c_loc.ctype_b) return;
    c_loc.ctype_b = ct_b + 128; c_loc.ctype_tolower = ct_lo + 128; c_loc.ctype_toupper = ct_up + 128;
    for (int i = 0; i < 13; i++) c_loc.names[i] = "C";
}
void X___newlocale(Cpu *c) { init_loc(); glibc_locale *l = malloc(sizeof *l); *l = c_loc; RET(l); }
void X___duplocale(Cpu *c) { init_loc(); glibc_locale *l = malloc(sizeof *l); *l = c_loc; RET(l); }
void X___freelocale(Cpu *c) { RET(0); }
void X___uselocale(Cpu *c) { uint64_t old = cur_loc ? cur_loc : (uint64_t)-1; if (A0) cur_loc = A0; RET(old); }
void X___ctype_tolower_loc(Cpu *c) { RET(&p_tolower); }
void X___ctype_get_mb_cur_max(Cpu *c) { RET(1); }
void X___nl_langinfo_l(Cpu *c) {
    uint32_t item = (uint32_t)A0;
    if (item == 0x10000) RET(".");          /* RADIXCHAR */
    else if (item == 0x10001) RET("");      /* THOUSEP */
    else if (item == 0xe) RET("ANSI_X3.4-1968"); /* CODESET */
    else RET("");
}
void X___strcoll_l(Cpu *c) { RET(strcmp((const char *)A0, (const char *)A1)); }
void X___strxfrm_l(Cpu *c) { RET(strxfrm((char *)A0, (const char *)A1, (size_t)A2)); }
void X___strftime_l(Cpu *c) { RET(strftime((char *)A0, (size_t)A1, (const char *)A2, (const struct tm *)A3)); }
void X___strtod_l(Cpu *c) { RETD(strtod((const char *)A0, (char **)A1)); }
void X___strtof_l(Cpu *c) { float f = strtof((const char *)A0, (char **)A1); c->x[0].q[0] = 0; c->x[0].q[1] = 0; c->x[0].f32[0] = f; }
void X_strtold_l(Cpu *c) { double v = strtod((const char *)A0, (char **)A1); c->top = (c->top - 1) & 7; c->st[c->top] = v; }
void X___towlower_l(Cpu *c) { RET(towlower((wint_t)A0)); }
void X___towupper_l(Cpu *c) { RET(towupper((wint_t)A0)); }
void X___wctype_l(Cpu *c) { RET(wctype((const char *)A0)); }
void X___iswctype_l(Cpu *c) { RET(iswctype((wint_t)A0, (wctype_t)A1)); }
void X___wcscoll_l(Cpu *c) { RET(wcscmp((const wchar_t *)A0, (const wchar_t *)A1)); }
void X___wcsxfrm_l(Cpu *c) { RET(wcsxfrm((wchar_t *)A0, (const wchar_t *)A1, (size_t)A2)); }
void X___wcsftime_l(Cpu *c) { RET(wcsftime((wchar_t *)A0, (size_t)A1, (const wchar_t *)A2, (const struct tm *)A3)); }
void X_bindtextdomain(Cpu *c) { RET(A1); }
void X_textdomain(Cpu *c) { RET(A0); }
void X_gettext(Cpu *c) { RET(A0); }

/* ================= stat con layout x86_64 ================= */
static void put_stat(uint64_t b, struct stat *s) {
    memset((void *)b, 0, 144);
    ST64(b + 0, s->st_dev); ST64(b + 8, s->st_ino); ST64(b + 16, s->st_nlink);
    ST32(b + 24, s->st_mode); ST32(b + 28, s->st_uid); ST32(b + 32, s->st_gid);
    ST64(b + 40, s->st_rdev); ST64(b + 48, s->st_size); ST64(b + 56, s->st_blksize); ST64(b + 64, s->st_blocks);
    ST64(b + 72, s->st_atim.tv_sec); ST64(b + 80, s->st_atim.tv_nsec);
    ST64(b + 88, s->st_mtim.tv_sec); ST64(b + 96, s->st_mtim.tv_nsec);
    ST64(b + 104, s->st_ctim.tv_sec); ST64(b + 112, s->st_ctim.tv_nsec);
}
/* ================= perfiles =================
 * El juego guarda la partida en .\Bin\Profile.INI. Con el perfil "desbloqueado" (NAH_PROFILE) todo lo que
 * abre, comprueba o borra ese archivo va a Bin/Desbloqueado/Profile.INI (la partida principal no se toca).
 * fopen y remove se resuelven a estas funciones en rt_host_sym (rt.c); stat, aquí abajo. */
int nah_profile_unlocked(void) {
    static int v = -1;
    if (v < 0) { const char *e = getenv("NAH_PROFILE"); v = e && !strcmp(e, "desbloqueado"); }
    return v;
}
const char *nah_profile_path(const char *path, char *buf, size_t n) {
    if (!path || !nah_profile_unlocked()) return path;
    const char *b = path + strlen(path);
    while (b > path && b[-1] != '/' && b[-1] != '\\') b--;
    if (strcasecmp(b, "Profile.INI")) return path;
    int dl = (int)(b - path);
    snprintf(buf, n, "%.*sDesbloqueado/Profile.INI", dl, path);
    for (char *q = buf; *q; q++) if (*q == '\\') *q = '/';
    static int logged;
    if (!logged) { logged = 1; rt_log("perfil desbloqueado: %s -> %s", path, buf); }
    return buf;
}
/* ---- estadísticas de lectura de archivos (para ver qué cuesta en las cargas de nivel; gameplay.c las apunta)
 * y búfer de lectura grande: el de bionic es de unos pocos KB, y en /storage/emulated/0 cada relleno del búfer es
 * una llamada al sistema que pasa por la capa de almacenamiento de Android (lenta en consolas menos potentes). */
#define READ_BUF (64 * 1024)
static inline uint64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + t.tv_nsec / 1000; }
volatile uint64_t nah_io_open_n, nah_io_open_fail, nah_io_open_us, nah_io_read_bytes, nah_io_read_us, nah_io_read_n;
FILE *nah_fopen(const char *path, const char *mode) {
    char buf[1024];
    const char *p = nah_profile_path(path, buf, sizeof buf);
    if (p != path && mode && (mode[0] == 'w' || mode[0] == 'a')) {
        char dir[1024];
        snprintf(dir, sizeof dir, "%s", p);
        char *sl = strrchr(dir, '/');
        if (sl) { *sl = 0; mkdir(dir, 0777); }
    }
    uint64_t t0 = now_us();
    FILE *f = fopen(p, mode);
    nah_io_open_us += now_us() - t0;
    nah_io_open_n++;
    if (!f) nah_io_open_fail++;
    else if (mode && mode[0] == 'r' && !strchr(mode, '+')) setvbuf(f, NULL, _IOFBF, READ_BUF);
    return f;
}
size_t nah_fread(void *ptr, size_t sz, size_t n, FILE *f) {
    uint64_t t0 = now_us();
    size_t r = fread(ptr, sz, n, f);
    nah_io_read_us += now_us() - t0;
    nah_io_read_bytes += (uint64_t)r * sz;
    nah_io_read_n++;
    return r;
}
int nah_remove(const char *path) {
    char buf[1024];
    return remove(nah_profile_path(path, buf, sizeof buf));
}
void X___xstat(Cpu *c) {
    char buf[1024];
    struct stat s;
    int r = stat(nah_profile_path((const char *)A1, buf, sizeof buf), &s);
    if (!r) put_stat(A2, &s);
    RET((int64_t)r);
}
void X___fxstat64(Cpu *c) { struct stat s; int r = fstat((int)A1, &s); if (!r) put_stat(A2, &s); RET((int64_t)r); }

/* ================= hilos / sincronización ================= */
void X___pthread_key_create(Cpu *c) { RET(pthread_key_create((pthread_key_t *)A0, NULL)); }
static pthread_mutex_t once_mtx = PTHREAD_MUTEX_INITIALIZER;
void X_pthread_once(Cpu *c) {
    uint64_t ctl = A0, fn = A1;
    if (LD32(ctl) == 2) { RET(0); return; }
    pthread_mutex_lock(&once_mtx);
    if (LD32(ctl) == 0) { ST32(ctl, 1); pthread_mutex_unlock(&once_mtx); rt_callback(c, fn, 0, 0, 0, 0, 0); ST32(ctl, 2); }
    else pthread_mutex_unlock(&once_mtx);
    RET(0);
}
void X_syscall(Cpu *c) {
    if (A0 == 202) RET(syscall(SYS_futex, A1, A2, A3, A4, A5)); /* futex */
    else if (A0 == 186) RET(syscall(SYS_gettid));
    else { rt_log("syscall x86 %lu no soportada", (unsigned long)A0); RET(-1); }
}
void X_dl_iterate_phdr(Cpu *c) { RET(0); }
void X___tls_get_addr(Cpu *c) { RET(c->fsbase - 0x100 + LD64(A0 + 8)); }

typedef struct { uint64_t fn, data; } thr_start;
static int thread_tramp(void *p) {
    thr_start ts = *(thr_start *)p; free(p);
    Cpu *c = rt_new_cpu(); rt_cur = c;
    return (int)rt_callback(c, ts.fn, 1, ts.data, 0, 0, 0);
}
void X_SDL_CreateThread(Cpu *c) {
    thr_start *ts = malloc(sizeof *ts); ts->fn = A0; ts->data = A2;
    RET(SDL_CreateThread(thread_tramp, (const char *)A1, ts));
}

static __thread uint64_t qs_fn;
static int qs_cmp(const void *a, const void *b) { return (int)rt_callback(rt_cur, qs_fn, 2, (uint64_t)a, (uint64_t)b, 0, 0); }
void X_qsort(Cpu *c) { uint64_t old = qs_fn; qs_fn = A3; qsort((void *)A0, (size_t)A1, (size_t)A2, qs_cmp); qs_fn = old; RET(0); }

/* ================= varios ================= */
void X_getpwuid(Cpu *c) {
    static struct { const char *name, *passwd; uint32_t uid, gid; const char *gecos, *dir, *shell; } pw;
    pw.name = "player"; pw.passwd = ""; pw.gecos = ""; pw.shell = "/bin/sh";
    pw.dir = getenv("HOME") ? getenv("HOME") : ".";
    RET(&pw);
}
void X_popen(Cpu *c) { rt_log("popen(%s) ignorado", (const char *)A0); RET(0); }
void X_pclose(Cpu *c) { RET(-1); }
void X_system(Cpu *c) { rt_log("system(%s) ignorado", (const char *)A0); RET(-1); }

void X_SDL_JoystickGetGUID(Cpu *c) {
    SDL_JoystickGUID g = SDL_JoystickGetGUID((SDL_Joystick *)A0);
    memcpy(&c->r[0], g.data, 8); memcpy(&c->r[2], g.data + 8, 8);
}

/* ================= Steam: no disponible ================= */
void X_SteamAPI_Init(Cpu *c) { RET(0); }
void X_SteamAPI_Shutdown(Cpu *c) { RET(0); }
void X_SteamAPI_RunCallbacks(Cpu *c) { RET(0); }
void X_SteamAPI_RegisterCallback(Cpu *c) { RET(0); }
void X_SteamAPI_UnregisterCallback(Cpu *c) { RET(0); }
void X_SteamAPI_RegisterCallResult(Cpu *c) { RET(0); }
void X_SteamAPI_UnregisterCallResult(Cpu *c) { RET(0); }
void X_SteamApps(Cpu *c) { RET(0); }
void X_SteamFriends(Cpu *c) { RET(0); }
void X_SteamRemoteStorage(Cpu *c) { RET(0); }
void X_SteamUGC(Cpu *c) { RET(0); }
void X_SteamUser(Cpu *c) { RET(0); }
void X_SteamUserStats(Cpu *c) { RET(0); }
void X_SteamUtils(Cpu *c) { RET(0); }

/* ================= GL/AL pedidos por nombre ================= */
#define GLI(name) static void *h_##name; static void G_##name(Cpu *c) { c->r[0] = ((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))h_##name)(A0, A1, A2, A3, A4, A5); c->r[4] += 8; }
#define GLF1(name) static void *h_##name; static void G_##name(Cpu *c) { ((void (*)(uint64_t, float))h_##name)(A0, c->x[0].f32[0]); c->r[4] += 8; }
#define GLF2(name) static void *h_##name; static void G_##name(Cpu *c) { ((void (*)(uint64_t, float, float))h_##name)(A0, c->x[0].f32[0], c->x[1].f32[0]); c->r[4] += 8; }
#define GLF4(name) static void *h_##name; static void G_##name(Cpu *c) { ((void (*)(uint64_t, float, float, float, float))h_##name)(A0, c->x[0].f32[0], c->x[1].f32[0], c->x[2].f32[0], c->x[3].f32[0]); c->r[4] += 8; }
#define GL_LIST \
  X(GLI, glActiveTextureARB) X(GLI, glAttachObjectARB) X(GLI, glBindFramebufferEXT) X(GLI, glBlendEquationEXT) \
  X(GLI, glBlendEquationSeparateEXT) X(GLI, glBlendFuncSeparateEXT) X(GLI, glClientActiveTextureARB) X(GLI, glCompileShaderARB) \
  X(GLI, glCreateProgramObjectARB) X(GLI, glCreateShaderObjectARB) X(GLI, glDeleteFramebuffersEXT) X(GLI, glDetachObjectARB) \
  X(GLI, glFramebufferTexture2DEXT) X(GLI, glGenFramebuffersEXT) X(GLI, glGetInfoLogARB) X(GLI, glGetObjectParameterivARB) \
  X(GLI, glGetUniformLocationARB) X(GLI, glLinkProgramARB) X(GLI, glShaderSourceARB) X(GLI, glUniform1iARB) \
  X(GLI, glUseProgramObjectARB) X(GLF1, glUniform1fARB) X(GLF2, glUniform2fARB) X(GLF4, glUniform4fARB) \
  X(GLI, glCheckFramebufferStatusEXT) X(GLI, glDeleteObjectARB)
#define X(k, n) k(n)
GL_LIST
#undef X
void X_SDL_GL_GetProcAddress(Cpu *c) {
    const char *n = (const char *)A0;
#ifdef __ANDROID__
    static void *(*gpa)(const char *);
    if (!gpa) gpa = (void *(*)(const char *))rt_host_sym("gl4es_GetProcAddress");
#define GPA(n) (gpa ? gpa(n) : SDL_GL_GetProcAddress(n))
#else
#define GPA(n) SDL_GL_GetProcAddress(n)
#endif
#define X(k, nm) if (!strcmp(n, #nm)) { h_##nm = GPA(n); if (!h_##nm) { rt_log("GL: falta %s", n); RET(0); return; } RET(rt_fake_host_fn(G_##nm)); return; }
    GL_LIST
#undef X
    rt_log("GL: función no prevista %s", n);
    RET(0);
}
void X_alGetProcAddress(Cpu *c) { rt_log("AL: %s no disponible", (const char *)A0); RET(0); }

/* glGetString: el juego exige estas extensiones; gl4es las implementa sobre GLES2 aunque no siempre las anuncie */
void X_glGetString(Cpu *c) {
    static const unsigned char *(*gs)(unsigned);
    static char ext[16384]; static int done;
    if (!gs) gs = (const unsigned char *(*)(unsigned))rt_host_sym("glGetString");
    unsigned name = (unsigned)A0;
    const char *r = (const char *)gs(name);
    if (name == 0x1F03) {
        if (!done) {
            static const char *need[] = { "GL_EXT_framebuffer_object", "GL_ARB_framebuffer_object", "GL_ARB_shader_objects",
                "GL_ARB_vertex_shader", "GL_ARB_fragment_shader", "GL_ARB_texture_non_power_of_two", 0 };
            snprintf(ext, sizeof ext - 512, "%s", r ? r : "");
            for (int i = 0; need[i]; i++) if (!strstr(ext, need[i])) { strcat(ext, " "); strcat(ext, need[i]); rt_log("extension anadida: %s", need[i]); }
            strcat(ext, " ");
            done = 1;
        }
        r = ext;
    } else if (r && (name == 0x1F00 || name == 0x1F01 || name == 0x1F02)) rt_log("GL %x: %s", name, r);
    RET(r);
}

/* el juego pide un contexto OpenGL de escritorio; en Android lo da gl4es sobre GLES2 */
void X_SDL_GL_SetAttribute(Cpu *c) {
#ifdef __ANDROID__
    int a = (int)A0;
    rt_log("SDL_GL_SetAttribute(%d, %d)", a, (int)A1);
    /* perfil/versión de escritorio, multimuestreo, acumulación, etc.: GLES no los tiene y harían fallar la ventana */
    if (a == SDL_GL_CONTEXT_PROFILE_MASK || a == SDL_GL_CONTEXT_MAJOR_VERSION || a == SDL_GL_CONTEXT_MINOR_VERSION || a == SDL_GL_CONTEXT_FLAGS
        || a == SDL_GL_MULTISAMPLEBUFFERS || a == SDL_GL_MULTISAMPLESAMPLES || a == SDL_GL_ACCUM_RED_SIZE || a == SDL_GL_ACCUM_GREEN_SIZE
        || a == SDL_GL_ACCUM_BLUE_SIZE || a == SDL_GL_ACCUM_ALPHA_SIZE || a == SDL_GL_STEREO || a == SDL_GL_ACCELERATED_VISUAL
        || a == SDL_GL_FRAMEBUFFER_SRGB_CAPABLE || a == SDL_GL_BUFFER_SIZE || a == SDL_GL_SHARE_WITH_CURRENT_CONTEXT) { RET(0); return; }
    if (a == SDL_GL_DEPTH_SIZE && (int)A1 > 24) { RET(SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24)); return; }
#endif
    RET(SDL_GL_SetAttribute((SDL_GLattr)A0, (int)A1));
}

/* El juego comprueba extensiones de OpenGL de escritorio con SDL. SDL mira el GLES real del
 * dispositivo (que no las anuncia con esos nombres) y el juego sale con "OpenGL error".
 * gl4es las implementa, así que se responde con la lista de gl4es y, si falta alguna, se da por buena. */
void X_SDL_GL_ExtensionSupported(Cpu *c) {
    const char *e = (const char *)A0;
    static const unsigned char *(*gs)(unsigned);
    if (!gs) gs = (const unsigned char *(*)(unsigned))rt_host_sym("glGetString");
    const char *l = gs ? (const char *)gs(0x1F03) : NULL;
    int ok = l && e && strstr(l, e);
    rt_log("extensión pedida: %s -> %s", e ? e : "(null)", ok ? "sí (gl4es)" : "forzada a sí");
    RET(1);
}
void X_SDL_ShowSimpleMessageBox(Cpu *c) {
    rt_log("MENSAJE DEL JUEGO [%s]: %s", A1 ? (const char *)A1 : "", A2 ? (const char *)A2 : "");
    RET(SDL_ShowSimpleMessageBox((Uint32)A0, (const char *)A1, (const char *)A2, (SDL_Window *)A3));
}
void X_SDL_CreateWindow(Cpu *c) {
    Uint32 fl = (Uint32)A5;
#ifdef __ANDROID__
    { extern void ov_after_window(void); fl |= SDL_WINDOW_FULLSCREEN_DESKTOP; ov_after_window(); }
#endif
    rt_log("SDL_CreateWindow(\"%s\", %d x %d, flags %x)", A0 ? (const char *)A0 : "", (int)A3, (int)A4, (unsigned)fl);
    SDL_Window *w = SDL_CreateWindow((const char *)A0, (int)A1, (int)A2, (int)A3, (int)A4, fl);
    if (!w) rt_log("SDL_CreateWindow falló: %s", SDL_GetError());
    RET(w);
}
void X_SDL_GL_CreateContext(Cpu *c) {
    SDL_GLContext g = SDL_GL_CreateContext((SDL_Window *)A0);
    if (!g) rt_log("SDL_GL_CreateContext falló: %s", SDL_GetError());
    else rt_log("contexto GL creado");
    RET(g);
}
