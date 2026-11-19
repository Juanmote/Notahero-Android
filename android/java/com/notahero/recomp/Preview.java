package com.notahero.recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.BufferedInputStream;

/* Vista previa de los filtros y colores del launcher.
 * Hace en Java lo mismo que el shader del juego (rt/filters.c) sobre un trozo ampliado de una captura:
 * la última que guardó el juego al jugar (captura_juego.rgba) o, si no hay, el fondo del launcher. */
public class Preview {
    static final int SRC_W = 700, SRC_H = 450;
    private int[] src;          /* 700x450 ARGB */
    boolean fromGame;

    /* carga la captura del juego (cabecera "NAHS", ancho, alto y RGBA de abajo arriba) */
    void load(Context c) {
        src = null;
        fromGame = false;
        File f = new File(c.getExternalFilesDir(null), "captura_juego.rgba");
        if (f.isFile()) {
            try {
                DataInputStream in = new DataInputStream(new BufferedInputStream(new FileInputStream(f), 65536));
                byte[] h = new byte[12];
                in.readFully(h);
                int w = le(h, 4), hh = le(h, 8);
                if (le(h, 0) == 0x5348414e && w == SRC_W && hh == SRC_H) {
                    byte[] px = new byte[w * hh * 4];
                    in.readFully(px);
                    int[] out = new int[w * hh];
                    for (int y = 0; y < hh; y++) {
                        int row = (hh - 1 - y) * w * 4; /* GL guarda las filas de abajo arriba */
                        for (int x = 0; x < w; x++) {
                            int i = row + x * 4;
                            out[y * w + x] = 0xff000000 | ((px[i] & 255) << 16) | ((px[i + 1] & 255) << 8) | (px[i + 2] & 255);
                        }
                    }
                    src = out;
                    fromGame = true;
                }
                in.close();
            } catch (Exception e) { src = null; }
        }
        if (src == null) {
            /* sin captura: el fondo del launcher reducido a 700x450 */
            int id = c.getResources().getIdentifier("wp_169", "drawable", c.getPackageName());
            Bitmap b = id != 0 ? BitmapFactory.decodeResource(c.getResources(), id) : null;
            if (b != null) {
                Bitmap s = Bitmap.createScaledBitmap(b, SRC_W, SRC_H, true);
                src = new int[SRC_W * SRC_H];
                s.getPixels(src, 0, SRC_W, 0, 0, SRC_W, SRC_H);
            } else {
                src = new int[SRC_W * SRC_H];
                for (int i = 0; i < src.length; i++) src[i] = 0xff000000 | ((i % SRC_W) * 255 / SRC_W) << 16 | ((i / SRC_W) * 255 / SRC_H) << 8 | 160;
            }
        }
    }

    private static int le(byte[] b, int o) {
        return (b[o] & 255) | (b[o + 1] & 255) << 8 | (b[o + 2] & 255) << 16 | (b[o + 3] & 255) << 24;
    }

    /* ---- muestreo (canales en 0..1) ---- */
    private int cx0, cy0, cw, ch;   /* trozo de la captura que se amplía */
    private final float[] tmp = new float[3];

    private void T(float x, float y, float[] o) {
        int ix = Math.max(0, Math.min(cw - 1, (int) Math.floor(x))), iy = Math.max(0, Math.min(ch - 1, (int) Math.floor(y)));
        int p = src[(cy0 + iy) * SRC_W + cx0 + ix];
        o[0] = ((p >> 16) & 255) / 255f; o[1] = ((p >> 8) & 255) / 255f; o[2] = (p & 255) / 255f;
    }

    private final float[] a = new float[3], b = new float[3], c2 = new float[3], d = new float[3];

    private void bil(float px, float py, float[] o) {
        px -= 0.5f; py -= 0.5f;
        float ix = (float) Math.floor(px), iy = (float) Math.floor(py), fx = px - ix, fy = py - iy;
        T(ix + 0.5f, iy + 0.5f, a); T(ix + 1.5f, iy + 0.5f, b); T(ix + 0.5f, iy + 1.5f, c2); T(ix + 1.5f, iy + 1.5f, d);
        for (int k = 0; k < 3; k++) {
            float top = a[k] + (b[k] - a[k]) * fx, bot = c2[k] + (d[k] - c2[k]) * fx;
            o[k] = top + (bot - top) * fy;
        }
    }

    private void sharp(float px, float py, float sc, float[] o) {
        float ix = (float) Math.floor(px), iy = (float) Math.floor(py);
        float fx = clamp((px - ix - 0.5f) * sc + 0.5f), fy = clamp((py - iy - 0.5f) * sc + 0.5f);
        bil(ix + fx, iy + fy, o);
    }

    private static float clamp(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
    private static float smooth(float e0, float e1, float x) { float t = clamp((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }

    /* matriz de color igual que make_color() de rt/filters.c: m[fila][columna] y desplazamiento */
    static float[] colorMatrix(String pal, int bright) {
        float[][] m = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
        float off = 0, lr = 0.299f, lg = 0.587f, lb = 0.114f;
        if (pal.equals("vivos")) {
            float s = 1.35f, k = 1.08f;
            for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++)
                m[r][c] = ((c == 0 ? lr : c == 1 ? lg : lb) * (1 - s) + (r == c ? s : 0)) * k;
            off = -0.04f;
        } else if (pal.equals("calidos")) { m[0][0] = 1.08f; m[2][2] = 0.84f; off = 0.01f; }
        else if (pal.equals("frios")) { m[0][0] = 0.88f; m[2][2] = 1.1f; }
        else if (pal.equals("sepia")) m = new float[][] { { .393f, .769f, .189f }, { .349f, .686f, .168f }, { .272f, .534f, .131f } };
        else if (pal.equals("bn")) for (int r = 0; r < 3; r++) { m[r][0] = lr; m[r][1] = lg; m[r][2] = lb; }
        float br = 1 + bright / 100f;
        float[] out = new float[12];
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) out[r * 4 + c] = m[r][c] * br; out[r * 4 + 3] = off; }
        return out;
    }

    static final float[][] GB = { { 0.06f, 0.22f, 0.06f }, { 0.19f, 0.38f, 0.19f }, { 0.55f, 0.67f, 0.06f }, { 0.61f, 0.74f, 0.06f } };

    /* imagen de w x h con el filtro aplicado a un trozo de la captura ampliado x3 */
    Bitmap render(int w, int h, String filter, String pal, int bright) {
        if (src == null || w <= 0 || h <= 0) return null;
        final int Z = 3;
        cw = Math.min(SRC_W, (w + Z - 1) / Z); ch = Math.min(SRC_H, (h + Z - 1) / Z);
        /* centrado un poco por debajo de la mitad, donde suelen estar los personajes */
        cx0 = (SRC_W - cw) / 2; cy0 = Math.max(0, Math.min(SRC_H - ch, (int) (SRC_H * 0.58f) - ch / 2));
        int mode = filter.equals("sharp") ? 1 : filter.equals("nitido") ? 2 : filter.equals("scan") ? 3 : filter.equals("crt") ? 4 : filter.equals("lcd") ? 5 : 0;
        float[] cm = colorMatrix(pal, bright);
        boolean gb = pal.equals("gb");
        float sc = (float) w / cw;
        sc = Math.max(1, (float) Math.floor(sc));
        int[] out = new int[w * h];
        float[] col = tmp;
        for (int oy = 0; oy < h; oy++) {
            for (int ox = 0; ox < w; ox++) {
                float qx = (ox + 0.5f) / w, qy = (oy + 0.5f) / h;
                if (mode == 4) {
                    float ccx = qx * 2 - 1, ccy = qy * 2 - 1;
                    float nx = ccx * (1 + ccy * ccy * 0.035f), ny = ccy * (1 + ccx * ccx * 0.05f);
                    qx = nx * 0.5f + 0.5f; qy = ny * 0.5f + 0.5f;
                    if (qx < 0 || qx > 1 || qy < 0 || qy > 1) { out[oy * w + ox] = 0xff000000; continue; }
                }
                float px = qx * cw, py = qy * ch;
                if (mode == 0) bil(px, py, col);
                else if (mode == 1) T((float) Math.floor(px) + 0.5f, (float) Math.floor(py) + 0.5f, col);
                else sharp(px, py, sc, col);
                if (mode == 3 || mode == 4) {
                    float fy = py - (float) Math.floor(py) - 0.5f;
                    float lum = col[0] * 0.3f + col[1] * 0.5f + col[2] * 0.2f;
                    float sl = (1 - 0.42f * smooth(0.12f, 0.5f, Math.abs(fy)) * (1 - 0.5f * lum)) * 1.12f;
                    col[0] *= sl; col[1] *= sl; col[2] *= sl;
                }
                if (mode == 4) {
                    int mx = ox % 3;
                    float r = mx == 0 ? 1 : 0.78f, g = mx == 1 ? 1 : 0.78f, bb = mx == 2 ? 1 : 0.78f;
                    float vx = qx * (1 - qx), vy = qy * (1 - qy);
                    float vig = (float) Math.min(1, Math.pow(Math.max(0, vx * vy * 18), 0.18));
                    col[0] *= r * 1.15f * vig; col[1] *= g * 1.15f * vig; col[2] *= bb * 1.15f * vig;
                }
                if (mode == 5) {
                    float gx = Math.abs(px - (float) Math.floor(px) - 0.5f), gy = Math.abs(py - (float) Math.floor(py) - 0.5f);
                    float e = 1 - 0.3f * smooth(0.32f, 0.5f, Math.max(gx, gy));
                    for (int k = 0; k < 3; k++) col[k] = col[k] * e * 1.06f + 0.02f;
                }
                float r = cm[0] * col[0] + cm[1] * col[1] + cm[2] * col[2] + cm[3];
                float g = cm[4] * col[0] + cm[5] * col[1] + cm[6] * col[2] + cm[7];
                float bb = cm[8] * col[0] + cm[9] * col[1] + cm[10] * col[2] + cm[11];
                if (gb) {
                    float l = clamp(r * 0.3f + g * 0.59f + bb * 0.11f);
                    float[] t = GB[l < 0.25f ? 0 : l < 0.5f ? 1 : l < 0.75f ? 2 : 3];
                    r = t[0]; g = t[1]; bb = t[2];
                }
                out[oy * w + ox] = 0xff000000 | (Math.round(clamp(r) * 255) << 16) | (Math.round(clamp(g) * 255) << 8) | Math.round(clamp(bb) * 255);
            }
        }
        return Bitmap.createBitmap(out, w, h, Bitmap.Config.ARGB_8888);
    }
}
