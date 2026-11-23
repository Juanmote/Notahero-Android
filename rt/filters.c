/* Filtros y colores de imagen, barra minimalista, capturas de pantalla y estado "en partida".
 *
 * El juego dibuja a 700x450 en un framebuffer (screen_fbo) y en platform_swap_buffers lo escala a la pantalla
 * y llama a SDL_GL_SwapWindow. Aquí se intercepta SDL_GL_SwapWindow: si hay un filtro elegido, se vuelve a
 * dibujar la textura del framebuffer en el mismo rectángulo con un shader propio (se pinta encima de lo que
 * dibujó el juego) y se deja el estado de GL como lo dejó el juego.
 *
 * Opciones (variables de entorno puestas por el launcher):
 *   NAH_FILTER  smooth | sharp | nitido | scan | crt | lcd   (smooth y sharp son los del propio juego)
 *   NAH_COLOR   normal | vivos | calidos | frios | sepia | bn   (gb ya no existe: se toma como normal)
 *   NAH_BRIGHT  -10, 0, 10, 20 (porcentaje)
 */
#include "shim.h"
#include "SDL.h"
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <math.h>
#include <unistd.h>
#include <sys/stat.h>
#ifdef __ANDROID__
#include <jni.h>
#endif

void *rt_host_sym(const char *n);

/* ================= tamaño real del búfer de pantalla =================
 * SDL da el tamaño de la superficie que le pasó Java; si Android cambia la superficie (al ocultar las barras del
 * sistema, en consolas como la Retroid Pocket Classic) puede quedarse desfasado un momento o del todo, y el juego
 * coloca la imagen para un tamaño que no es el real (franja negra y parte de la imagen cortada). Aquí se pregunta
 * a EGL el tamaño del búfer en el que se está dibujando de verdad; lo usan el juego (SDL_GL_GetDrawableSize,
 * interceptada) y los filtros. */
#include <dlfcn.h>
typedef void *(*egl_cur_disp_t)(void);
typedef void *(*egl_cur_surf_t)(int);
typedef unsigned (*egl_query_t)(void *, void *, int, int *);
void nah_drawable_size(SDL_Window *w, int *pw, int *ph) {
    static int loaded, lw, lh, lew, leh;
    static egl_cur_disp_t cd; static egl_cur_surf_t cs; static egl_query_t q;
    int sw = 0, sh = 0;
    if (w) SDL_GL_GetDrawableSize(w, &sw, &sh);
    if (!loaded) {
        loaded = 1;
        void *h = dlopen("libEGL.so", RTLD_NOW);
        if (h) { cd = (egl_cur_disp_t)dlsym(h, "eglGetCurrentDisplay"); cs = (egl_cur_surf_t)dlsym(h, "eglGetCurrentSurface");
                 q = (egl_query_t)dlsym(h, "eglQuerySurface"); }
        if (!cd || !cs || !q) { cd = NULL; rt_log("pantalla: sin EGL para el tamaño real del búfer"); }
    }
    int ew = 0, eh = 0;
    if (cd) {
        void *d = cd(), *s = d ? cs(0x3059 /* EGL_DRAW */) : NULL;
        if (s && (!q(d, s, 0x3057 /* EGL_WIDTH */, &ew) || !q(d, s, 0x3056 /* EGL_HEIGHT */, &eh))) ew = eh = 0;
    }
    if (sw != lw || sh != lh || ew != lew || eh != leh) {
        rt_log("pantalla: SDL %dx%d, búfer real %dx%d%s", sw, sh, ew, eh,
               (ew > 0 && eh > 0 && (ew != sw || eh != sh)) ? " -> se usa el real" : "");
        lw = sw; lh = sh; lew = ew; leh = eh;
    }
    if (ew > 0 && eh > 0) { sw = ew; sh = eh; }
    if (pw) *pw = sw;
    if (ph) *ph = sh;
}

/* el juego lo pide en cada fotograma (platform_swap_buffers) y en platform_get_size */
void X_SDL_GL_GetDrawableSize(Cpu *c) {
    int w = 0, h = 0;
    nah_drawable_size((SDL_Window *)c->r[7], &w, &h);
    if (c->r[6]) *(int *)(uintptr_t)c->r[6] = w;
    if (c->r[2]) *(int *)(uintptr_t)c->r[2] = h;
}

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
int nah_playing(void);  /* zoom.c: partida en marcha (no carga, pausa ni fin) */
JNIEXPORT jint JNICALL Java_com_notahero_recomp_NotAHeroActivity_nativeInGame(JNIEnv *env, jclass cls) {
    return nah_playing();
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
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_COLOR_CLEAR_VALUE 0x0C22
#define GL_SCISSOR_BOX 0x0C10
#define GL_BLEND_SRC 0x0BE1
#define GL_BLEND_DST 0x0BE0
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_FRAMEBUFFER_BINDING 0x8CA6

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
    void (*Uniform3f)(GLint, GLfloat, GLfloat, GLfloat);
    void (*Clear)(unsigned); void (*ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat); void (*Scissor)(GLint, GLint, GLsizei, GLsizei);
    void (*BlendFunc)(GLenum, GLenum); void (*GetFloatv)(GLenum, GLfloat *); void (*GetIntegerv)(GLenum, GLint *);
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
    L(UniformMatrix4fv, "glUniformMatrix4fv") L(Uniform4f, "glUniform4f") L(Uniform3f, "glUniform3f")
    L(Clear, "glClear") L(ClearColor, "glClearColor") L(Scissor, "glScissor") L(BlendFunc, "glBlendFunc")
    L(GetFloatv, "glGetFloatv") L(GetIntegerv, "glGetIntegerv")
#undef L
    return 1;
}

/* ================= shaders ================= */
static const char *VS =
    "varying vec2 uv;\n"
    "void main() { gl_Position = vec4(gl_Vertex.xy, 0.0, 1.0); uv = gl_MultiTexCoord0.xy; }\n";

/* MODE: 0 suavizado, 1 píxel duro, 2 nítido, 3 scanlines, 4 CRT, 5 LCD.
 * Todo se calcula desde gl_FragCoord (posición exacta del píxel de pantalla) y org (esquina de abajo a la
 * izquierda del rectángulo en la ventana), no desde coordenadas interpoladas: así cada píxel de pantalla
 * cae siempre en el mismo sitio y la rejilla del LCD no baila.
 * Vista (rt/zoom.c): por encima de la barra (hb píxeles de la textura, 0 = sin barra) se dibuja el trozo
 * zr de la textura (x, y desde abajo, ancho, alto); sin zoom ni cambios, zr es la textura entera y hb = 0. */
static const char *FS =
    "uniform sampler2D tex;\n"
    "uniform vec2 src;\n"      /* 700x450 */
    "uniform vec2 dst;\n"      /* tamaño dibujado en pantalla */
    "uniform vec2 org;\n"      /* esquina del rectángulo en la ventana (abajo a la izquierda) */
    "uniform mat4 cm;\n"       /* matriz de color */
    "uniform vec4 co;\n"       /* desplazamiento de color */
    "uniform vec4 zr;\n"
    "uniform float hb;\n"
    "varying vec2 uv;\n"
    "vec3 T(vec2 p) { return texture2D(tex, p / src).rgb; }\n"
    "vec3 bil(vec2 p) {\n"
    "  p -= 0.5; vec2 i = floor(p); vec2 f = p - i;\n"
    "  vec2 a = i + 0.5; vec2 b = i + 1.5;\n"
    "  return mix(mix(T(a), T(vec2(b.x, a.y)), f.x), mix(T(vec2(a.x, b.y)), T(b), f.x), f.y);\n"
    "}\n"
    "vec3 nearest(vec2 p) { return T(floor(p) + 0.5); }\n"
    "vec3 sharp(vec2 p, vec2 sc) {\n"
    "  vec2 i = floor(p); vec2 f = p - i;\n"
    "  f = clamp((f - 0.5) * sc + 0.5, 0.0, 1.0);\n"
    "  return bil(i + f);\n"
    "}\n"
    /* de posición en el rectángulo (0..1) a píxel del juego */
    "vec2 mapq(vec2 q) {\n"
    "  vec2 P = q * src;\n"
    "  if (P.y >= hb) P = zr.xy + vec2(P.x / src.x, (P.y - hb) / (src.y - hb)) * zr.zw;\n"
    "  return P;\n"
    "}\n"
    "void main() {\n"
    "  vec2 q = (gl_FragCoord.xy - org) / dst;\n"
    "#if MODE == 4\n"
    "  vec2 cc = q * 2.0 - 1.0; cc *= 1.0 + vec2(cc.y * cc.y, cc.x * cc.x) * vec2(0.035, 0.05); q = cc * 0.5 + 0.5;\n"
    "  if (q.x < 0.0 || q.x > 1.0 || q.y < 0.0 || q.y > 1.0) { gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return; }\n"
    "#endif\n"
    "  vec2 p = mapq(q);\n"
    "  vec2 sc = q.y * src.y >= hb ? vec2(dst.x / zr.z, dst.y * (src.y - hb) / src.y / zr.w) : dst / src;\n"
    "  sc = max(sc, vec2(1.0));\n"
    "#if MODE == 0\n"
    "  vec3 c = bil(p);\n"
    "#elif MODE == 1\n"
    "  vec3 c = nearest(p);\n"
    "#else\n"
    "  vec3 c = sharp(p, sc);\n"
    "#endif\n"
    "#if MODE == 3 || MODE == 4\n"
    "  float fy = fract(p.y) - 0.5;\n"
    "  float sl = 1.0 - 0.42 * smoothstep(0.12, 0.5, abs(fy)) * (1.0 - 0.5 * dot(c, vec3(0.3, 0.5, 0.2)));\n"
    "  c *= sl * 1.12;\n"
    "#endif\n"
    "#if MODE == 4\n"
    "  float mx = mod(floor(gl_FragCoord.x), 3.0);\n"
    "  vec3 mk = mx < 1.0 ? vec3(1.0, 0.78, 0.78) : (mx < 2.0 ? vec3(0.78, 1.0, 0.78) : vec3(0.78, 0.78, 1.0));\n"
    "  c *= mk * 1.15;\n"
    "  vec2 v = q * (1.0 - q); c *= clamp(pow(v.x * v.y * 18.0, 0.18), 0.0, 1.0);\n"
    "#endif\n"
    "#if MODE == 5\n"
    /* rejilla de LCD: un píxel de pantalla es línea si entre su borde izquierdo y el derecho (o el de abajo
     * y el de arriba) hay un borde entre píxeles del juego. El borde derecho de un píxel es exactamente el
     * izquierdo del siguiente, así que cada borde cae en un solo píxel: todas las líneas iguales, 1 píxel. */
    "  vec2 a = mapq((gl_FragCoord.xy - 0.5 - org) / dst), b = mapq((gl_FragCoord.xy + 0.5 - org) / dst);\n"
    "  vec2 e = floor(b) - floor(a);\n"
    "  float g = clamp(max(e.x, e.y), 0.0, 1.0);\n"
    "  c *= 1.0 - 0.28 * g;\n"
    "  c = c * 1.05 + 0.02;\n"
    "#endif\n"
    "  c = (cm * vec4(c, 1.0)).rgb + co.rgb;\n"
    "  gl_FragColor = vec4(clamp(c, 0.0, 1.0), 1.0);\n"
    "}\n";

/* Piezas de la barra puestas encima de la imagen (barra "mini"): se quita el fondo de la barra (color bk,
 * medido en la propia barra) y lo que queda lleva un contorno negro de 1 píxel del juego para que no se
 * pierda contra el fondo. Si el fondo de la barra no es de un solo color (okbk = 0), la pieza va entera
 * con un poco de transparencia. */
static const char *FS_OV =
    "uniform sampler2D tex;\n"
    "uniform vec2 src;\n"
    "uniform vec3 bk;\n"
    "uniform float okbk;\n"
    "uniform mat4 cm;\n"
    "uniform vec4 co;\n"
    "varying vec2 uv;\n"
    "vec3 T(vec2 p) { return texture2D(tex, (floor(p) + 0.5) / src).rgb; }\n"
    "float fg(vec2 p) { vec3 d = abs(T(p) - bk); return step(0.09, max(max(d.r, d.g), d.b)); }\n"
    "float dk(vec2 p) { vec3 d = abs(T(p) - bk); return max(max(d.r, d.g), d.b); }\n"
    "void main() {\n"
    "  vec2 p = uv * src;\n"
    "  vec3 c = (cm * vec4(T(p), 1.0)).rgb + co.rgb;\n"
    "  if (okbk < 0.5) { gl_FragColor = vec4(clamp(c, 0.0, 1.0), 0.82); return; }\n"
    /* el fondo de la barra en 5 puntos de su fila de abajo: si ya no es el color medido (fundido al pasar de
     * pantalla, destello...), las piezas se desvanecen en vez de quedar como un recuadro de color */
    "  float m = max(max(dk(vec2(20.0, 2.0)), dk(vec2(180.0, 2.0))), max(dk(vec2(350.0, 2.0)), max(dk(vec2(520.0, 2.0)), dk(vec2(680.0, 2.0)))));\n"
    "  float vis = 1.0 - smoothstep(0.05, 0.16, m);\n"
    "  if (vis < 0.004) discard;\n"
    "  if (fg(p) > 0.5) { gl_FragColor = vec4(clamp(c, 0.0, 1.0), vis); return; }\n"
    "  float o = 0.0;\n"
    "  for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) o = max(o, fg(p + vec2(float(x), float(y))));\n"
    "  gl_FragColor = vec4(0.0, 0.0, 0.0, o * vis);\n"
    "}\n";

/* color liso con transparencia (barra de vida sobre la cabeza) */
static const char *FS_COL =
    "uniform vec4 col;\n"
    "varying vec2 uv;\n"
    "void main() { gl_FragColor = col; }\n";

static int mode = -1;      /* -1: sin filtro propio (el del juego) */
static int base_mode;      /* filtro elegido (0 suavizado, 1 píxel duro, ...) aunque lo dibuje el juego */
static float cmat[16], coff[4];
static struct { GLuint prog; GLint tex, src, dst, org, cm, co, zr, hb; int broken; } P[6];
static struct { GLuint prog; GLint tex, src, bk, okbk, cm, co; int broken; } OV;
static struct { GLuint prog; GLint col; int broken; } CO;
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

static GLuint link_prog(const char *fhead, const char *fs) {
    if (!gl_loaded && !(gl_loaded = load_gl())) return 0;
    GLuint v = compile(GL_VERTEX_SHADER, "#version 120\n", VS), f = compile(GL_FRAGMENT_SHADER, fhead, fs);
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
    return prog;
}

static int build_ov(void) {
    GLuint prog = link_prog("#version 120\n", FS_OV);
    if (!prog) return 0;
    OV.prog = prog;
    OV.tex = gl.GetUniformLocation(prog, "tex");
    OV.src = gl.GetUniformLocation(prog, "src");
    OV.bk = gl.GetUniformLocation(prog, "bk");
    OV.okbk = gl.GetUniformLocation(prog, "okbk");
    OV.cm = gl.GetUniformLocation(prog, "cm");
    OV.co = gl.GetUniformLocation(prog, "co");
    rt_log("barra: shader de piezas listo");
    return 1;
}

static int build_col(void) {
    GLuint prog = link_prog("#version 120\n", FS_COL);
    if (!prog) return 0;
    CO.prog = prog;
    CO.col = gl.GetUniformLocation(prog, "col");
    return 1;
}

static int build(int mode) {
    char head[96];
    snprintf(head, sizeof head, "#version 120\n#define MODE %d\n", mode);
    GLuint prog = link_prog(head, FS);
    if (!prog) return 0;
    P[mode].prog = prog;
    P[mode].tex = gl.GetUniformLocation(prog, "tex");
    P[mode].src = gl.GetUniformLocation(prog, "src");
    P[mode].dst = gl.GetUniformLocation(prog, "dst");
    P[mode].org = gl.GetUniformLocation(prog, "org");
    P[mode].cm = gl.GetUniformLocation(prog, "cm");
    P[mode].co = gl.GetUniformLocation(prog, "co");
    P[mode].zr = gl.GetUniformLocation(prog, "zr");
    P[mode].hb = gl.GetUniformLocation(prog, "hb");
    rt_log("filtros: shader listo (modo %d)", mode);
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
    if (!strcmp(p, "gb")) p = "normal";   /* la paleta Game Boy se quitó en la v0.12 */
    int base = !strcmp(f, "sharp") ? 1 : !strcmp(f, "nitido") ? 2 : !strcmp(f, "scan") ? 3 : !strcmp(f, "crt") ? 4 : !strcmp(f, "lcd") ? 5 : 0;
    int plain = !strcmp(p, "normal") && br == 0;
    /* suavizado o píxel duro sin cambios de color: lo dibuja el propio juego */
    mode = (base <= 1 && plain) ? -1 : base;
    base_mode = base;
    make_color(p, br);
    rt_log("filtros: filtro=%s colores=%s brillo=%d -> %s", f, p, br, mode < 0 ? "el del juego" : "shader propio");
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

/* ================= dibujo con filtro, vista y barra ================= */
int nah_zoom_update(float dt, float zr[4], float *hud);  /* rt/zoom.c */
int nah_hud_mode(void);
int nah_hud_keep(float zr[4], float *hud);
float nah_player_life(float *hx, float *hy);
void nah_shot_poll(void);
int nah_shot_take(void);

/* color del fondo de la barra: el más repetido en la fila de abajo de la textura (y = 448 del juego) */
static float bk_rgb[3];
static int bk_ok;
/* glReadPixels obliga a esperar a la GPU (un tirón de varios ms): antes se medía cada 2 s durante toda la
 * partida y en consolas justas se notaba como bajones periódicos. Ahora solo en los primeros segundos de cada
 * tramo de juego (al empezar el nivel o al salir de la pausa): 3 medidas en unos 3 s y ya. */
int nah_playing(void);
static void measure_backdrop(void) {
    static double last, since;
    static int was, n;
    double t = now_s();
    int pl = nah_playing();
    if (!pl) { was = 0; return; }
    if (!was) { was = 1; since = t; n = 0; last = 0; }
    if (n >= 3 || t - since < 0.3 || t - since > 4.5) return;
    if (last && t - last < 1.2) return;
    last = t;
    n++;
    static unsigned char row[SRC_W * 4 * 3];
    GLint fb = 0;
    gl.GetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    gl.BindFramebuffer(GL_FRAMEBUFFER, LD32(G_FBO_ID));
    gl.ReadPixels(0, 1, SRC_W, 3, GL_RGBA, GL_UNSIGNED_BYTE, row);
    gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
    /* moda gruesa (5 bits por canal) */
    static unsigned short cnt[32768];
    memset(cnt, 0, sizeof cnt);
    int best = 0, bi = 0;
    for (int i = 0; i < SRC_W * 3; i++) {
        unsigned char *p = row + i * 4;
        int k = (p[0] >> 3) << 10 | (p[1] >> 3) << 5 | (p[2] >> 3);
        if (++cnt[k] > best) { best = cnt[k]; bi = i; }
    }
    unsigned char *p = row + bi * 4;
    int ok = best > SRC_W * 3 / 3;   /* al menos un tercio de la fila: fondo liso */
    if (ok != bk_ok || fabsf(bk_rgb[0] - p[0] / 255.0f) > 0.02f) {
        static int logs;
        if (logs++ < 6) rt_log("barra: fondo %02x%02x%02x (%d de %d)%s", p[0], p[1], p[2], best, SRC_W * 3, ok ? "" : " no es liso");
    }
    bk_ok = ok;
    bk_rgb[0] = p[0] / 255.0f; bk_rgb[1] = p[1] / 255.0f; bk_rgb[2] = p[2] / 255.0f;
}

/* dibuja un trozo de la textura (x0..x1, y0..y1 en coordenadas del juego, y hacia abajo) en la ventana */
static void draw_piece(float gx0, float gy0, float gx1, float gy1, float wx, float wy, float sc, int sw, int sh) {
    float ww = (gx1 - gx0) * sc, wh = (gy1 - gy0) * sc;
    float X0 = 2 * wx / sw - 1, X1 = 2 * (wx + ww) / sw - 1, Y0 = 2 * wy / sh - 1, Y1 = 2 * (wy + wh) / sh - 1;
    float u0 = gx0 / SRC_W, u1 = gx1 / SRC_W, v0 = (SRC_H - gy1) / SRC_H, v1 = (SRC_H - gy0) / SRC_H;
    float v[12] = { X0, Y0, X1, Y0, X1, Y1, X1, Y1, X0, Y1, X0, Y0 };
    float t[12] = { u0, v0, u1, v0, u1, v1, u1, v1, u0, v1, u0, v0 };
    gl.VertexPointer(2, GL_FLOAT, 0, v);
    gl.TexCoordPointer(2, GL_FLOAT, 0, t);
    gl.DrawArrays(GL_TRIANGLES, 0, 6);
}

static void draw_life(int X, int Y, int W, int H, const float zr[4], int sw, int sh);

/* barra "mini": piezas de la barra arriba y vida sobre la cabeza.
 * (X, Y, W, H): zona de juego en la ventana (Y desde abajo); zr: trozo de la textura que se ve en ella */
static void draw_mini_hud(int X, int Y, int W, int H, const float zr[4], int sw, int sh, int life) {
    if (OV.broken) return;
    if (!OV.prog && !build_ov()) { OV.broken = 1; return; }
    measure_backdrop();
    float s = W / (float)SRC_W * 0.8f;          /* las piezas, un poco más pequeñas que en la barra */
    float m = 5 * s;
    gl.Enable(GL_BLEND);
    gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl.UseProgram(OV.prog);
    gl.Uniform1i(OV.tex, 0);
    gl.Uniform2f(OV.src, SRC_W, SRC_H);
    gl.Uniform3f(OV.bk, bk_rgb[0], bk_rgb[1], bk_rgb[2]);
    gl.Uniform1f(OV.okbk, bk_ok ? 1.0f : 0.0f);
    gl.UniformMatrix4fv(OV.cm, 1, 0, cmat);
    gl.Uniform4f(OV.co, coff[0], coff[1], coff[2], coff[3]);
    gl.BindTexture(GL_TEXTURE_2D, LD32(G_FBO_TEX));
    /* misiones (texto a partir de x = 70) arriba a la izquierda; arma especial y munición (x 490..700)
     * arriba a la derecha. La caja de vida de la izquierda (x 0..68) no: va la barra sobre la cabeza. */
    float top = Y + H - m;
    draw_piece(68, 376, 470, 450, X + m, top - 74 * s, s, sw, sh);
    draw_piece(490, 376, 698, 450, X + W - m - 208 * s, top - 74 * s, s, sw, sh);
    gl.UseProgram(0);
    gl.Disable(GL_BLEND);

    if (life) draw_life(X, Y, W, H, zr, sw, sh);
}

/* rectángulo de color con transparencia (ventana, y desde abajo) */
static void rect(float x, float y, float w, float h, float r, float g, float b, float a, int sw, int sh) {
    if (w <= 0 || h <= 0 || a <= 0.003f) return;
    float X0 = 2 * x / sw - 1, X1 = 2 * (x + w) / sw - 1, Y0 = 2 * y / sh - 1, Y1 = 2 * (y + h) / sh - 1;
    float v[12] = { X0, Y0, X1, Y0, X1, Y1, X1, Y1, X0, Y1, X0, Y0 };
    static const float t[12] = { 0 };
    gl.VertexPointer(2, GL_FLOAT, 0, v);
    gl.TexCoordPointer(2, GL_FLOAT, 0, t);
    gl.Uniform4f(CO.col, r, g, b, a > 1 ? 1 : a);
    gl.DrawArrays(GL_TRIANGLES, 0, 6);
}

/* Vida sobre la cabeza: 5 rayas verticales rojas con borde negro, como la caja de vida de la barra original.
 * Al perder una raya se pone blanca y se desvanece; al recuperarla aparece en blanco y pasa a rojo.
 * Con la vida llena (y las animaciones acabadas) el indicador se desvanece y no se ve. */
#define LIFE_N 5
static void draw_life(int X, int Y, int W, int H, const float zr[4], int sw, int sh) {
    static float t[LIFE_N], all = 0, full_for = 10;
    static int on[LIFE_N], init;
    static double last;
    double now = now_s();
    float dt = last ? (float)(now - last) : 0.016f;
    last = now;
    if (dt > 0.1f) dt = 0.1f;
    float hx, hy;
    float life = nah_player_life(&hx, &hy);
    if (life < 0) { all = 0; init = 0; return; }
    if (!init) { init = 1; for (int i = 0; i < LIFE_N; i++) { on[i] = life >= i + 0.5f; t[i] = 10; } }
    int busy = 0, full = 1;
    for (int i = 0; i < LIFE_N; i++) {
        int o = life > i + 0.01f;   /* raya con algo de vida */
        if (o != on[i]) { on[i] = o; t[i] = 0; }
        else t[i] += dt;
        if (t[i] < 0.45f) busy = 1;
        if (life < i + 0.99f) full = 0;
    }
    if (!full || busy) full_for = 0; else full_for += dt;
    /* aparece rápido; se va medio segundo después de llenarse */
    if (full_for < 0.5f) all += dt * 8; else all -= dt * 3;
    if (all > 1) all = 1;
    if (all <= 0) { all = 0; return; }
    if (CO.broken) return;
    if (!CO.prog && !build_col()) { CO.broken = 1; return; }

    /* coordenadas del juego -> ventana */
    float u = (hx - zr[0]) / zr[2], v = ((SRC_H - hy) - zr[1]) / zr[3];
    if (u < -0.1f || u > 1.1f || v < -0.1f || v > 1.2f) return;
    float zoom = SRC_W / zr[2];
    float bs = W / (float)SRC_W * (zoom > 1.6f ? 1.6f : zoom);
    float o = bs < 2 ? 2 : (float)(int)(bs + 0.5f);          /* borde negro: 1 píxel del juego */
    float rw = (float)(int)(3 * bs + 0.5f), rh = (float)(int)(9 * bs + 0.5f), gap = (float)(int)(2 * bs + 0.5f);
    if (rw < 3) rw = 3;
    if (rh < 8) rh = 8;
    if (gap < 2) gap = 2;
    float tw = LIFE_N * rw + (LIFE_N - 1) * gap;
    float bx = (float)(int)(X + u * W - tw / 2), by = (float)(int)(Y + v * H + 5 * bs);
    if (by + rh + o > Y + H) by = Y + H - rh - o;

    gl.Enable(GL_BLEND);
    gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl.UseProgram(CO.prog);
    for (int i = 0; i < LIFE_N; i++) {
        float x = bx + i * (rw + gap);
        rect(x - o, by - o, rw + 2 * o, rh + 2 * o, 0, 0, 0, 0.9f * all, sw, sh);      /* borde */
        rect(x, by, rw, rh, 0.18f, 0.02f, 0.05f, 0.85f * all, sw, sh);                  /* hueco vacío */
        /* raya: blanca al cambiar; al perderla se desvanece, al recuperarla pasa de blanco a rojo */
        float a, w;
        if (on[i]) { a = t[i] < 0.08f ? t[i] / 0.08f : 1; w = t[i] < 0.08f ? 1 : 1 - (t[i] - 0.08f) / 0.3f; }
        else { a = 1 - t[i] / 0.35f; w = 1; }
        if (w < 0) w = 0;
        if (a <= 0) continue;
        float fr = life - i;                       /* raya a medias (dificultad fácil: medio punto de daño) */
        float hh = on[i] ? rh * (fr >= 1 ? 1 : fr < 0.5f ? 0.5f : fr) : rh;
        hh = (float)(int)(hh + 0.5f);
        float r = 0.87f + 0.13f * w, g = 0.07f + 0.93f * w, b = 0.12f + 0.88f * w;
        rect(x, by, rw, hh, r, g, b, a * all, sw, sh);
    }
    gl.UseProgram(0);
    gl.Disable(GL_BLEND);
}

static void draw_filtered(void) {
    static double last_t;
    double t_now = now_s();
    float dt = last_t ? (float)(t_now - last_t) : 0.016f;
    last_t = t_now;
    float zr[4] = { 0, 0, SRC_W, SRC_H }, hb = 0;
    int keep = nah_hud_keep(zr, &hb);           /* pausa / menú de muerte: misma barra que jugando */
    int act = nah_zoom_update(dt, zr, &hb);
    int view = act || keep;
    int hud = view ? nah_hud_mode() : 0;
    /* con vista propia hace falta dibujar aunque el filtro sea el del juego: suavizado sigue igual y píxel
     * duro pasa a nítido (con zoom la escala ya no es entera y el píxel duro quedaría desigual) */
    int m = mode >= 0 ? mode : !view ? -1 : base_mode == 1 ? 2 : 0;
    if (view && m == 1) m = 2;
    /* con zoom, el suavizado emborrona (amplía el difuminado del bilineal): se pasa a nítido, que mantiene
     * los píxeles del juego definidos con el borde justo de un píxel de pantalla */
    if (act && m == 0 && zr[2] < SRC_W - 1) m = 2;
    if (m < 0 || P[m].broken) return;
    if (!P[m].prog && !build(m)) { P[m].broken = 1; rt_log("filtros: se deja la imagen del juego"); return; }
    int w = (int)LD32(G_DRAW_X_SIZE), h = (int)LD32(G_DRAW_Y_SIZE);
    int x = (int)LD32(G_DRAW_X_OFF), y = (int)LD32(G_DRAW_Y_OFF);
    int sw = 0, sh = 0;
    SDL_Window *win = (SDL_Window *)LD64(0xdaf6f0ull);
    if (win) nah_drawable_size(win, &sw, &sh);
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;

    GLboolean blend = gl.IsEnabled(GL_BLEND), scis = gl.IsEnabled(GL_SCISSOR_TEST);
    GLfloat clear[4];
    GLint box[4], bsrc = GL_SRC_ALPHA, bdst = GL_ONE_MINUS_SRC_ALPHA;
    gl.GetIntegerv(GL_BLEND_SRC, &bsrc);
    gl.GetIntegerv(GL_BLEND_DST, &bdst);
    gl.GetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    gl.GetIntegerv(GL_SCISSOR_BOX, box);
    if (blend) gl.Disable(GL_BLEND);
    if (scis) gl.Disable(GL_SCISSOR_TEST);

    /* sin barra: la zona de juego (700x375) ocupa todo lo que pueda de la pantalla, con el mismo aspecto
     * (o estirada, si el juego ya estiraba la imagen a toda la pantalla) */
    if (view && hud != 0) {
        float ga = (float)w / h, na = SRC_W / (SRC_H - 75.0f);
        int stretched = ga > 1.6f * 1.03f || ga < 1.5f;   /* 700/450 = 1,556 */
        if (stretched && w >= sw - 2) { x = 0; w = sw; y = 0; h = sh; }
        else {
            int nw = sw, nh = (int)(sw / na + 0.5f);
            if (nh > sh) { nh = sh; nw = (int)(sh * na + 0.5f); }
            x = (sw - nw) / 2; y = (sh - nh) / 2; w = nw; h = nh;
        }
        gl.ClearColor(0, 0, 0, 1);
        gl.Clear(GL_COLOR_BUFFER_BIT);
    }

    /* rectángulo en coordenadas de GL (y hacia arriba) */
    int gy = sh - (y + h);
    float x0 = 2.0f * x / sw - 1, x1 = 2.0f * (x + w) / sw - 1;
    float yt = 1 - 2.0f * y / sh, yb = 1 - 2.0f * (y + h) / sh;
    static float v[12], t[12] = { 0, 0, 1, 0, 1, 1, 1, 1, 0, 1, 0, 0 };
    float vv[12] = { x0, yb, x1, yb, x1, yt, x1, yt, x0, yt, x0, yb };
    memcpy(v, vv, sizeof v);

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
    gl.Uniform2f(P[m].org, (float)x, (float)gy);
    gl.UniformMatrix4fv(P[m].cm, 1, 0, cmat);
    gl.Uniform4f(P[m].co, coff[0], coff[1], coff[2], coff[3]);
    gl.Uniform4f(P[m].zr, zr[0], zr[1], zr[2], zr[3]);
    gl.Uniform1f(P[m].hb, hb);
    gl.BindTexture(GL_TEXTURE_2D, LD32(G_FBO_TEX));
    gl.DrawArrays(GL_TRIANGLES, 0, 6);
    gl.UseProgram(0);

    if (view && hud == 1) draw_mini_hud(x, gy, w, h, zr, sw, sh, act);

    /* estado como lo dejó el juego al final de platform_swap_buffers */
    int bt = (int)LD32(G_BOUND_TEX);
    gl.BindTexture(GL_TEXTURE_2D, bt == -1 ? 0 : (GLuint)bt);
    gl.EnableClientState(GL_COLOR_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE1);
    gl.EnableClientState(GL_TEXTURE_COORD_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE0);
    gl.VertexPointer(4, GL_FLOAT, 0, 0);
    gl.ColorPointer(4, GL_FLOAT, 0, 0);
    gl.TexCoordPointer(4, GL_FLOAT, 0, 0);
    gl.ClearColor(clear[0], clear[1], clear[2], clear[3]);
    gl.Scissor(box[0], box[1], box[2], box[3]);
    gl.BlendFunc((GLenum)bsrc, (GLenum)bdst);
    if (blend) gl.Enable(GL_BLEND); else gl.Disable(GL_BLEND);
    if (scis) gl.Enable(GL_SCISSOR_TEST); else gl.Disable(GL_SCISSOR_TEST);
}


/* ================= línea final de los créditos del juego ("- Ported by Juanmote -") =================
 * La posición la lleva rt/gameplay.c (sube con la última tarjeta). Letra de píxeles propia de 5x9 (con
 * descendentes), cada píxel de la letra = 2 píxeles del juego, en blanco con sombra negra. */
int nah_credits_line(float *y);
#define CR_TEXT "- Ported by Juanmote -"
#define CR_PX 2.0f
static const struct { char ch; const char *rows[9]; } glyphs[] = {
    { '-', { "00000", "00000", "00000", "00000", "11111", "00000", "00000", "00000", "00000" } },
    { 'P', { "11110", "10001", "10001", "11110", "10000", "10000", "10000", "00000", "00000" } },
    { 'J', { "00111", "00010", "00010", "00010", "00010", "10010", "01100", "00000", "00000" } },
    { 'o', { "00000", "00000", "01110", "10001", "10001", "10001", "01110", "00000", "00000" } },
    { 'r', { "00000", "00000", "10110", "11001", "10000", "10000", "10000", "00000", "00000" } },
    { 't', { "01000", "01000", "11100", "01000", "01000", "01001", "00110", "00000", "00000" } },
    { 'e', { "00000", "00000", "01110", "10001", "11111", "10000", "01110", "00000", "00000" } },
    { 'd', { "00001", "00001", "01101", "10011", "10001", "10011", "01101", "00000", "00000" } },
    { 'b', { "10000", "10000", "10110", "11001", "10001", "11001", "10110", "00000", "00000" } },
    { 'y', { "00000", "00000", "10001", "10001", "10001", "10011", "01101", "00001", "01110" } },
    { 'u', { "00000", "00000", "10001", "10001", "10001", "10011", "01101", "00000", "00000" } },
    { 'a', { "00000", "00000", "01110", "00001", "01111", "10001", "01111", "00000", "00000" } },
    { 'n', { "00000", "00000", "10110", "11001", "10001", "10001", "10001", "00000", "00000" } },
    { 'm', { "00000", "00000", "11010", "10101", "10101", "10001", "10001", "00000", "00000" } },
};
#define CR_MAXQ 1200
static float crv[CR_MAXQ * 12], crt[CR_MAXQ * 12];
static int cr_quads(float gx, float gy, float X, float Yt, float sx, float sy, int sh, int sw, float off) {
    int q = 0;
    const char *t = CR_TEXT;
    for (int i = 0; t[i]; i++, gx += 6 * CR_PX) {
        int g = -1;
        for (unsigned k = 0; k < sizeof glyphs / sizeof glyphs[0]; k++) if (glyphs[k].ch == t[i]) g = (int)k;
        if (g < 0) continue;
        for (int r = 0; r < 9; r++) for (int col = 0; col < 5; col++) {
            if (glyphs[g].rows[r][col] != '1' || q >= CR_MAXQ) continue;
            float x0 = X + (gx + col * CR_PX) * sx + off, y0 = Yt + (gy + r * CR_PX) * sy + off;   /* y desde arriba */
            float x1 = x0 + CR_PX * sx, y1 = y0 + CR_PX * sy;
            float X0 = 2 * x0 / sw - 1, X1 = 2 * x1 / sw - 1, Y0 = 1 - 2 * y1 / sh, Y1 = 1 - 2 * y0 / sh;
            float v[12] = { X0, Y0, X1, Y0, X1, Y1, X1, Y1, X0, Y1, X0, Y0 };
            memcpy(crv + 12 * q, v, sizeof v);
            q++;
        }
    }
    return q;
}
static void draw_credits_line(void) {
    float gy;
    if (!nah_credits_line(&gy)) return;
    if (CO.broken) return;
    if (!gl_loaded && !(gl_loaded = load_gl())) return;
    if (!CO.prog && !build_col()) { CO.broken = 1; return; }
    int w = (int)LD32(G_DRAW_X_SIZE), h = (int)LD32(G_DRAW_Y_SIZE);
    int x = (int)LD32(G_DRAW_X_OFF), y = (int)LD32(G_DRAW_Y_OFF);
    int sw = 0, sh = 0;
    SDL_Window *win = (SDL_Window *)LD64(0xdaf6f0ull);
    if (win) nah_drawable_size(win, &sw, &sh);
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
    float sx = w / (float)SRC_W, sy = h / (float)SRC_H;
    float tw = (float)(strlen(CR_TEXT) * 6 - 1) * CR_PX;
    float gx = (SRC_W - tw) / 2;
    static int logged;
    if (!logged++) rt_log("créditos: dibujando la línea final");

    GLboolean blend = gl.IsEnabled(GL_BLEND), scis = gl.IsEnabled(GL_SCISSOR_TEST);
    GLint bsrc = GL_SRC_ALPHA, bdst = GL_ONE_MINUS_SRC_ALPHA;
    gl.GetIntegerv(GL_BLEND_SRC, &bsrc);
    gl.GetIntegerv(GL_BLEND_DST, &bdst);
    if (scis) gl.Disable(GL_SCISSOR_TEST);
    gl.Enable(GL_BLEND);
    gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    gl.DisableClientState(GL_COLOR_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE1);
    gl.DisableClientState(GL_TEXTURE_COORD_ARRAY);
    gl.ClientActiveTexture(GL_TEXTURE0);
    gl.EnableClientState(GL_VERTEX_ARRAY);
    gl.EnableClientState(GL_TEXTURE_COORD_ARRAY);
    gl.UseProgram(CO.prog);
    float sh_off = sx < 1.5f ? 1.0f : (float)(int)(sx + 0.5f);   /* sombra: 1 píxel del juego */
    for (int pass = 0; pass < 2; pass++) {
        int q = cr_quads(gx, gy, (float)x, (float)y, sx, sy, sh, sw, pass ? 0 : sh_off);
        if (!q) break;
        gl.VertexPointer(2, GL_FLOAT, 0, crv);
        gl.TexCoordPointer(2, GL_FLOAT, 0, crt);
        if (pass) gl.Uniform4f(CO.col, 1, 1, 1, 1); else gl.Uniform4f(CO.col, 0, 0, 0, 0.85f);
        gl.DrawArrays(GL_TRIANGLES, 0, 6 * q);
    }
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
    gl.BlendFunc((GLenum)bsrc, (GLenum)bdst);
    if (blend) gl.Enable(GL_BLEND); else gl.Disable(GL_BLEND);
    if (scis) gl.Enable(GL_SCISSOR_TEST);
}

/* ================= captura de pantalla (botón L3 / L1) =================
 * Se lee la pantalla tal cual se ve (con filtros), se guarda en PNG en Capturas/ dentro de la carpeta del
 * juego (en un hilo) y se avisa a Java (galería y aviso en pantalla). */
#include <zlib.h>
static unsigned char *ss_buf;
static int ss_w, ss_h;
static volatile int ss_busy;

static void put32(unsigned char *p, unsigned v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void png_chunk(FILE *f, const char *type, const unsigned char *d, unsigned n) {
    unsigned char h[8];
    put32(h, n); memcpy(h + 4, type, 4);
    fwrite(h, 8, 1, f);
    if (n) fwrite(d, n, 1, f);
    unsigned long crc = crc32(0, (const unsigned char *)type, 4);
    if (n) crc = crc32(crc, d, n);
    put32(h, (unsigned)crc);
    fwrite(h, 4, 1, f);
}

static void notify_shot(const char *path) {
#ifdef __ANDROID__
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    if (!env) return;
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!act) return;
    jclass k = (*env)->GetObjectClass(env, act);
    jmethodID mid = (*env)->GetStaticMethodID(env, k, "screenshot", "(Ljava/lang/String;)V");
    if (mid) {
        jstring s = (*env)->NewStringUTF(env, path);
        (*env)->CallStaticVoidMethod(env, k, mid, s);
        (*env)->DeleteLocalRef(env, s);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    (*env)->DeleteLocalRef(env, k);
    (*env)->DeleteLocalRef(env, act);
#else
    (void)path;
#endif
}

static void *write_screenshot(void *arg) {
    (void)arg;
    int w = ss_w, h = ss_h;
    size_t rl = (size_t)w * 3 + 1;
    unsigned char *raw = malloc(rl * h);
    if (raw) {
        for (int yy = 0; yy < h; yy++) {    /* GL lee de abajo arriba */
            unsigned char *o = raw + rl * yy, *in = ss_buf + (size_t)w * 4 * (h - 1 - yy);
            o[0] = 0;
            for (int xx = 0; xx < w; xx++) { o[1 + xx * 3] = in[xx * 4]; o[2 + xx * 3] = in[xx * 4 + 1]; o[3 + xx * 3] = in[xx * 4 + 2]; }
        }
        uLongf zl = compressBound(rl * h);
        unsigned char *z = malloc(zl);
        if (z && compress2(z, &zl, raw, rl * h, 6) == Z_OK) {
            mkdir("Capturas", 0777);
            time_t now = time(NULL);
            struct tm tm;
            localtime_r(&now, &tm);
            char path[256];
            snprintf(path, sizeof path, "Capturas/NotAHero_%04d%02d%02d_%02d%02d%02d.png",
                     tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
            FILE *f = fopen(path, "wb");
            if (f) {
                static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
                fwrite(sig, 8, 1, f);
                unsigned char ih[13];
                put32(ih, w); put32(ih + 4, h);
                ih[8] = 8; ih[9] = 2; ih[10] = ih[11] = ih[12] = 0;
                png_chunk(f, "IHDR", ih, 13);
                png_chunk(f, "IDAT", z, (unsigned)zl);
                png_chunk(f, "IEND", NULL, 0);
                fclose(f);
                char full[1024], cwd[768];
                if (getcwd(cwd, sizeof cwd)) snprintf(full, sizeof full, "%s/%s", cwd, path);
                else snprintf(full, sizeof full, "%s", path);
                rt_log("captura: %s (%dx%d)", full, w, h);
                notify_shot(full);
            } else rt_log("captura: no puedo escribir %s", path);
        }
        free(z);
        free(raw);
    }
    ss_busy = 0;
    return NULL;
}

static void maybe_screenshot(void) {
    nah_shot_poll();
    if (!nah_shot_take() || ss_busy) return;
    if (!gl_loaded && !(gl_loaded = load_gl())) return;
    int sw = 0, sh = 0;
    SDL_Window *win = (SDL_Window *)LD64(0xdaf6f0ull);
    if (win) nah_drawable_size(win, &sw, &sh);
    if (sw <= 0 || sh <= 0) return;
    free(ss_buf);
    ss_buf = malloc((size_t)sw * sh * 4);
    if (!ss_buf) return;
    ss_w = sw; ss_h = sh;
    gl.ReadPixels(0, 0, sw, sh, GL_RGBA, GL_UNSIGNED_BYTE, ss_buf);
    ss_busy = 1;
    pthread_t th;
    if (pthread_create(&th, NULL, write_screenshot, NULL) == 0) pthread_detach(th); else ss_busy = 0;
}

/* ================= ayuda al planificador (Android 13+) =================
 * APerformanceHint: se le dice a Android cuánto tarda cada fotograma (trabajo del hilo del juego entre dos
 * cambios de búfer) frente al objetivo de 16,6 ms, y sube la frecuencia o pasa el hilo a núcleos grandes antes
 * de que se pierdan fotogramas. Sin esto, en consolas con menos margen (Retroid Pocket Classic) había bajones
 * momentáneos aunque la media iba sobrada. */
#include <dlfcn.h>
#include <unistd.h>
#include <sys/syscall.h>
static void *ph_sess;
static int (*ph_report)(void *, int64_t);
static double ph_t0;
static void perf_hint_begin(void) {
    static int tried;
    if (tried) return;
    tried = 1;
    void *(*getm)(void) = (void *(*)(void))dlsym(RTLD_DEFAULT, "APerformance_getManager");
    void *(*create)(void *, const int32_t *, size_t, int64_t) =
        (void *(*)(void *, const int32_t *, size_t, int64_t))dlsym(RTLD_DEFAULT, "APerformance_createSession");
    ph_report = (int (*)(void *, int64_t))dlsym(RTLD_DEFAULT, "APerformance_reportActualWorkDuration");
    if (!getm || !create || !ph_report) { rt_log("rendimiento: sin APerformanceHint (Android < 13)"); return; }
    void *m = getm();
    int32_t tid = (int32_t)syscall(SYS_gettid);
    ph_sess = m ? create(m, &tid, 1, 16666667) : NULL;
    rt_log("rendimiento: APerformanceHint %s", ph_sess ? "activo" : "no disponible");
}
static void perf_hint_frame_end(void) {
    double t = now_s();
    if (ph_sess && ph_t0 > 0) {
        double d = t - ph_t0;
        if (d > 0 && d < 1) ph_report(ph_sess, (int64_t)(d * 1e9));
    }
}

/* SDL_GL_SwapWindow del juego */
void nah_frame_tick(void);   /* perf.c: fotogramas lentos en partida */
void X_SDL_GL_SwapWindow(Cpu *c) {
    SDL_Window *w = (SDL_Window *)c->r[7];
    read_options();
    nah_frame_tick();
    /* registro de los cambios de pantalla (para saber qué índice es cada una) */
    static int last_frame = -2;
    int fi = nah_frame_index();
    if (fi != last_frame) { rt_log("pantalla %d%s", fi, (fi == 3 || fi == 22) ? " (partida)" : ""); last_frame = fi; }
    perf_hint_begin();
    draw_filtered();
    draw_credits_line();
    maybe_screenshot();
    perf_hint_frame_end();
    SDL_GL_SwapWindow(w);
    ph_t0 = now_s();   /* el trabajo del siguiente fotograma empieza al volver del cambio de búfer */
}
