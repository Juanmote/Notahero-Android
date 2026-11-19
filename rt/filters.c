/* Filtros y colores de imagen, captura para la vista previa del launcher y estado "en partida".
 *
 * El juego dibuja a 700x450 en un framebuffer (screen_fbo) y en platform_swap_buffers lo escala a la pantalla
 * y llama a SDL_GL_SwapWindow. Aquí se intercepta SDL_GL_SwapWindow: si hay un filtro elegido, se vuelve a
 * dibujar la textura del framebuffer en el mismo rectángulo con un shader propio (se pinta encima de lo que
 * dibujó el juego) y se deja el estado de GL como lo dejó el juego.
 *
 * Opciones (variables de entorno puestas por el launcher):
 *   NAH_FILTER  smooth | sharp | nitido | scan | crt | lcd   (smooth y sharp son los del propio juego)
 *   NAH_COLOR   normal | vivos | calidos | frios | sepia | bn | gb
 *   NAH_BRIGHT  -10, 0, 10, 20 (porcentaje)
 *   NAH_APPDIR  carpeta donde se guarda la captura para la vista previa (captura_juego.rgba)
 */
#include "shim.h"
#include "SDL.h"
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#ifdef __ANDROID__
#include <jni.h>
#endif

void *rt_host_sym(const char *n);

/* ---- direcciones del binario ---- */
#define G_MANAGER_FRAME 0xd7e260ull  /* GameManager manager; +0 = Frame* actual */
#define FRAME_INDEX     0x18         /* Frame::index (0 = primera pantalla) */
#define G_FBO_TEX       0xdaf708ull  /* screen_fbo.tex */
#define G_FBO_ID        0xdaf70cull  /* screen_fbo.fbo */
#define G_DRAW_Y_OFF    0xdaf660ull
#define G_DRAW_X_OFF    0xdaf670ull
#define G_DRAW_Y_SIZE   0xdaf680ull
#define G_DRAW_X_SIZE   0xdaf690ull
#define G_BOUND_TEX     0xd7e230ull  /* textura que el juego cree que está enlazada */
#define SRC_W 700
#define SRC_H 450

/* ================= ¿estamos jugando? =================
 * Pantallas de juego: Frame 4 (campaña) y Frame 23 (la del DLC): índices 3 y 22.
 * El resto (logos, título, menús, despacho, resultados) son menús. */
int nah_frame_index(void) {
    uint64_t f = LD64(G_MANAGER_FRAME);
    if (!f) return -1;
    return (int)LD32(f + FRAME_INDEX);
}
int nah_in_game(void) {
    int i = nah_frame_index();
    return i == 3 || i == 22;
}
#ifdef __ANDROID__
JNIEXPORT jint JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeInGame(JNIEnv *env, jclass cls) {
    return nah_in_game();
}
#endif

/* ================= GL (funciones de gl4es) ================= */
typedef unsigned int GLuint; typedef int GLint; typedef unsigned int GLenum; typedef int GLsizei; typedef float GLfloat;
typedef unsigned char GLboolean; typedef char GLchar;
#define GL_TEXTURE_2D 0x0DE1
#define GL_BLEND 0x0BE2
#define GL_TRIANGLES 0x0004
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_BYTE 0x1401
#define GL_RGBA 0x1908
#define GL_VERTEX_ARRAY 0x8074
#define GL_COLOR_ARRAY 0x8076
#define GL_TEXTURE_COORD_ARRAY 0x8078
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE1 0x84C1
#define GL_FRAMEBUFFER 0x8D40
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_SCISSOR_TEST 0x0C11

static struct {
    void (*Enable)(GLenum); void (*Disable)(GLenum); GLboolean (*IsEnabled)(GLenum);
    void (*EnableClientState)(GLenum); void (*DisableClientState)(GLenum); void (*ClientActiveTexture)(GLenum);
    void (*VertexPointer)(GLint, GLenum, GLsizei, const void *); void (*ColorPointer)(GLint, GLenum, GLsizei, const void *);
    void (*TexCoordPointer)(GLint, GLenum, GLsizei, const void *);
    void (*BindTexture)(GLenum, GLuint); void (*DrawArrays)(GLenum, GLint, GLsizei);
    void (*BindFramebuffer)(GLenum, GLuint); void (*ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
    GLuint (*CreateShader)(GLenum); void (*ShaderSource)(GLuint, GLsizei, const GLchar **, const GLint *);
    void (*CompileShader)(GLuint); void (*GetShaderiv)(GLuint, GLenum, GLint *); void (*GetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
    GLuint (*CreateProgram)(void); void (*AttachShader)(GLuint, GLuint); void (*LinkProgram)(GLuint);
    void (*GetProgramiv)(GLuint, GLenum, GLint *); void (*GetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
    void (*UseProgram)(GLuint); GLint (*GetUniformLocation)(GLuint, const GLchar *);
    void (*Uniform1i)(GLint, GLint); void (*Uniform2f)(GLint, GLfloat, GLfloat); void (*Uniform1f)(GLint, GLfloat);
    void (*UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat *); void (*Uniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
} gl;

static void *glsym(const char *n) {
    static void *(*gpa)(const char *);
    void *p = NULL;
#ifdef __ANDROID__
    if (!gpa) gpa = (void *(*)(const char *))rt_host_sym("gl4es_GetProcAddress");
    if (gpa) p = gpa(n);
#endif
    if (!p) p = rt_host_sym(n);
    if (!p) p = SDL_GL_GetProcAddress(n);
    return p;
}

static int load_gl(void) {
#define L(f, n) if (!(*(void **)&gl.f = glsym(n))) { rt_log("filtros: falta %s", n); return 0; }
    L(Enable, "glEnable") L(Disable, "glDisable") L(IsEnabled, "glIsEnabled")
    L(EnableClientState, "glEnableClientState") L(DisableClientState, "glDisableClientState") L(ClientActiveTexture, "glClientActiveTexture")
    L(VertexPointer, "glVertexPointer") L(ColorPointer, "glColorPointer") L(TexCoordPointer, "glTexCoordPointer")
    L(BindTexture, "glBindTexture") L(DrawArrays, "glDrawArrays") L(BindFramebuffer, "glBindFramebuffer") L(ReadPixels, "glReadPixels")
    L(CreateShader, "glCreateShader") L(ShaderSource, "glShaderSource") L(CompileShader, "glCompileShader")
    L(GetShaderiv, "glGetShaderiv") L(GetShaderInfoLog, "glGetShaderInfoLog") L(CreateProgram, "glCreateProgram")
    L(AttachShader, "glAttachShader") L(LinkProgram, "glLinkProgram") L(GetProgramiv, "glGetProgramiv")
    L(GetProgramInfoLog, "glGetProgramInfoLog") L(UseProgram, "glUseProgram") L(GetUniformLocation, "glGetUniformLocation")
    L(Uniform1i, "glUniform1i") L(Uniform2f, "glUniform2f") L(Uniform1f, "glUniform1f")
    L(UniformMatrix4fv, "glUniformMatrix4fv") L(Uniform4f, "glUniform4f")
#undef L
    return 1;
}

/* ================= shaders ================= */
static const char *VS =
    "varying vec2 uv;\n"
    "void main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); uv = gl_MultiTexCoord0.xy; }\n";

/* MODE: 0 suavizado, 1 píxel duro, 2 nítido, 3 scanlines, 4 CRT, 5 LCD.  GB: paleta Game Boy
 * Zoom (rt/zoom.c): la franja de arriba (por encima de la barra, hb píxeles de la textura) se toma del
 * rectángulo zr de la textura; sin zoom, zr es la textura entera y hb = 0. */
static const char *FS =
    "uniform sampler2D tex;\n"
    "uniform vec2 src;\n"      /* 700x450 */
    "uniform vec2 dst;\n"      /* tamaño dibujado en pantalla */
    "uniform mat4 cm;\n"       /* matriz de color */
    "uniform vec4 co;\n"       /* desplazamiento de color */
    "uniform vec4 zr;\n"       /* zoom: x, y (desde abajo), ancho y alto del trozo de la textura */
    "uniform float hb;\n"      /* zoom: altura de la barra inferior (no se amplía) */
    "varying vec2 uv;\n"
    "vec3 T(vec2 p) { return texture2D(tex, p / src).rgb; }\n"
    /* bilineal a mano (muestras en el centro de cada píxel: da igual el filtro de la textura) */
    "vec3 bil(vec2 p) {\n"
    "  p -= 0.5; vec2 i = floor(p); vec2 f = p - i;\n"
    "  vec2 a = i + 0.5; vec2 b = i + 1.5;\n"
    "  return mix(mix(T(a), T(vec2(b.x, a.y)), f.x), mix(T(vec2(a.x, b.y)), T(b), f.x), f.y);\n"
    "}\n"
    "vec3 nearest(vec2 p) { return T(floor(p) + 0.5); }\n"
    /* bilineal nítido: píxeles grandes y bordes de 1 píxel de pantalla suavizados (sc = píxeles de
     * pantalla por píxel del juego) */
    "vec3 sharp(vec2 p, vec2 sc) {\n"
    "  vec2 i = floor(p); vec2 f = p - i;\n"
    "  f = clamp((f - 0.5) * sc + 0.5, 0.0, 1.0);\n"
    "  return bil(i + f);\n"
    "}\n"
    "float bayer2(vec2 a) { a = floor(a); return fract(a.x / 2.0 + a.y * a.y * 0.75); }\n"
    "float bayer4(vec2 a) { return bayer2(0.5 * a) * 0.25 + bayer2(a); }\n"
    "float lum(vec3 c) { return dot(c, vec3(0.3, 0.59, 0.11)); }\n"
    "void main() {\n"
    "  vec2 q = uv;\n"
    "#if MODE == 4\n"
    /* curvatura suave del tubo */
    "  vec2 cc = q * 2.0 - 1.0; cc *= 1.0 + vec2(cc.y * cc.y, cc.x * cc.x) * vec2(0.035, 0.05); q = cc * 0.5 + 0.5;\n"
    "  if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0) { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }\n"
    "#endif\n"
    "  vec2 p = q * src;\n"
    "  float zf = 1.0;\n"
    "  if (p.y >= hb) { p = zr.xy + vec2(p.x / src.x, (p.y - hb) / (src.y - hb)) * zr.zw; zf = src.x / zr.z; }\n"
    "  vec2 sc = max(dst / src * zf, vec2(1.0));\n"
    "#if MODE == 0\n"
    "  vec3 c = bil(p);\n"
    "#elif MODE == 1\n"
    "  vec3 c = nearest(p);\n"
    "#else\n"
    "  vec3 c = sharp(p, floor(sc));\n"
    "#endif\n"
    "#if MODE == 3 || MODE == 4\n"
    /* líneas de barrido: oscurece entre líneas del juego */
    "  float fy = fract(p.y) - 0.5;\n"
    "  float sl = 1.0 - 0.42 * smoothstep(0.12, 0.5, abs(fy)) * (1.0 - 0.5 * dot(c, vec3(0.3, 0.5, 0.2)));\n"
    "  c *= sl * 1.12;\n"
    "#endif\n"
    "#if MODE == 4\n"
    /* máscara de apertura (tríadas RGB) y viñeta */
    "  float mx = mod(floor(gl_FragCoord.x), 3.0);\n"
    "  vec3 mk = mx < 1.0 ? vec3(1.0, 0.78, 0.78) : (mx < 2.0 ? vec3(0.78, 1.0, 0.78) : vec3(0.78, 0.78, 1.0));\n"
    "  c *= mk * 1.15;\n"
    "  vec2 v = q * (1.0 - q); c *= clamp(pow(v.x * v.y * 18.0, 0.18), 0.0, 1.0);\n"
    "#endif\n"
    "#if MODE == 5\n"
    /* rejilla de LCD: una línea de exactamente 1 píxel de pantalla en cada borde entre píxeles del juego
     * (la que contiene el borde), así todas las líneas son iguales aunque la escala no sea entera */
    "  vec2 fp = 0.5 / sc;\n"
    "  vec2 e = floor(p + fp) - floor(p - fp);\n"
    "  float g = max(e.x, e.y);\n"
    "  c *= 1.0 - 0.32 * g;\n"
    "  c = c * 1.06 + 0.02;\n"
    "#endif\n"
    "  c = (cm * vec4(c, 1.0)).rgb + co.rgb;\n"
    "#if GB\n"
    /* Game Boy: 4 tonos. Para que no se pierdan los personajes oscuros sobre fondos oscuros se realza el
     * contraste local (cada píxel frente a sus vecinos), se aclaran las sombras y se tramea (Bayer 4x4,
     * por píxel del juego) entre tonos, así los colores parecidos no caen todos en el mismo tono. */
    "  vec2 pc = floor(p) + 0.5;\n"
    "  float l0 = lum(T(pc));\n"
    "  float ln = 0.25 * (lum(T(pc + vec2(1.0, 0.0))) + lum(T(pc - vec2(1.0, 0.0))) + lum(T(pc + vec2(0.0, 1.0))) + lum(T(pc - vec2(0.0, 1.0))));\n"
    "  float l = lum(c) + 0.9 * (l0 - ln);\n"
    "  l = pow(clamp(l, 0.0, 1.0), 0.72);\n"
    "  float k = clamp(floor(l * 3.0 + bayer4(pc) * 0.9 + 0.05), 0.0, 3.0);\n"
    "  vec3 g0 = vec3(0.06, 0.22, 0.06), g1 = vec3(0.19, 0.38, 0.19), g2 = vec3(0.55, 0.67, 0.06), g3 = vec3(0.61, 0.74, 0.06);\n"
    "  c = k < 0.5 ? g0 : (k < 1.5 ? g1 : (k < 2.5 ? g2 : g3));\n"
    "#endif\n"
    "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n"
    "}\n";

static int mode = -1;      /* -1: sin filtro propio (el del juego) */
static int base_mode;      /* filtro elegido (0 suavizado, 1 píxel duro, ...) aunque lo dibuje el juego */
static int gb;
static float cmat[16], coff[4];
static struct { GLuint prog; GLint tex, src, dst, cm, co, zr, hb; int broken; } P[6];
static int gl_loaded;

static GLuint compile(GLenum t, const char *head, const char *body) {
    GLuint s = gl.CreateShader(t);
    const char *srcs[2] = { head, body };
    gl.ShaderSource(s, 2, srcs, NULL);
    gl.CompileShader(s);
    GLint ok = 0;
    gl.GetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        gl.GetShaderInfoLog(s, sizeof log, NULL, log);
        rt_log("filtros: error compilando el shader: %s", log);
        return 0;
    }
    return s;
}

static int build(int mode) {
    if (!gl_loaded && !(gl_loaded = load_gl())) return 0;
    char head[96];
    snprintf(head, sizeof head, "#version 120\n#define MODE %d\n#define GB %d\n", mode, gb);
    GLuint v = compile(GL_VERTEX_SHADER, "#version 120\n", VS), f = compile(GL_FRAGMENT_SHADER, head, FS);
    if (!v || !f) return 0;
    GLuint prog = gl.CreateProgram();
    gl.AttachShader(prog, v);
    gl.AttachShader(prog, f);
    gl.LinkProgram(prog);
    GLint ok = 0;
    gl.GetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        gl.GetProgramInfoLog(prog, sizeof log, NULL, log);
        rt_log("filtros: error enlazando el shader: %s", log);
        return 0;
    }
    P[mode].prog = prog;
    P[mode].tex = gl.GetUniformLocation(prog, "tex");
    P[mode].src = gl.GetUniformLocation(prog, "src");
    P[mode].dst = gl.GetUniformLocation(prog, "dst");
    P[mode].cm = gl.GetUniformLocation(prog, "cm");
    P[mode].co = gl.GetUniformLocation(prog, "co");
    P[mode].zr = gl.GetUniformLocation(prog, "zr");
    P[mode].hb = gl.GetUniformLocation(prog, "hb");
    rt_log("filtros: shader listo (modo %d%s)", mode, gb ? ", paleta Game Boy" : "");
    return 1;
}

/* matriz de color (por columnas, como la quiere GL) a partir de la paleta y el brillo */
static void make_color(const char *pal, int bright) {
    float m[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }; /* m[fila salida][entrada] */
    float off = 0;
    float lr = 0.299f, lg = 0.587f, lb = 0.114f;
    if (!strcmp(pal, "vivos")) {
        float s = 1.35f, k = 1.08f;
        for (int r = 0; r < 3; r++) for (int c2 = 0; c2 < 3; c2++)
            m[r][c2] = ((c2 == 0 ? lr : c2 == 1 ? lg : lb) * (1 - s) + (r == c2 ? s : 0)) * k;
        off = -0.04f;
    } else if (!strcmp(pal, "calidos")) {
        m[0][0] = 1.08f; m[1][1] = 1.0f; m[2][2] = 0.84f; off = 0.01f;
    } else if (!strcmp(pal, "frios")) {
        m[0][0] = 0.88f; m[1][1] = 1.0f; m[2][2] = 1.1f;
    } else if (!strcmp(pal, "sepia")) {
        float s[3][3] = { { .393f, .769f, .189f }, { .349f, .686f, .168f }, { .272f, .534f, .131f } };
        memcpy(m, s, sizeof m);
    } else if (!strcmp(pal, "bn")) {
        for (int r = 0; r < 3; r++) { m[r][0] = lr; m[r][1] = lg; m[r][2] = lb; }
    }
    float b = 1 + bright / 100.0f;
    memset(cmat, 0, sizeof cmat);
    for (int r = 0; r < 3; r++) for (int c2 = 0; c2 < 3; c2++) cmat[c2 * 4 + r] = m[r][c2] * b;
    cmat[15] = 1;
    coff[0] = coff[1] = coff[2] = off; coff[3] = 0;
}

static void read_options(void) {
    static int done;
    if (done) return;
    done = 1;
    const char *f = getenv("NAH_FILTER"), *p = getenv("NAH_COLOR"), *b = getenv("NAH_BRIGHT");
    if (!f || !*f) f = getenv("NAH_SMOOTH") && *getenv("NAH_SMOOTH") == '0' ? "sharp" : "smooth";
    if (!p || !*p) p = "normal";
    int br = b ? atoi(b) : 0;
    gb = !strcmp(p, "gb");
    int base = !strcmp(f, "sharp") ? 1 : !strcmp(f, "nitido") ? 2 : !strcmp(f, "scan") ? 3 : !strcmp(f, "crt") ? 4 : !strcmp(f, "lcd") ? 5 : 0;
    int plain = !strcmp(p, "normal") && br == 0;
    /* suavizado o píxel duro sin cambios de color: lo dibuja el propio juego */
    mode = (base <= 1 && plain) ? -1 : base;
    base_mode = base;
    make_color(p, br);
    rt_log("filtros: filtro=%s colores=%s brillo=%d -> %s", f, p, br, mode < 0 ? "el del juego" : "shader propio");
}

/* ================= captura para la vista previa ================= */
static unsigned char *shot;
static volatile int shot_busy;

static void *write_shot(void *arg) {
    const char *dir = getenv("NAH_APPDIR");
    if (dir && *dir) {
        char path[1024], tmp[1024];
        snprintf(path, sizeof path, "%s/captura_juego.rgba", dir);
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        FILE *o = fopen(tmp, "wb");
        if (o) {
            int hdr[3] = { 0x5348414e /* "NAHS" */, SRC_W, SRC_H };
            fwrite(hdr, sizeof hdr, 1, o);
            fwrite(shot, SRC_W * SRC_H * 4, 1, o);
            fclose(o);
            rename(tmp, path);
        }
    }
    shot_busy = 0;
    return NULL;
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

/* una captura a los 15 s de empezar a jugar y luego cada 90 s (solo en partida, no en menús) */
static void maybe_capture(void) {
    static double game_since = 0, last = 0;
    if (!nah_in_game()) { game_since = 0; return; }
    double t = now_s();
    if (game_since == 0) game_since = t;
    if (t - game_since < 15 || (last && t - last < 90) || shot_busy) return;
    if (!gl_loaded && !(gl_loaded = load_gl())) return;
    last = t;
    if (!shot) shot = malloc(SRC_W * SRC_H * 4);
    if (!shot) return;
    gl.BindFramebuffer(GL_FRAMEBUFFER, LD32(G_FBO_ID));
    gl.ReadPixels(0, 0, SRC_W, SRC_H, GL_RGBA, GL_UNSIGNED_BYTE, shot);
    gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    shot_busy = 1;
    pthread_t th;
    if (pthread_create(&th, NULL, write_shot, NULL) == 0) pthread_detach(th); else shot_busy = 0;
}

/* ================= dibujo con filtro ================= */
int nah_zoom_update(float dt, float zr[4], float *hud);  /* rt/zoom.c */

static void draw_filtered(void) {
    static double last_t;
    double t_now = now_s();
    float dt = last_t ? (float)(t_now - last_t) : 0.016f;
    last_t = t_now;
    float zr[4] = { 0, 0, SRC_W, SRC_H }, hb = 0;
    int zoomed = nah_zoom_update(dt, zr, &hb);
    /* con zoom hace falta dibujar aunque el filtro sea el del juego: suavizado sigue igual y píxel duro
     * pasa a nítido (con zoom la escala ya no es entera y el píxel duro quedaría desigual) */
    int m = mode >= 0 ? mode : !zoomed ? -1 : base_mode == 1 ? 2 : 0;
    if (zoomed && m == 1) m = 2;
    if (m < 0 || P[m].broken) return;
    if (!P[m].prog && !build(m)) { P[m].broken = 1; rt_log("filtros: se deja la imagen del juego"); return; }
    int w = (int)LD32(G_DRAW_X_SIZE), h = (int)LD32(G_DRAW_Y_SIZE);
    int x = (int)LD32(G_DRAW_X_OFF), y = (int)LD32(G_DRAW_Y_OFF);
    int sw = 0, sh = 0;
    SDL_Window *win = (SDL_Window *)LD64(0xdaf6f0ull);
    if (win) SDL_GL_GetDrawableSize(win, &sw, &sh);
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
    /* rectángulo en coordenadas de GL (y hacia arriba); abajo del rectángulo = v 0 */
    float x0 = 2.0f * x / sw - 1, x1 = 2.0f * (x + w) / sw - 1;
    float yt = 1 - 2.0f * y / sh, yb = 1 - 2.0f * (y + h) / sh;
    static float v[12], t[12] = { 0, 0, 1, 0, 1, 1, 1, 1, 0, 1, 0, 0 };
    float vv[12] = { x0, yb, x1, yb, x1, yt, x1, yt, x0, yt, x0, yb };
    memcpy(v, vv, sizeof v);

    GLboolean blend = gl.IsEnabled(GL_BLEND), scis = gl.IsEnabled(GL_SCISSOR_TEST);
    if (blend) gl.Disable(GL_BLEND);
    if (scis) gl.Disable(GL_SCISSOR_TEST);
    gl.DisableClientState(GL_COLOR_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE1);
    gl.DisableClientState(GL_TEXTURE_COORD_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE0);
    gl.EnableClientState(GL_VERTEX_ARRAY);
    gl.EnableClientState(GL_TEXTURE_COORD_ARRAY);
    gl.VertexPointer(2, GL_FLOAT, 0, v);
    gl.TexCoordPointer(2, GL_FLOAT, 0, t);
    gl.UseProgram(P[m].prog);
    gl.Uniform1i(P[m].tex, 0);
    gl.Uniform2f(P[m].src, SRC_W, SRC_H);
    gl.Uniform2f(P[m].dst, (float)w, (float)h);
    gl.UniformMatrix4fv(P[m].cm, 1, 0, cmat);
    gl.Uniform4f(P[m].co, coff[0], coff[1], coff[2], coff[3]);
    gl.Uniform4f(P[m].zr, zr[0], zr[1], zr[2], zr[3]);
    gl.Uniform1f(P[m].hb, hb);
    gl.BindTexture(GL_TEXTURE_2D, LD32(G_FBO_TEX));
    gl.DrawArrays(GL_TRIANGLES, 0, 6);

    /* estado como lo dejó el juego al final de platform_swap_buffers */
    gl.UseProgram(0);
    int bt = (int)LD32(G_BOUND_TEX);
    gl.BindTexture(GL_TEXTURE_2D, bt == -1 ? 0 : (GLuint)bt);
    gl.EnableClientState(GL_COLOR_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE1);
    gl.EnableClientState(GL_TEXTURE_COORD_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE0);
    gl.VertexPointer(4, GL_FLOAT, 0, 0);
    gl.ColorPointer(4, GL_FLOAT, 0, 0);
    gl.TexCoordPointer(4, GL_FLOAT, 0, 0);
    if (blend) gl.Enable(GL_BLEND);
    if (scis) gl.Enable(GL_SCISSOR_TEST);
}

/* SDL_GL_SwapWindow del juego */
void X_SDL_GL_SwapWindow(Cpu *c) {
    SDL_Window *w = (SDL_Window *)c->r[7];
    read_options();
    /* registro de los cambios de pantalla (para saber qué índice es cada una) */
    static int last_frame = -2;
    int fi = nah_frame_index();
    if (fi != last_frame) { rt_log("pantalla %d%s", fi, (fi == 3 || fi == 22) ? " (partida)" : ""); last_frame = fi; }
    draw_filtered();
    maybe_capture();
    SDL_GL_SwapWindow(w);
}
