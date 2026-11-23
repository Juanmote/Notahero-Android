/* Skins: colores propios para cada personaje jugable.
 *
 * Los dibujos de los personajes van dentro de Assets.dat (imágenes internas). Cada personaje es un objeto con
 * sus propias imágenes (constructores Player3_269 Steve, PLAYERSHOTGUN2_270 Cletus, PLAYERMINIGUN2_271 Jesus,
 * PlayerAgent2_272 Clive, Samantha2_277, FistOfJustice3_274 Ronald, RacistJeff3_273 Mike, Tyrone3_275 Stanley,
 * Kimmy3_276, Player2_463 Bunny Lord, y sus copias de otras pantallas). skins_ids.h tiene los ids de imagen que
 * son solo de ese personaje (sacados de las llamadas a get_internal_image_direct de esos constructores).
 *
 * El editor del launcher guarda en <carpeta de la app>/skins.txt una línea por personaje:
 *     STEVE b1af9b=ff0000 515723=2040a0 ...
 * (color original = color nuevo). Image::load (0x614000) está envuelta: después de descomprimir una imagen de
 * un personaje con skin se cambian sus píxeles antes de subirla a la GPU. Cada píxel toma el cambio del color
 * original más parecido (diferencia máxima de 24 por canal) y conserva su diferencia con él (sombras y brillos). */
#include "shim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "skins_ids.h"

void rt_log(const char *fmt, ...);
void F_614000_orig(Cpu *c);

#define NIMG 20805
#define MAXMAP 12
#define TOL 24
typedef struct { int n; unsigned char src[MAXMAP][3], dst[MAXMAP][3]; } Skin;
static Skin skin[SKIN_NCHARS];
static unsigned char owner[NIMG];   /* 0 = nadie; 1..N = personaje con skin */
static int ready;
static unsigned long recolored;

static int hexcol(const char *s, unsigned char out[3]) {
    unsigned v;
    if (sscanf(s, "%6x", &v) != 1) return 0;
    out[0] = v >> 16; out[1] = v >> 8; out[2] = v;
    return 1;
}
static void load_skins(void) {
    ready = 1;
    const char *dir = getenv("NAH_APPDIR");
    if (!dir) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/skins.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1024];
    int chars = 0;
    while (fgets(line, sizeof line, f)) {
        char *tok = strtok(line, " \t\r\n");
        if (!tok) continue;
        int ci = -1;
        for (int i = 0; i < SKIN_NCHARS; i++) if (!strcmp(tok, skin_char_id[i])) ci = i;
        if (ci < 0) continue;
        Skin *s = &skin[ci];
        while ((tok = strtok(NULL, " \t\r\n")) && s->n < MAXMAP) {
            char *eq = strchr(tok, '=');
            if (!eq) continue;
            unsigned char a[3], b[3];
            if (!hexcol(tok, a) || !hexcol(eq + 1, b)) continue;
            if (!memcmp(a, b, 3)) continue;
            memcpy(s->src[s->n], a, 3); memcpy(s->dst[s->n], b, 3); s->n++;
        }
        if (s->n) {
            chars++;
            for (int k = 0; k < skin_nids[ci]; k++) if (skin_ids[ci][k] < NIMG) owner[skin_ids[ci][k]] = (unsigned char)(ci + 1);
            rt_log("skins: %s con %d colores cambiados", skin_char_id[ci], s->n);
        }
    }
    fclose(f);
    if (!chars) rt_log("skins: ninguna (colores originales)");
}

static inline int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void recolor(const Skin *s, unsigned char *p, int npx) {
    for (int i = 0; i < npx; i++, p += 4) {
        if (!p[3]) continue;
        int best = -1, bd = TOL + 1;
        for (int k = 0; k < s->n; k++) {
            int d0 = abs(p[0] - s->src[k][0]), d1 = abs(p[1] - s->src[k][1]), d2 = abs(p[2] - s->src[k][2]);
            int d = d0 > d1 ? d0 : d1; if (d2 > d) d = d2;
            if (d < bd) { bd = d; best = k; }
        }
        if (best < 0) continue;
        for (int ch = 0; ch < 3; ch++) p[ch] = (unsigned char)clamp8(s->dst[best][ch] + (p[ch] - s->src[best][ch]));
    }
}

/* Image::load(Image *this) */
void WR_image_load(Cpu *c) {
    uint64_t im = c->r[7];
    if (!ready) load_skins();
    /* solo si de verdad se carga ahora (si ya tenía datos o textura, Image::load no hace nada) */
    int fresh = im && !LD32(im + 0x10) && !LD64(im + 0x18);
    c->r[4] -= 8; ST64(c->r[4], 0);
    F_614000_orig(c);
    if (fresh) {
        unsigned id = LD16(im);
        unsigned flags = LD16(im + 2);
        if (!(flags & 2) && id < NIMG && owner[id]) {
            uint64_t data = LD64(im + 0x18);
            int w = (int16_t)LD16(im + 0xc), h = (int16_t)LD16(im + 0xe);
            if (data && w > 0 && h > 0 && w <= 4096 && h <= 4096) {
                recolor(&skin[owner[id] - 1], (unsigned char *)(uintptr_t)data, w * h);
                if (!recolored++) rt_log("skins: aplicando colores (primera imagen %u)", id);
            }
        }
    }
    c->r[4] += 8;
}
