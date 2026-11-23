/* Runtime: carga de la imagen original, despacho de llamadas indirectas, CPU por hilo */
#define _GNU_SOURCE
#include "shim.h"
#include <sys/mman.h>
#include <stdarg.h>
#include <stdio.h>
#include <dlfcn.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#ifdef __ANDROID__
#include <android/log.h>
#endif

extern const uint64_t rt_fn_addr[]; extern const gfn rt_fn_ptr[]; extern const unsigned rt_fn_count;
extern const uint64_t rt_plt_addr[]; extern const gfn rt_plt_ptr[]; extern const char *const rt_plt_name[]; extern const unsigned rt_plt_count;
typedef struct { uint64_t off; uint32_t type; const char *name; uint64_t val; int64_t add; } rt_reloc;
extern const rt_reloc rt_relocs[]; extern const unsigned rt_reloc_count;
extern const struct { const char *imp; const char *host; void **slot; } rt_host_syms[];

__thread Cpu *rt_cur;

static FILE *rt_logf[2];
static pthread_mutex_t log_mtx = PTHREAD_MUTEX_INITIALIZER;
/* se puede llamar dos veces: el log se escribe en ambos sitios (carpeta del juego y Android/data) */
void rt_log_open(const char *path) {
    for (int i = 0; i < 2; i++) if (!rt_logf[i]) { rt_logf[i] = fopen(path, "w"); return; }
}
void rt_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    pthread_mutex_lock(&log_mtx);
    for (int i = 0; i < 2; i++) if (rt_logf[i]) { va_list a2; va_copy(a2, ap); vfprintf(rt_logf[i], fmt, a2); fputc('\n', rt_logf[i]); fflush(rt_logf[i]); va_end(a2); }
    pthread_mutex_unlock(&log_mtx);
#ifdef __ANDROID__
    __android_log_vprint(ANDROID_LOG_INFO, "NotAHero", fmt, ap);
#else
    vfprintf(stderr, fmt, ap); fputc('\n', stderr);
#endif
    va_end(ap);
}

/* ---- imagen: segmentos del ELF original en sus direcciones originales */
#include "../gen/image.h"

/* direcciones falsas para funciones host pedidas por nombre (GL por GetProcAddress) */
#define FAKE_BASE 0x7e000000ull
uint64_t rt_fake_host_fn(gfn f);
static gfn fake_fns[256]; static unsigned fake_count;
uint64_t rt_fake_host_fn(gfn f) {
    for (unsigned i = 0; i < fake_count; i++) if (fake_fns[i] == f) return FAKE_BASE + i * 16;
    fake_fns[fake_count] = f; return FAKE_BASE + 16 * fake_count++;
}

static uint64_t data_slot[8]; /* stdin, stdout, stderr, __new_handler */

const char *rt_binary_path = "bin64/Chowdren";

FILE *nah_fopen(const char *path, const char *mode);   /* libc_shim.c: perfiles */
int nah_remove(const char *path);
size_t nah_fread(void *ptr, size_t sz, size_t n, FILE *f);
void *rt_host_sym(const char *n) {
    if (!strcmp(n, "fopen")) return (void *)nah_fopen;
    if (!strcmp(n, "remove")) return (void *)nah_remove;
    if (!strcmp(n, "fread")) return (void *)nah_fread;
#ifdef __ANDROID__
    static void *h[3]; static int init;
    if (!init) { init = 1; h[0] = dlopen("libGL.so", RTLD_NOW); h[1] = dlopen("libopenal.so", RTLD_NOW); h[2] = dlopen("libSDL2.so", RTLD_NOW); }
    if (!strcmp(n, "__errno_location")) n = "__errno";
    if (!strncmp(n, "gl", 2) && h[0]) { void *p = dlsym(h[0], n); if (p) return p; }
    if (!strncmp(n, "al", 2) && h[1]) { void *p = dlsym(h[1], n); if (p) return p; }
    if (!strncmp(n, "SDL_", 4) && h[2]) { void *p = dlsym(h[2], n); if (p) return p; }
#endif
    return dlsym(RTLD_DEFAULT, n);
}
void rt_init_image(void) {
    FILE *bf = fopen(rt_binary_path, "rb");
    if (!bf) { rt_log("no encuentro el ejecutable original %s", rt_binary_path); abort(); }
    fseek(bf, 0, SEEK_END); long bsz = ftell(bf); fseek(bf, 0, SEEK_SET);
    if (bsz != IMG_SIZE) { rt_log("el ejecutable %s no es la versión esperada (%ld bytes)", rt_binary_path, bsz); abort(); }
    uint8_t *img = malloc(bsz); if (fread(img, 1, bsz, bf) != (size_t)bsz) abort(); fclose(bf);
    for (unsigned i = 0; i < IMG_NSEG; i++) {
        uint64_t va = img_seg[i].va & ~0xfffull, end = (img_seg[i].va + img_seg[i].memsz + 0xfff) & ~0xfffull;
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
        void *p = mmap((void *)va, end - va, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (p == MAP_FAILED) p = mmap((void *)va, end - va, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p != (void *)va) { rt_log("mmap %lx falló (%p, errno %d)", (unsigned long)va, p, errno); abort(); }
        memcpy((void *)img_seg[i].va, img + img_seg[i].off, img_seg[i].filesz);
    }
    /* símbolos host */
    for (unsigned i = 0; rt_host_syms[i].imp; i++) {
        void *p = rt_host_sym(rt_host_syms[i].host);
        if (!p) rt_log("aviso: símbolo host no encontrado: %s", rt_host_syms[i].host);
        *rt_host_syms[i].slot = p;
    }
    data_slot[0] = (uint64_t)stdin; data_slot[1] = (uint64_t)stdout; data_slot[2] = (uint64_t)stderr;
    for (unsigned i = 0; i < rt_reloc_count; i++) {
        const rt_reloc *r = &rt_relocs[i];
        uint64_t v = 0;
        const char *n = r->name;
        switch (r->type) {
        case 6: case 7: /* GLOB_DAT, JUMP_SLOT */
            if (r->val) v = r->val;
            else if (!strcmp(n, "stdin")) v = (uint64_t)&data_slot[0];
            else if (!strcmp(n, "stdout")) v = (uint64_t)&data_slot[1];
            else if (!strcmp(n, "stderr")) v = (uint64_t)&data_slot[2];
            else if (!strcmp(n, "__new_handler")) v = (uint64_t)&data_slot[3];
            else {
                for (unsigned j = 0; j < rt_plt_count; j++) if (!strcmp(rt_plt_name[j], n)) { v = rt_plt_addr[j]; break; }
                if (!v && strcmp(n, "__gmon_start__") && strncmp(n, "_ITM", 4) && strcmp(n, "_Jv_RegisterClasses"))
                    rt_log("aviso: reloc sin resolver %s", n);
            }
            ST64(r->off, v + (r->type == 6 ? 0 : 0));
            break;
        case 5: /* COPY */
            if (!strcmp(n, "stdin")) ST64(r->off, (uint64_t)stdin);
            else if (!strcmp(n, "stdout")) ST64(r->off, (uint64_t)stdout);
            else if (!strcmp(n, "stderr")) ST64(r->off, (uint64_t)stderr);
            else rt_log("aviso: COPY %s", n);
            break;
        case 8: ST64(r->off, r->add); break; /* RELATIVE (no PIE: base 0) */
        default: rt_log("aviso: reloc tipo %u", r->type);
        }
    }
    free(img);
}

/* ---- despacho */
static gfn lookup(uint64_t t) {
    unsigned lo = 0, hi = rt_fn_count;
    while (lo < hi) { unsigned m = (lo + hi) / 2; if (rt_fn_addr[m] < t) lo = m + 1; else hi = m; }
    if (lo < rt_fn_count && rt_fn_addr[lo] == t) return rt_fn_ptr[lo];
    lo = 0; hi = rt_plt_count;
    while (lo < hi) { unsigned m = (lo + hi) / 2; if (rt_plt_addr[m] < t) lo = m + 1; else hi = m; }
    if (lo < rt_plt_count && rt_plt_addr[lo] == t) return rt_plt_ptr[lo];
    if (t >= FAKE_BASE && t < FAKE_BASE + 16 * fake_count && !(t & 15)) return fake_fns[(t - FAKE_BASE) / 16];
    return 0;
}
void rt_call(Cpu *c, uint64_t t) {
    gfn f = lookup(t);
    if (!f) { rt_log("llamada indirecta a dirección desconocida %lx (rsp=%lx, ret=%lx)", (unsigned long)t, (unsigned long)c->r[4], (unsigned long)LD64(c->r[4])); abort(); }
    f(c);
}
void rt_tailcall(Cpu *c, uint64_t t) { rt_call(c, t); }
void rt_unimpl(Cpu *c, uint64_t a, const char *w) { rt_log("NO IMPLEMENTADO en %lx: %s", (unsigned long)a, w); abort(); }
void rt_jump_fail(Cpu *c, uint64_t from, uint64_t t) { rt_log("salto fallido %lx -> %lx", (unsigned long)from, (unsigned long)t); abort(); }
void rt_import_tail(Cpu *c, uint64_t t) { rt_call(c, t); }

void rt_cpuid(Cpu *c) {
    uint32_t leaf = (uint32_t)c->r[0];
    uint32_t a = 0, b = 0, cc = 0, d = 0;
    if (leaf == 0) { a = 1; b = 0x756e6547; d = 0x49656e69; cc = 0x6c65746e; }
    else if (leaf == 1) { a = 0x206a7; d = (1 << 0) | (1 << 4) | (1 << 8) | (1 << 15) | (1 << 23) | (1 << 25) | (1 << 26); }
    c->r[0] = a; c->r[3] = b; c->r[1] = cc; c->r[2] = d;
}

/* x87 80 bits */
double rt_ld80(uint64_t a) {
    uint64_t m = LD64(a); uint16_t se = LD16(a + 8);
    int e = se & 0x7fff; int s = se >> 15;
    if (!e && !m) return s ? -0.0 : 0.0;
    if (e == 0x7fff) return (m << 1) ? NAN : (s ? -INFINITY : INFINITY);
    double v = ldexp((double)m, e - 16383 - 63);
    return s ? -v : v;
}
void rt_st80(uint64_t a, double v) {
    uint64_t m = 0; uint16_t se = 0;
    if (v < 0 || (v == 0 && signbit(v))) { se = 0x8000; v = -v; }
    if (isnan(v)) { se |= 0x7fff; m = 0xc000000000000000ull; }
    else if (isinf(v)) { se |= 0x7fff; m = 0x8000000000000000ull; }
    else if (v != 0) { int e; double f = frexp(v, &e); m = (uint64_t)ldexp(f, 64); se |= (uint16_t)(e - 1 + 16383); }
    ST64(a, m); ST16(a + 8, se);
}

/* ---- CPU por hilo */
#define GSTACK (8u << 20)
Cpu *rt_new_cpu(void) {
    Cpu *c = calloc(1, sizeof(Cpu));
    c->stack_mem = malloc(GSTACK);
    c->r[4] = ((uint64_t)c->stack_mem + GSTACK - 256) & ~15ull;
    uint8_t *tls = calloc(1, 0x2000);
    c->fsbase = (uint64_t)(tls + 0x1000);
    ST64(c->fsbase, c->fsbase);            /* auto-puntero TCB */
    ST64(c->fsbase + 0x28, 0x5a17c0de5a17c0deull); /* canario */
    return c;
}

uint64_t rt_callback(Cpu *c, uint64_t fn, int n, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    uint64_t save[16]; memcpy(save, c->r, sizeof save);
    c->r[7] = a0; c->r[6] = a1; c->r[2] = a2; c->r[1] = a3;
    c->r[4] = (c->r[4] - 64) & ~15ull;
    c->r[4] -= 8; ST64(c->r[4], 0);
    rt_call(c, fn);
    uint64_t r = c->r[0];
    memcpy(c->r, save, sizeof save);
    return r;
}

extern void F_507a80(Cpu *c); /* _start */
int rt_run_main(int argc, char **argv) {
    Cpu *c = rt_new_cpu(); rt_cur = c;
    /* pila inicial estilo kernel: argc, argv..., 0, envp 0, auxv 0 */
    uint64_t sp = c->r[4] - 4096; sp &= ~15ull;
    uint64_t p = sp;
    ST64(p, (uint64_t)argc); p += 8;
    for (int i = 0; i < argc; i++) { ST64(p, (uint64_t)argv[i]); p += 8; }
    ST64(p, 0); p += 8; ST64(p, 0); p += 8; ST64(p, 0); p += 8; ST64(p, 0);
    c->r[4] = sp; c->r[2] = 0;
    F_507a80(c);
    return 0;
}
