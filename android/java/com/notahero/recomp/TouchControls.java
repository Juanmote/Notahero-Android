package com.notahero.recomp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorMatrix;
import android.graphics.ColorMatrixColorFilter;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;
import android.view.View;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;

/* Controles táctiles dibujados con los gráficos del boceto (res/drawable-nodpi/tc_*).
 * Las posiciones están en coordenadas del boceto (2576x1438) y se escalan a la pantalla:
 * cruceta abajo a la izquierda, botones de acción abajo a la derecha (2x2), RESET y MENU arriba en el centro.
 * Cada botón pulsa el botón del mando que el juego tiene asignado a esa acción (Bin/Profile.ini),
 * y el estado se manda al código nativo, que lo suma al del mando (virtual o físico). */
public class TouchControls extends View {
    /* botones SDL_GameController */
    static final int B_A = 0, B_B = 1, B_X = 2, B_Y = 3, B_BACK = 4, B_GUIDE = 5, B_START = 6, B_LS = 7, B_RS = 8,
        B_LB = 9, B_RB = 10, D_UP = 11, D_DOWN = 12, D_LEFT = 13, D_RIGHT = 14;
    /* botón de Chowdren (1..11, lo que guarda Profile.ini) -> botón SDL */
    static final int[] CHOW_TO_SDL = { -1, B_A, B_B, B_X, B_Y, B_LB, B_RB, B_BACK, B_START, B_LS, B_RS, B_GUIDE };

    static final String[] ACT = { "shoot", "reload", "slide", "throw", "reset", "menu" };
    static final String[] ACT_KEY = { "BTNSHOOT", "BTNRELOAD", "BTNSLIDE", "BTNSPECIAL", "BTNRESTART", "BTNPAUSE" };
    /* valores por defecto del port (rt/gameplay.c los pone en lugar de los del juego): Y, X, B, A, Back, Start */
    static final int[] ACT_DEF = { 4, 3, 2, 1, 7, 8 };
    /* los de serie del juego (mando "X360 Controller"): X, B, A, RB, Back, Start; si el archivo los tiene, el port
     * los cambia por los suyos al jugar */
    static final int[] ACT_GAME = { 3, 2, 1, 6, 7, 8 };
    /* perfil elegido en el launcher: "desbloqueado" usa Bin/Desbloqueado/Profile.INI */
    static String profile = "";
    /* centro y radio de cada círculo, centro de su etiqueta (coordenadas del boceto) */
    /* grupo derecho en cuadrícula: abajo DISPARAR (izq.) y DESLIZAR (der.); encima RECARGAR (sobre disparar) y LANZAR */
    static final float[][] RING = { { 1720, 1090, 262 }, { 1760, 470, 215 }, { 2275, 1070, 232 }, { 2290, 470, 215 },
        { 1143, 198, 146 }, { 1530, 203, 162 } };
    /* centro de la etiqueta de cada botón (MENU no lleva: la palabra va dentro del círculo) */
    static final float[][] LABEL = { { 1720, 1398 }, { 1760, 731 }, { 2275, 1348 }, { 2290, 731 }, { 1143, 388 }, { 1530, 397 } };
    static final int GROUP_RIGHT = 0, GROUP_TOP = 1;
    static final int[] GROUP = { 0, 0, 0, 0, 1, 1 };
    /* cruceta: bitmap cubre (50,120)-(1184,1297); centro de la cruz */
    static final float DP_X0 = 50, DP_Y0 = 120, DP_X1 = 1184, DP_Y1 = 1297, DP_CX = 622, DP_CY = 724;
    static final float ARM = 193; /* medio ancho de cada brazo */

    private final Bitmap dpad, ring;
    private final Bitmap[] label = new Bitmap[6], icon = new Bitmap[6];
    private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG), lit = new Paint(Paint.FILTER_BITMAP_FLAG),
        labelPaint = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final int[] actBtn = new int[6];
    private final File gameDir;
    private float size = 0.5f;
    private int alpha = 150;
    private boolean shown = true;

    /* pantalla: escala y desplazamiento de cada grupo */
    private float u, lx, ly, rx, ry, tx, ty;
    /* qué controla cada dedo: -1 nada, 0..5 botón, 100 cruceta */
    private final int[] owner = new int[16];
    private final float[] px = new float[16], py = new float[16];
    private int mask = 0, dirMask = 0;
    private final boolean[] actDown = new boolean[6];

    public TouchControls(Context c, File gameDir, float size, int alpha) {
        super(c);
        this.gameDir = gameDir;
        this.size = size;
        this.alpha = alpha;
        setFocusable(false);
        setFocusableInTouchMode(false);
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inScaled = false;
        dpad = load(c, "tc_dpad", o);
        ring = load(c, "tc_ring", o);
        for (int i = 0; i < 6; i++) {
            label[i] = null; /* sin leyenda: solo el botón con su icono */
            icon[i] = load(c, "tc_ic_" + ACT[i], o);
        }
        paint.setAlpha(alpha);
        labelPaint.setAlpha(Math.min(255, alpha + 70));
        /* "iluminado": más brillo y un poco de rosa */
        ColorMatrix m = new ColorMatrix(new float[] { 1.5f, 0, 0, 0, 70, 0, 1.3f, 0, 0, 40, 0, 0, 1.5f, 0, 90, 0, 0, 0, 1, 0 });
        lit.setColorFilter(new ColorMatrixColorFilter(m));
        lit.setAlpha(Math.min(255, alpha + 80));
        for (int i = 0; i < owner.length; i++) owner[i] = -1;
        readMapping();
    }

    private static Bitmap load(Context c, String name, BitmapFactory.Options o) {
        int id = c.getResources().getIdentifier(name, "drawable", c.getPackageName());
        return id != 0 ? BitmapFactory.decodeResource(c.getResources(), id, o) : null;
    }

    /* Lee la asignación de botones del juego. Si no hay configuración propia (SETUP=0) usa la de por defecto. */
    void readMapping() {
        int[] m = mapping(gameDir);
        for (int i = 0; i < 6; i++) actBtn[i] = m[i];
    }

    /* botón SDL de cada acción (shoot, reload, slide, throw, reset, menu) */
    static int[] mapping(File gameDir) {
        int[] v = ACT_DEF.clone();
        File f = null;
        String[] names = "desbloqueado".equals(profile)
            ? new String[] { "Bin/Desbloqueado/Profile.INI", "Bin/Desbloqueado/Profile.ini" }
            : new String[] { "Bin/Profile.ini", "Bin/Profile.INI", "bin/profile.ini" };
        for (String n : names) {
            File t = new File(gameDir, n);
            if (t.isFile()) { f = t; break; }
        }
        if (f != null) {
            try {
                BufferedReader r = new BufferedReader(new FileReader(f));
                String line, sec = "";
                boolean setup = false;
                int[] got = new int[6];
                for (int i = 0; i < 6; i++) got[i] = -1;
                while ((line = r.readLine()) != null) {
                    line = line.trim();
                    if (line.startsWith("[")) { sec = line.toUpperCase(); continue; }
                    if (!sec.equals("[SETTINGS]")) continue;
                    int eq = line.indexOf('=');
                    if (eq < 0) continue;
                    String k = line.substring(0, eq).trim().toUpperCase();
                    int val;
                    try { val = (int) Double.parseDouble(line.substring(eq + 1).trim()); } catch (Exception e) { continue; }
                    if (k.equals("SETUP")) setup = val == 1;
                    for (int i = 0; i < 6; i++) if (k.equals(ACT_KEY[i])) got[i] = val;
                }
                r.close();
                boolean game = setup;
                for (int i = 0; i < 6; i++) if (got[i] != ACT_GAME[i]) game = false;
                if (setup && !game) for (int i = 0; i < 6; i++) if (got[i] >= 1 && got[i] <= 11) v[i] = got[i];
            } catch (Exception e) { }
        }
        int[] out = new int[6];
        for (int i = 0; i < 6; i++) out[i] = CHOW_TO_SDL[v[i]];
        return out;
    }

    void setShown(boolean s) {
        if (s == shown) return;
        shown = s;
        if (!s) { for (int i = 0; i < owner.length; i++) owner[i] = -1; update(); }
        else readMapping();
        invalidate();
    }

    boolean isShown2() { return shown; }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        u = h / 1438f * size;
        float m = h * 0.03f;
        /* cruceta: esquina inferior izquierda */
        lx = m - DP_X0 * u;
        ly = h - m - DP_Y1 * u;
        /* botones: esquina inferior derecha (borde derecho 2505, inferior 1437) */
        rx = w - m - 2520 * u;
        ry = h - m - 1440 * u;
        /* RESET y MENU: arriba en el centro (grupo de 1002 a 1692) */
        tx = w / 2f - 1347 * u;
        ty = m * 0.5f - 52 * u;
    }

    private float sx(int g, float x) { return (g == GROUP_RIGHT ? rx : tx) + x * u; }
    private float sy(int g, float y) { return (g == GROUP_RIGHT ? ry : ty) + y * u; }

    @Override
    protected void onDraw(Canvas c) {
        if (!shown) return;
        RectF r = new RectF();
        if (dpad != null) {
            r.set(lx + DP_X0 * u, ly + DP_Y0 * u, lx + DP_X1 * u, ly + DP_Y1 * u);
            c.drawBitmap(dpad, null, r, paint);
            /* direcciones pulsadas: la misma cruceta iluminada, recortada al brazo */
            float cx = lx + DP_CX * u, cy = ly + DP_CY * u, a = ARM * u;
            if ((dirMask & 1) != 0) litArm(c, r, r.left, r.top, r.right, cy - a, cx - a, cx + a);
            if ((dirMask & 2) != 0) litArm(c, r, r.left, cy + a, r.right, r.bottom, cx - a, cx + a);
            if ((dirMask & 4) != 0) litArmH(c, r, r.left, cx - a, cy - a, cy + a);
            if ((dirMask & 8) != 0) litArmH(c, r, cx + a, r.right, cy - a, cy + a);
        }
        for (int i = 0; i < 6; i++) {
            int g = GROUP[i];
            float cx = sx(g, RING[i][0]), cy = sy(g, RING[i][1]), rad = RING[i][2] * u;
            Paint p = actDown[i] ? lit : paint;
            if (ring != null) { r.set(cx - rad, cy - rad, cx + rad, cy + rad); c.drawBitmap(ring, null, r, p); }
            if (icon[i] != null) {
                /* los iconos cuadrados ocupan el centro; la palabra MENU, casi todo el ancho */
                float iw = rad * (i == 5 ? 0.78f : i == 4 ? 0.58f : 0.66f);
                float ih = iw * icon[i].getHeight() / icon[i].getWidth();
                r.set(cx - iw, cy - ih, cx + iw, cy + ih);
                c.drawBitmap(icon[i], null, r, p);
            }
            if (label[i] != null) {
                float lw = label[i].getWidth() * 2 * u, lh = label[i].getHeight() * 2 * u;
                float lcx = sx(g, LABEL[i][0]), lcy = sy(g, LABEL[i][1]);
                r.set(lcx - lw / 2, lcy - lh / 2, lcx + lw / 2, lcy + lh / 2);
                c.drawBitmap(label[i], null, r, labelPaint);
            }
        }
    }

    private void litArm(Canvas c, RectF r, float l, float t, float rr, float b, float x0, float x1) {
        c.save(); c.clipRect(x0, t, x1, b); c.drawBitmap(dpad, null, r, lit); c.restore();
    }
    private void litArmH(Canvas c, RectF r, float l, float rr, float y0, float y1) {
        c.save(); c.clipRect(l, y0, rr, y1); c.drawBitmap(dpad, null, r, lit); c.restore();
    }

    /* qué hay bajo un punto de la pantalla */
    private int hit(float x, float y) {
        int best = -1; float bd = 1e9f;
        for (int i = 0; i < 6; i++) {
            int g = GROUP[i];
            float dx = x - sx(g, RING[i][0]), dy = y - sy(g, RING[i][1]);
            float d = (float) Math.sqrt(dx * dx + dy * dy), rad = RING[i][2] * u * 1.12f;
            if (d < rad && d / rad < bd) { bd = d / rad; best = i; }
        }
        if (best >= 0) return best;
        if (x >= lx + DP_X0 * u - 40 * u && x <= lx + DP_X1 * u + 60 * u && y >= ly + DP_Y0 * u - 40 * u) return 100;
        return -1;
    }

    private int dirOf(float x, float y) {
        float dx = x - (lx + DP_CX * u), dy = y - (ly + DP_CY * u);
        float dead = ARM * u * 0.35f;
        if (dx * dx + dy * dy < dead * dead) return 0;
        double ang = Math.toDegrees(Math.atan2(-dy, dx));
        if (ang < 0) ang += 360;
        int s = (int) Math.floor((ang + 22.5) / 45) % 8; /* 0 derecha, 2 arriba, 4 izquierda, 6 abajo */
        final int[] M = { 8, 8 | 1, 1, 1 | 4, 4, 4 | 2, 2, 2 | 8 };
        return M[s];
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (!shown) { setShown(true); }
        int act = e.getActionMasked();
        int idx = e.getActionIndex();
        if (act == MotionEvent.ACTION_DOWN || act == MotionEvent.ACTION_POINTER_DOWN) {
            int id = e.getPointerId(idx);
            if (id < owner.length) { owner[id] = hit(e.getX(idx), e.getY(idx)); px[id] = e.getX(idx); py[id] = e.getY(idx); }
        } else if (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_POINTER_UP) {
            int id = e.getPointerId(idx);
            if (id < owner.length) owner[id] = -1;
        } else if (act == MotionEvent.ACTION_CANCEL) {
            for (int i = 0; i < owner.length; i++) owner[i] = -1;
        } else if (act == MotionEvent.ACTION_MOVE) {
            for (int i = 0; i < e.getPointerCount(); i++) {
                int id = e.getPointerId(i);
                if (id >= owner.length) continue;
                px[id] = e.getX(i); py[id] = e.getY(i);
                /* deslizar el dedo de un botón a otro (la cruceta se queda con su dedo) */
                if (owner[id] != 100) { int h = hit(px[id], py[id]); if (h != 100) owner[id] = h; }
            }
        }
        update();
        return true;
    }

    private void update() {
        int m = 0, dm = 0;
        boolean[] down = new boolean[6];
        for (int id = 0; id < owner.length; id++) {
            int o = owner[id];
            if (o == 100) dm |= dirOf(px[id], py[id]);
            else if (o >= 0 && o < 6) down[o] = true;
        }
        for (int i = 0; i < 6; i++) if (down[i] && actBtn[i] >= 0) m |= 1 << actBtn[i];
        if ((dm & 1) != 0) m |= 1 << D_UP;
        if ((dm & 2) != 0) m |= 1 << D_DOWN;
        if ((dm & 4) != 0) m |= 1 << D_LEFT;
        if ((dm & 8) != 0) m |= 1 << D_RIGHT;
        boolean changed = m != mask || dm != dirMask;
        for (int i = 0; i < 6; i++) if (down[i] != actDown[i]) { actDown[i] = down[i]; changed = true; }
        if (m != mask) {
            /* un toque corto en el móvil al pulsar un botón nuevo */
            if ((m & ~mask) != 0) NotAHeroActivity.tick();
            mask = m;
            try { NotAHeroActivity.nativeTouch(m); } catch (Throwable t) { }
        }
        dirMask = dm;
        if (changed) invalidate();
    }
}
