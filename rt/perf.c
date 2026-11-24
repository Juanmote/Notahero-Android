/* Rendimiento: zlib nativo para las imágenes y un perfilador por muestreo.
 *
 * 1) Las imágenes de Assets.dat van comprimidas con zlib y el juego las descomprime con stb_image
 *    (stbi_zlib_decode_buffer), que aquí es código x86 traducido: lento. Se sustituye por el zlib nativo del
 *    sistema; si por lo que sea falla, se usa el original (mismo resultado que antes).
 *    Image::upload_texture se envuelve solo para medir lo que tarda (subida de texturas a la GPU con gl4es).
 *
 * 2) Perfilador: un temporizador manda una señal al hilo del juego cada milisegundo y se apunta en qué función
 *    estaba (y desde qué función se llamó). Al terminar una carga de nivel, o al dejar de jugar, se escriben en el
 *    registro las funciones donde más tiempo se fue. En partida solo se guardan las muestras de los fotogramas
 *    lentos (más de 20 ms), que son los bajones. Los nombres F_<dirección> son funciones del ejecutable original
 *    (se buscan con nm en game/bin64/Chowdren). */
#include "shim.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>

void F_611df0_orig(Cpu *c);
void F_612720_orig(Cpu *c);

static uint64_t us_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000u + t.tv_nsec / 1000; }

volatile uint64_t nah_zlib_us, nah_zlib_n, nah_zlib_out, nah_upload_us, nah_upload_n;

/* ---------------- stbi_zlib_decode_buffer(char *out, int olen, const char *in, int ilen) -> bytes o -1 */
void WR_zlib_decode(Cpu *c) {
    unsigned char *out = (unsigned char *)(uintptr_t)c->r[7];
    int olen = (int)c->r[6];
    const unsigned char *in = (const unsigned char *)(uintptr_t)c->r[2];
    int ilen = (int)c->r[1];
    uint64_t t0 = us_now();
    long res = -1;
    if (out && in && olen > 0 && ilen > 0) {
        z_stream z;
        memset(&z, 0, sizeof z);
        z.next_in = (Bytef *)in; z.avail_in = (uInt)ilen;
        z.next_out = out; z.avail_out = (uInt)olen;
        if (inflateInit(&z) == Z_OK) {
            int r = inflate(&z, Z_FINISH);
            if (r == Z_STREAM_END) res = (long)z.total_out;
            inflateEnd(&z);
        }
    }
    if (res < 0) {
        static int logged;
        if (logged++ < 3) rt_log("zlib nativo: no vale para este bloque (%d -> %d bytes), se usa el del juego", ilen, olen);
        c->r[4] -= 8; ST64(c->r[4], 0);
        F_611df0_orig(c);
        res = (long)(int)c->r[0];
    } else {
        static int logged;
        if (!logged++) rt_log("zlib nativo: activo");
    }
    nah_zlib_us += us_now() - t0;
    nah_zlib_n++;
    if (res > 0) nah_zlib_out += (uint64_t)res;
    c->r[0] = (uint64_t)(int64_t)(int)res;
    c->r[4] += 8;
}

/* ---------------- Image::upload_texture: solo se mide */
void WR_upload_texture(Cpu *c) {
    uint64_t t0 = us_now();
    c->r[4] -= 8; ST64(c->r[4], 0);
    F_612720_orig(c);
    nah_upload_us += us_now() - t0;
    nah_upload_n++;
    c->r[4] += 8;
}

/* ---------------- subida de texturas diferida
 * Al cargar un nivel el juego sube a la GPU todas las imágenes de la pantalla (unas 16 000, 150 MB): en las
 * consolas con gl4es eso eran 7,5 s de los 8 de la carga, casi todo dentro del driver (una reserva de memoria de
 * GPU por textura). Muchas de esas imágenes no se llegan a dibujar en el nivel.
 * Ahora Image::upload_texture (la parte que sube, 0x607c90, envuelta) hace lo mismo que el original salvo el
 * glTexImage2D: crea la máscara de colisiones (+0x20, un bit por píxel con alfa), pide un nombre de textura
 * (+0x10) y se queda con los píxeles (+0x18). La subida de verdad se hace la primera vez que el juego enlaza
 * esa textura para dibujarla (glBindTexture, interceptada). Si el juego la borra antes (glDeleteTextures,
 * interceptada) se olvida. Así la carga solo descomprime y la subida se reparte por los primeros fotogramas. */
typedef unsigned GLuint_;
static void (*h_bind)(unsigned, GLuint_);
static void (*h_del)(int, const GLuint_ *);
static void (*h_gen)(int, GLuint_ *);
static void (*h_teximage)(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
static void (*h_texparam)(unsigned, unsigned, int);
static int lazy_state = -1;   /* -1 sin mirar, 0 no, 1 sí */
#define PEND_MAX (1 << 20)
static uint64_t *pend;        /* textura -> Image* pendiente de subir */
static uint64_t lazy_made, lazy_up;
void *rt_host_sym(const char *n);
void F_607c90_orig(Cpu *c);

static void gl_syms(void) {
    if (h_bind) return;
    *(void **)&h_bind = rt_host_sym("glBindTexture");
    *(void **)&h_del = rt_host_sym("glDeleteTextures");
    *(void **)&h_gen = rt_host_sym("glGenTextures");
    *(void **)&h_teximage = rt_host_sym("glTexImage2D");
    *(void **)&h_texparam = rt_host_sym("glTexParameteri");
}
static int lazy_on(void) {
    if (lazy_state >= 0) return lazy_state;
    gl_syms();
    const char *e = getenv("NAH_LAZYTEX");
    /* desactivada de serie desde la v0.21: con ella algunas puertas e interruptores de los niveles dejaban de
     * funcionar (v0.20). Queda para pruebas con NAH_LAZYTEX=1. */
    lazy_state = e && !strcmp(e, "1") && h_bind && h_del && h_gen && h_teximage && h_texparam;
    if (lazy_state && !(pend = calloc(PEND_MAX, sizeof *pend))) lazy_state = 0;
    rt_log("texturas: %s", lazy_state ? "se suben al dibujarlas por primera vez" : "se suben al cargar (como el original)");
    return lazy_state;
}

/* ---------------- caché de texturas entre cargas (v0.22)
 * Al cambiar de pantalla el juego destruye sus imágenes (glDeleteTextures) y al cargar la siguiente vuelve a
 * descomprimirlas y a subirlas a la GPU, aunque sean las mismas (personajes, interfaz, decorados del barrio).
 * Ahora, cuando el juego borra la textura de una imagen de Assets.dat, no se borra: se guarda por su número de
 * imagen. Si luego se vuelve a subir esa misma imagen (mismo número y tamaño), se reutiliza la textura y se hace
 * todo lo demás igual que el original (máscara de colisiones, nombre, parámetros, liberar los píxeles); solo se
 * ahorra el glTexImage2D. Hasta NAH_TEXCACHE_MB megas (320 de serie); al pasarse, se borra de verdad. */
#define TEXMAP_MAX (1 << 20)
#define IDS_MAX 32768
static uint32_t *tex_img;      /* textura -> (número de imagen + 1) si es de una imagen de archivo */
static uint32_t *tex_bytes;    /* textura -> bytes en la GPU */
static GLuint_ *cache_by_id;   /* número de imagen -> textura guardada (0 = ninguna) */
static int cache_state = -1;
static uint64_t cache_bytes, cache_cap, cache_hits, cache_miss, cache_kept, cache_real_del, cache_evicted;
/* orden de llegada a la caché: cuando se llena se descarta lo más antiguo (se queda lo del último nivel) */
#define FIFO_N (1 << 16)
static uint16_t fifo_id[FIFO_N];
static GLuint_ fifo_tex[FIFO_N];
static unsigned fifo_head, fifo_tail;

static void cache_evict_until(uint64_t need) {
    while (cache_bytes + need > cache_cap && fifo_head != fifo_tail) {
        unsigned k = fifo_head++ & (FIFO_N - 1);
        unsigned id = fifo_id[k];
        GLuint_ t = fifo_tex[k];
        if (cache_by_id[id] == t && t) {
            cache_by_id[id] = 0;
            cache_bytes -= tex_bytes[t];
            h_del(1, &t);
            cache_evicted++;
        }
    }
}

static int cache_on(void) {
    if (cache_state >= 0) return cache_state;
    gl_syms();
    const char *e = getenv("NAH_TEXCACHE_MB");
    long mb = e ? atol(e) : 320;
    cache_cap = (uint64_t)(mb > 0 ? mb : 0) << 20;
    cache_state = cache_cap && h_bind && h_del && h_gen && h_texparam;
    if (cache_state) {
        tex_img = calloc(TEXMAP_MAX, sizeof *tex_img);
        tex_bytes = calloc(TEXMAP_MAX, sizeof *tex_bytes);
        cache_by_id = calloc(IDS_MAX, sizeof *cache_by_id);
        if (!tex_img || !tex_bytes || !cache_by_id) cache_state = 0;
    }
    rt_log("texturas: caché entre cargas %s (%ld MB)", cache_state ? "activa" : "desactivada", mb);
    return cache_state;
}

void nah_texcache_report(void) {
    if (cache_state <= 0) return;
    rt_log("texturas: caché %llu reutilizadas, %llu subidas, %llu guardadas (%llu MB ahora), %llu descartadas por espacio, %llu borradas de verdad",
           (unsigned long long)cache_hits, (unsigned long long)cache_miss, (unsigned long long)cache_kept,
           (unsigned long long)(cache_bytes >> 20), (unsigned long long)cache_evicted, (unsigned long long)cache_real_del);
}

/* misma máscara de colisiones que el original: palabra de 32 bits por cada 32 píxeles, bit = alfa != 0 */
static uint32_t *make_mask(const unsigned char *px, int n) {
    int words = n > 0 ? (n + 31) / 32 : 0;
    uint32_t *mask = malloc((size_t)words * 4 + (words ? 0 : 4));
    if (mask) {
        for (int k = 0; k < words; k++) {
            uint32_t m = 0;
            int i0 = k * 32, i1 = i0 + 32 > n ? n : i0 + 32;
            for (int i = i0; i < i1; i++) if (px[4 * (size_t)i + 3]) m |= 1u << (i - i0);
            mask[k] = m;
        }
    }
    return mask;
}

/* intenta subir la imagen reutilizando una textura guardada; 1 si lo ha hecho */
static int upload_from_cache(Cpu *c, uint64_t im, uint64_t data) {
    uint16_t flags = LD16(im + 2);
    if (!(flags & 4)) return 0;                    /* solo imágenes internas de Assets.dat (get_internal_image: flags 1|4) */
    unsigned id = LD16(im);
    if (id >= IDS_MAX) return 0;
    int w = (int16_t)LD16(im + 0xc), h = (int16_t)LD16(im + 0xe);
    GLuint_ t = cache_by_id[id];
    if (!t || t >= TEXMAP_MAX || tex_bytes[t] != (uint32_t)w * (uint32_t)h * 4u) return 0;
    cache_by_id[id] = 0;
    cache_bytes -= tex_bytes[t];
    ST64(im + 0x20, (uint64_t)(uintptr_t)make_mask((const unsigned char *)(uintptr_t)data, w * h));
    if (LD32(0xd7e230ull) != t) { h_bind(0x0DE1, t); ST32(0xd7e230ull, t); }
    h_texparam(0x0DE1, 0x2802, 0x812F);
    h_texparam(0x0DE1, 0x2803, 0x812F);
    ST32(im + 0x10, t);
    int lin = (flags & 0x20) != 0;
    h_texparam(0x0DE1, 0x2800, lin ? 0x2601 : 0x2600);
    h_texparam(0x0DE1, 0x2801, lin ? 0x2601 : 0x2600);
    if (!(LD16(im + 2) & 0x10)) { free((void *)(uintptr_t)data); ST64(im + 0x18, 0); }
    cache_hits++;
    (void)c;
    return 1;
}

/* Image::upload_texture() [parte que sube] (Image *this en rdi) */
void WR_upload_part(Cpu *c) {
    uint64_t im = c->r[7];
    uint64_t data = im ? LD64(im + 0x18) : 0;
    GLuint_ t = 0;
    if (data && !lazy_on() && cache_on()) {
        if (upload_from_cache(c, im, data)) { c->r[4] += 8; return; }
        /* subida normal (la del juego) y se apunta de qué imagen es la textura */
        uint16_t flags = LD16(im + 2);
        unsigned id = LD16(im);
        int w = (int16_t)LD16(im + 0xc), h = (int16_t)LD16(im + 0xe);
        c->r[4] -= 8; ST64(c->r[4], 0);
        F_607c90_orig(c);
        c->r[4] += 8;
        GLuint_ nt = LD32(im + 0x10);
        if (nt && nt < TEXMAP_MAX) {
            tex_img[nt] = (flags & 4) && id < IDS_MAX ? id + 1 : 0;
            tex_bytes[nt] = (uint32_t)w * (uint32_t)h * 4u;
        }
        cache_miss++;
        return;
    }
    if (data && lazy_on()) h_gen(1, &t);
    if (!t || t >= PEND_MAX) {
        if (t) h_del(1, &t);
        c->r[4] -= 8; ST64(c->r[4], 0);
        F_607c90_orig(c);
        c->r[4] += 8;
        return;
    }
    /* máscara de colisiones, igual que el original: palabra de 32 bits por cada 32 píxeles, bit = alfa != 0 */
    int w = (int16_t)LD16(im + 0xc), h = (int16_t)LD16(im + 0xe);
    int n = w * h;
    int words = n > 0 ? (n + 31) / 32 : 0;
    uint32_t *mask = malloc((size_t)words * 4 + (words ? 0 : 4));
    const unsigned char *px = (const unsigned char *)(uintptr_t)data;
    if (mask) {
        for (int k = 0; k < words; k++) {
            uint32_t m = 0;
            int i0 = k * 32, i1 = i0 + 32 > n ? n : i0 + 32;
            for (int i = i0; i < i1; i++) if (px[4 * (size_t)i + 3]) m |= 1u << (i - i0);
            mask[k] = m;
        }
    }
    ST64(im + 0x20, (uint64_t)(uintptr_t)mask);
    ST32(im + 0x10, t);
    pend[t] = im;
    /* si el juego cree que ese nombre ya está enlazado (de una textura borrada antes), no lo volvería a enlazar */
    if (LD32(0xd7e230ull) == t) ST32(0xd7e230ull, 0xffffffffu);
    lazy_made++;
    c->r[4] += 8;                       /* ret */
}

/* subida real de una textura pendiente (ya enlazada) */
static void upload_now(uint64_t im, GLuint_ t) {
    uint64_t data = LD64(im + 0x18);
    if (LD32(im + 0x10) != t || !data) return;
    int w = (int16_t)LD16(im + 0xc), h = (int16_t)LD16(im + 0xe);
    uint64_t t0 = us_now();
    h_teximage(0x0DE1, 0, 0x1908, w, h, 0, 0x1908, 0x1401, (const void *)(uintptr_t)data);
    h_texparam(0x0DE1, 0x2802, 0x812F);
    h_texparam(0x0DE1, 0x2803, 0x812F);
    int lin = (LD16(im + 2) & 0x20) != 0;
    h_texparam(0x0DE1, 0x2800, lin ? 0x2601 : 0x2600);
    h_texparam(0x0DE1, 0x2801, lin ? 0x2601 : 0x2600);
    if (!(LD16(im + 2) & 0x10)) { free((void *)(uintptr_t)data); ST64(im + 0x18, 0); }
    nah_upload_us += us_now() - t0;
    lazy_up++;
    if (lazy_up == 1 || lazy_up % 2000 == 0)
        rt_log("texturas: %llu subidas al dibujarlas (de %llu preparadas)", (unsigned long long)lazy_up, (unsigned long long)lazy_made);
}

/* glBindTexture(target, tex) */
void X_glBindTexture(Cpu *c) {
    unsigned target = (unsigned)c->r[7];
    GLuint_ t = (GLuint_)c->r[6];
    gl_syms();
    h_bind(target, t);
    if (pend && target == 0x0DE1 && t && t < PEND_MAX && pend[t]) {
        uint64_t im = pend[t];
        pend[t] = 0;
        upload_now(im, t);
    }
}

/* glDeleteTextures(n, textures) */
void X_glDeleteTextures(Cpu *c) {
    int n = (int)c->r[7];
    const GLuint_ *ts = (const GLuint_ *)(uintptr_t)c->r[6];
    gl_syms();
    if (pend && ts) for (int i = 0; i < n; i++) if (ts[i] && ts[i] < PEND_MAX) pend[ts[i]] = 0;
    if (cache_state > 0 && ts && n > 0) {
        /* las texturas de imágenes de archivo se guardan en vez de borrarse (si caben) */
        GLuint_ keep[64];
        GLuint_ *real = n <= 64 ? keep : malloc((size_t)n * sizeof *real);
        int nr = 0;
        for (int i = 0; i < n; i++) {
            GLuint_ t = ts[i];
            if (t && t < TEXMAP_MAX && tex_img[t]) {
                unsigned id = tex_img[t] - 1;
                tex_img[t] = 0;
                if (!cache_by_id[id] && tex_bytes[t] <= cache_cap) {
                    cache_evict_until(tex_bytes[t]);
                    if (cache_bytes + tex_bytes[t] <= cache_cap && fifo_tail - fifo_head < FIFO_N) {
                        cache_by_id[id] = t;
                        cache_bytes += tex_bytes[t];
                        unsigned k = fifo_tail++ & (FIFO_N - 1);
                        fifo_id[k] = (uint16_t)id; fifo_tex[k] = t;
                        cache_kept++;
                        continue;
                    }
                }
            }
            if (real) real[nr++] = t;
            else h_del(1, &t);
        }
        if (real && nr) { h_del(nr, real); cache_real_del += nr; }
        if (real && real != keep) free(real);
        return;
    }
    h_del(n, ts);
}

/* ---------------- perfilador */
#ifdef __ANDROID__
#include <signal.h>
#include <dlfcn.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/syscall.h>

#define MAXS 60000
static uintptr_t s_pc[MAXS], s_lr[MAXS];
static volatile int s_n, s_on;
static int s_ready;
static timer_t s_timer;

static void on_sig(int sig, siginfo_t *si, void *ctx) {
    (void)sig; (void)si;
    if (!s_on) return;
    int n = s_n;
    if (n >= MAXS) return;
    ucontext_t *u = (ucontext_t *)ctx;
#if defined(__aarch64__)
    s_pc[n] = (uintptr_t)u->uc_mcontext.pc;
    s_lr[n] = (uintptr_t)u->uc_mcontext.regs[30];
#else
    s_pc[n] = 0; s_lr[n] = 0; (void)u;
#endif
    s_n = n + 1;
}

/* se llama desde el hilo del juego (la señal va solo a ese hilo) */
static int prof_setup(void) {
    if (s_ready) return s_ready > 0;
    s_ready = -1;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_sig;
    sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGPROF, &sa, NULL) != 0) { rt_log("perfilador: sin señal"); return 0; }
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    ev.sigev_notify = SIGEV_THREAD_ID;
    ev.sigev_signo = SIGPROF;
#ifdef sigev_notify_thread_id
    ev.sigev_notify_thread_id = (pid_t)syscall(SYS_gettid);
#else
    ev._sigev_un._tid = (pid_t)syscall(SYS_gettid);
#endif
    if (timer_create(CLOCK_MONOTONIC, &ev, &s_timer) != 0) { rt_log("perfilador: sin temporizador"); return 0; }
    s_ready = 1;
    rt_log("perfilador: listo (1 muestra por ms en el hilo del juego)");
    return 1;
}
static void arm(int on) {
    struct itimerspec it;
    memset(&it, 0, sizeof it);
    if (on) { it.it_interval.tv_nsec = 1000000; it.it_value.tv_nsec = 1000000; }
    timer_settime(s_timer, 0, &it, NULL);
}

void nah_prof_start(void) {
    if (!prof_setup()) return;
    s_n = 0;
    s_on = 1;
    arm(1);
}
void nah_prof_stop(void) {
    if (s_ready <= 0) return;
    arm(0);
    s_on = 0;
}
int nah_prof_count(void) { return s_n; }
void nah_prof_rewind(int n) { if (n >= 0 && n <= s_n) s_n = n; }   /* descarta las muestras desde n */

/* ---- símbolos: tabla ordenada de las funciones de libmain (sacada de su .dynsym una vez) y rangos de las
 * demás librerías. dladdr de bionic recorre todos los símbolos en cada llamada: con decenas de miles de
 * funciones traducidas sería lentísimo. */
#include <link.h>
#include <elf.h>
typedef struct { uintptr_t a; const char *n; } Sym;
static Sym *syms; static int nsyms;
static uintptr_t main_lo, main_hi;
typedef struct { uintptr_t lo, hi; char name[32]; Sym *syms; int nsyms; } Lib;
static Lib libs_r[64]; static int nlibs;

static int sym_cmp(const void *x, const void *y) {
    uintptr_t a = ((const Sym *)x)->a, b = ((const Sym *)y)->a;
    return a < b ? -1 : a > b;
}
static int phdr_cb(struct dl_phdr_info *in, size_t sz, void *data) {
    (void)sz; (void)data;
    const char *nm = in->dlpi_name ? strrchr(in->dlpi_name, '/') : NULL;
    nm = nm ? nm + 1 : (in->dlpi_name ? in->dlpi_name : "");
    uintptr_t lo = ~(uintptr_t)0, hi = 0;
    const ElfW(Dyn) *dyn = NULL;
    for (int i = 0; i < in->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &in->dlpi_phdr[i];
        if (ph->p_type == PT_LOAD) {
            uintptr_t a = in->dlpi_addr + ph->p_vaddr;
            if (a < lo) lo = a;
            if (a + ph->p_memsz > hi) hi = a + ph->p_memsz;
        } else if (ph->p_type == PT_DYNAMIC) dyn = (const ElfW(Dyn) *)(in->dlpi_addr + ph->p_vaddr);
    }
    if (hi == 0) return 0;
    Lib *L = NULL;
    if (nlibs < 64) { L = &libs_r[nlibs]; L->lo = lo; L->hi = hi; L->syms = NULL; L->nsyms = 0; snprintf(L->name, 32, "%s", *nm ? nm : "?"); nlibs++; }
    int is_main = strstr(nm, "libmain") != NULL;
    /* nombres de funciones: libmain (funciones traducidas) y las librerías donde se va el tiempo (libc, gl4es,
     * SDL, OpenAL): así se ve si es memcpy, malloc, ioctl (driver), nanosleep (espera)... */
    int want = is_main || strstr(nm, "libc.so") || strstr(nm, "libGL.so") || strstr(nm, "libSDL2") || strstr(nm, "libopenal");
    if (!want || !dyn) return 0;
    if (is_main) { main_lo = lo; main_hi = hi; }
    const ElfW(Sym) *st = NULL; const char *str = NULL; const uint32_t *gh = NULL, *hh = NULL;
    for (const ElfW(Dyn) *d = dyn; d->d_tag != DT_NULL; d++) {
        uintptr_t v = d->d_un.d_ptr;
        if (v < in->dlpi_addr) v += in->dlpi_addr;   /* algunas versiones dejan direcciones relativas */
        if (d->d_tag == DT_SYMTAB) st = (const ElfW(Sym) *)v;
        else if (d->d_tag == DT_STRTAB) str = (const char *)v;
        else if (d->d_tag == DT_GNU_HASH) gh = (const uint32_t *)v;
        else if (d->d_tag == DT_HASH) hh = (const uint32_t *)v;
    }
    if (!st || !str) return 0;
    uint32_t count = 0;
    if (hh) count = hh[1];
    else if (gh) {
        uint32_t nb = gh[0], so = gh[1], bw = gh[2];
        const uint32_t *buckets = gh + 4 + bw * (sizeof(ElfW(Addr)) / 4);
        const uint32_t *chain = buckets + nb;
        uint32_t mx = 0;
        for (uint32_t b = 0; b < nb; b++) if (buckets[b] > mx) mx = buckets[b];
        if (mx >= so) { while (!(chain[mx - so] & 1)) mx++; count = mx + 1; } else count = so;
    }
    if (!count) return 0;
    Sym *t = malloc(sizeof(Sym) * count);
    int n = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (ELF64_ST_TYPE(st[i].st_info) != STT_FUNC || !st[i].st_value) continue;
        t[n].a = in->dlpi_addr + st[i].st_value;
        t[n].n = str + st[i].st_name;
        n++;
    }
    qsort(t, n, sizeof(Sym), sym_cmp);
    if (is_main) { syms = t; nsyms = n; }
    if (L) { L->syms = t; L->nsyms = n; }
    return 0;
}
static const char *find_sym(const Sym *t, int n, uintptr_t a) {
    int lo = 0, hi = n - 1, f = -1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (t[m].a <= a) { f = m; lo = m + 1; } else hi = m - 1; }
    return f >= 0 ? t[f].n : NULL;
}
static void load_syms(void) {
    static int done;
    if (done) return;
    done = 1;
    dl_iterate_phdr(phdr_cb, NULL);
    rt_log("perfilador: %d funciones en libmain, %d librerías", nsyms, nlibs);
}
/* nombre corto de una dirección: función de libmain, "librería:función" o nombre de la librería.
 * *lib (si no es NULL) recibe el nombre de la librería ("juego" para libmain). */
static void sym_of2(uintptr_t a, char *out, size_t n, int *in_main, const char **lib) {
    *in_main = 0;
    if (lib) *lib = "?";
    if (a >= main_lo && a < main_hi && nsyms) {
        const char *s = find_sym(syms, nsyms, a);
        *in_main = 1;
        if (lib) *lib = "juego";
        snprintf(out, n, "%s", s ? s : "libmain?");
        return;
    }
    for (int i = 0; i < nlibs; i++) if (a >= libs_r[i].lo && a < libs_r[i].hi) {
        if (lib) *lib = libs_r[i].name;
        const char *s = libs_r[i].nsyms ? find_sym(libs_r[i].syms, libs_r[i].nsyms, a) : NULL;
        char shortn[16];
        snprintf(shortn, sizeof shortn, "%s", libs_r[i].name);
        char *dot = strstr(shortn, ".so"); if (dot) *dot = 0;
        if (s) snprintf(out, n, "%s:%s", shortn, s); else snprintf(out, n, "%s", libs_r[i].name);
        return;
    }
    snprintf(out, n, "?");
}
static void sym_of(uintptr_t a, char *out, size_t n, int *in_main) { sym_of2(a, out, n, in_main, NULL); }

typedef struct { char name[96]; int n; } Ent;
/* tabla hash sencilla para agrupar por nombre */
#define HSZ 4096
static int ent_add(Ent *e, int *idx, int ne, int max, const char *name) {
    unsigned h = 5381;
    for (const char *p = name; *p; p++) h = h * 33 + (unsigned char)*p;
    for (unsigned k = 0; k < HSZ; k++) {
        unsigned s = (h + k) & (HSZ - 1);
        if (idx[s] < 0) {
            if (ne >= max) return ne;
            idx[s] = ne; snprintf(e[ne].name, sizeof e[ne].name, "%s", name); e[ne].n = 1;
            return ne + 1;
        }
        if (!strcmp(e[idx[s]].name, name)) { e[idx[s]].n++; return ne; }
    }
    return ne;
}
static int ent_cmp(const void *a, const void *b) { return ((const Ent *)b)->n - ((const Ent *)a)->n; }

/* escribe en el registro las funciones con más muestras */
void nah_prof_report(const char *what) {
    int n = s_n;
    if (n <= 0) { rt_log("perfil (%s): sin muestras", what); return; }
    load_syms();
    enum { MAXE = 3000 };
    Ent *self = calloc(MAXE, sizeof(Ent)), *game = calloc(MAXE, sizeof(Ent)), *libs = calloc(64, sizeof(Ent));
    int *i1 = malloc(sizeof(int) * HSZ), *i2 = malloc(sizeof(int) * HSZ), *i3 = malloc(sizeof(int) * HSZ);
    memset(i1, 0xff, sizeof(int) * HSZ); memset(i2, 0xff, sizeof(int) * HSZ); memset(i3, 0xff, sizeof(int) * HSZ);
    int ns = 0, ng = 0, nl = 0;
    for (int i = 0; i < n; i++) {
        char a[64], b[64]; int ma, mb;
        const char *lib;
        sym_of2(s_pc[i], a, sizeof a, &ma, &lib);
        ns = ent_add(self, i1, ns, MAXE, a);
        /* quién la llamó: la propia si está en libmain, si no la del lr (función que llamó, en cualquier librería) */
        if (ma) ng = ent_add(game, i2, ng, MAXE, a);
        else { sym_of(s_lr[i], b, sizeof b, &mb); char ab[150]; snprintf(ab, sizeof ab, "%s<-%s", a, b); ng = ent_add(game, i2, ng, MAXE, ab); }
        nl = ent_add(libs, i3, nl, 64, lib);
    }
    qsort(self, ns, sizeof(Ent), ent_cmp);
    qsort(game, ng, sizeof(Ent), ent_cmp);
    qsort(libs, nl, sizeof(Ent), ent_cmp);
    char line[2600]; int o;
    o = snprintf(line, sizeof line, "perfil (%s): %d muestras (~%d ms); por librería:", what, n, n);
    for (int i = 0; i < nl && i < 8; i++) o += snprintf(line + o, sizeof line - o, " %s %.0f%%", libs[i].name, 100.0 * libs[i].n / n);
    rt_log("%s", line);
    o = snprintf(line, sizeof line, "perfil (%s) funciones:", what);
    for (int i = 0; i < ns && i < 20 && o < (int)sizeof line - 200; i++) o += snprintf(line + o, sizeof line - o, " %s %.1f%%,", self[i].name, 100.0 * self[i].n / n);
    rt_log("%s", line);
    o = snprintf(line, sizeof line, "perfil (%s) llamadas (función<-quién la llamó):", what);
    for (int i = 0; i < ng && i < 20 && o < (int)sizeof line - 200; i++) o += snprintf(line + o, sizeof line - o, " %s %.1f%%,", game[i].name, 100.0 * game[i].n / n);
    rt_log("%s", line);
    free(self); free(game); free(libs); free(i1); free(i2); free(i3);
}
#else
void nah_prof_start(void) { }
void nah_prof_stop(void) { }
int nah_prof_count(void) { return 0; }
void nah_prof_rewind(int n) { (void)n; }
void nah_prof_report(const char *what) { (void)what; }
#endif

/* ---------------- fotogramas en partida (lo llama filters.c en cada SwapWindow)
 * Se cuentan los fotogramas lentos y solo se guardan las muestras del perfilador de esos fotogramas. */
int nah_playing(void);
static int fr_on, fr_mark;
static uint64_t fr_last, fr_n, fr_slow20, fr_slow33, fr_worst, fr_t0;
static uint64_t fr_z0, fr_u0, fr_zs, fr_us;   /* zlib y texturas: al empezar el fotograma y suma en los lentos */
static int prof_busy;   /* el perfilador lo está usando la carga del nivel */
void nah_frame_tick(void) {
    uint64_t t = us_now();
    int p = nah_playing();
    if (p && !fr_on && !prof_busy) {
        fr_on = 1; fr_n = fr_slow20 = fr_slow33 = fr_worst = 0; fr_zs = fr_us = 0; fr_t0 = t; fr_last = t;
        fr_z0 = nah_zlib_us; fr_u0 = nah_upload_us;
        nah_prof_start(); fr_mark = 0;
        return;
    }
    if (!fr_on) return;
    if (!p) {
        nah_prof_stop();
        rt_log("partida: %llu fotogramas en %.1f s (%.1f fps de media); lentos: %llu de más de 20 ms, %llu de más de 33 ms, el peor %.0f ms; "
               "en los lentos, imágenes %.0f ms, texturas %.0f ms",
               (unsigned long long)fr_n, (t - fr_t0) / 1e6, fr_n ? fr_n / ((t - fr_t0) / 1e6) : 0.0,
               (unsigned long long)fr_slow20, (unsigned long long)fr_slow33, fr_worst / 1000.0, fr_zs / 1000.0, fr_us / 1000.0);
        if (fr_slow20) nah_prof_report("fotogramas lentos");
        fr_on = 0;
        return;
    }
    uint64_t d = t - fr_last;
    fr_last = t;
    fr_n++;
    if (d > fr_worst) fr_worst = d;
    if (d > 20000) {
        fr_slow20++;
        if (d > 33000) fr_slow33++;
        fr_zs += nah_zlib_us - fr_z0; fr_us += nah_upload_us - fr_u0;
        fr_mark = nah_prof_count();          /* se guardan las muestras de este fotograma */
    } else nah_prof_rewind(fr_mark);         /* fotograma normal: se descartan */
    fr_z0 = nah_zlib_us; fr_u0 = nah_upload_us;
}

/* carga del nivel (gameplay.c): perfil desde que se entra en la pantalla de partida hasta que se puede jugar */
void nah_load_prof(int on) {
    if (on) {
        if (fr_on) { nah_prof_stop(); fr_on = 0; }
        prof_busy = 1;
        nah_prof_start();
    } else if (prof_busy) {
        nah_prof_stop();
        nah_prof_report("carga del nivel");
        nah_texcache_report();
        prof_busy = 0;
    }
}

/* ---------------- ritmo de 60 fps
 * El juego limita a 60 fps por su cuenta (FPSLimiter::finish -> platform_sleep -> SDL_Delay, en milisegundos
 * enteros) y además activa el vsync. Con una pantalla de 60 Hz las dos esperas se pisan: el limitador se
 * despierta justo después de un refresco y el SwapWindow espera al siguiente, así que salen fotogramas de
 * 33 ms seguidos de otros cortos (bajones aunque la media sea 59 fps). En el perfil eso aparecía como libc
 * (nanosleep). Con una pantalla de ~60 Hz basta el vsync: se quita la espera del limitador.
 * Con pantallas de 90/120 Hz se deja el limitador (si no, el juego iría más rápido).
 * Si el vsync no frenase (fotogramas de menos de 14 ms de media), vuelve el limitador del juego.
 * Opción NAH_PACE: auto (por defecto), vsync, juego. */
#include "SDL.h"
static int pace = -1;            /* 1 = solo vsync (sin espera), 0 = limitador del juego */
static uint64_t pace_last, pace_skipped;
static double pace_ema;
static int pace_n;
static void pace_decide(void) {
    const char *e = getenv("NAH_PACE");
    SDL_DisplayMode m;
    int hz = 0;
    if (SDL_GetCurrentDisplayMode(0, &m) == 0) hz = m.refresh_rate;
    if (e && !strcmp(e, "vsync")) pace = 1;
    else if (e && !strcmp(e, "juego")) pace = 0;
    else pace = hz >= 55 && hz <= 65;
    rt_log("ritmo: pantalla a %d Hz -> %s", hz, pace ? "solo vsync (sin la espera del limitador del juego)" : "limitador del juego");
}
void X_SDL_Delay(Cpu *c) {
    unsigned ms = (unsigned)c->r[7];
    if (pace < 0) pace_decide();
    if (pace == 1 && ms < 40) {
        uint64_t t = us_now();
        if (pace_last) {
            double d = (t - pace_last) / 1000.0;
            if (d > 2 && d < 100) { pace_ema = pace_ema > 0 ? pace_ema * 0.95 + d * 0.05 : d; pace_n++; }
            if (pace_n > 180 && pace_ema < 14.0) {
                pace = 0;
                rt_log("ritmo: el vsync no frena (%.1f ms por fotograma): vuelve el limitador del juego", pace_ema);
            }
        }
        pace_last = t;
        pace_skipped++;
        if (pace == 1) return;
    }
    SDL_Delay(ms);
}
