package com.notahero.recomp;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.pdf.PdfRenderer;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.view.GestureDetector;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import java.io.File;

/* Visor de los extras de la edición especial (cómic y libro de arte) en PDF.
 * Tocar a la derecha/izquierda o deslizar: página siguiente/anterior. Doble toque o A: zoom. Pellizcar: zoom libre.
 * Mando: izquierda/derecha, L1/R1 o L2/R2 cambian de página; con zoom, la cruceta y el stick mueven la imagen;
 * Y: una o dos páginas a la vez (cómic); B: salir. */
public class PdfActivity extends Activity {
    private PdfRenderer pdf;
    private ParcelFileDescriptor fd;
    private PageView view;
    private int page, count;
    private boolean doublePage;
    private String title;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        Immersive.setup(this);
        String path = getIntent().getStringExtra("path");
        title = getIntent().getStringExtra("title");
        doublePage = getIntent().getBooleanExtra("double", false);
        try {
            fd = ParcelFileDescriptor.open(new File(path), ParcelFileDescriptor.MODE_READ_ONLY);
            pdf = new PdfRenderer(fd);
            count = pdf.getPageCount();
        } catch (Exception e) {
            android.widget.Toast.makeText(this, "No se pudo abrir el PDF: " + e.getMessage(), android.widget.Toast.LENGTH_LONG).show();
            finish();
            return;
        }
        page = Math.min(Math.max(0, getSharedPreferences("opciones", MODE_PRIVATE).getInt("pdfpage_" + title, 0)), count - 1);
        view = new PageView();
        setContentView(view);
        NotAHeroApp.trace("visor: " + title + " (" + count + " páginas)");
    }

    @Override
    public void onWindowFocusChanged(boolean f) { super.onWindowFocusChanged(f); if (f) Immersive.apply(this); }

    @Override
    protected void onPause() {
        super.onPause();
        getSharedPreferences("opciones", MODE_PRIVATE).edit().putInt("pdfpage_" + title, page).apply();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        synchronized (this) {
            try { if (pdf != null) pdf.close(); } catch (Exception e) { }
            try { if (fd != null) fd.close(); } catch (Exception e) { }
            pdf = null;
        }
    }

    /* páginas que se ven a la vez: en modo doble, la portada sola y luego parejas (2-3, 4-5...) */
    private int[] visible() {
        if (!doublePage || page == 0) return new int[] { page };
        int a = page % 2 == 1 ? page : page - 1;
        return a + 1 < count ? new int[] { a, a + 1 } : new int[] { a };
    }

    private void go(int dir) {
        int[] v = visible();
        int np = dir > 0 ? v[v.length - 1] + 1 : v[0] - 1;
        if (doublePage && dir < 0 && np > 0 && np % 2 == 0) np--;
        if (np < 0 || np >= count) return;
        page = np;
        view.resetZoom();
        view.render();
    }

    @Override
    public boolean onKeyDown(int code, KeyEvent e) {
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_B: case KeyEvent.KEYCODE_BACK: finish(); return true;
            case KeyEvent.KEYCODE_BUTTON_R1: case KeyEvent.KEYCODE_BUTTON_R2: case KeyEvent.KEYCODE_PAGE_DOWN: go(1); return true;
            case KeyEvent.KEYCODE_BUTTON_L1: case KeyEvent.KEYCODE_BUTTON_L2: case KeyEvent.KEYCODE_PAGE_UP: go(-1); return true;
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_ENTER:
                view.toggleZoom(view.getWidth() / 2f, view.getHeight() / 2f); return true;
            case KeyEvent.KEYCODE_BUTTON_Y:
                doublePage = !doublePage; view.resetZoom(); view.render(); return true;
            case KeyEvent.KEYCODE_DPAD_RIGHT: if (view.zoomed()) view.pan(-view.getWidth() * 0.15f, 0); else go(1); return true;
            case KeyEvent.KEYCODE_DPAD_LEFT: if (view.zoomed()) view.pan(view.getWidth() * 0.15f, 0); else go(-1); return true;
            case KeyEvent.KEYCODE_DPAD_DOWN: if (view.zoomed()) view.pan(0, -view.getHeight() * 0.15f); else go(1); return true;
            case KeyEvent.KEYCODE_DPAD_UP: if (view.zoomed()) view.pan(0, view.getHeight() * 0.15f); else go(-1); return true;
        }
        return super.onKeyDown(code, e);
    }

    /* stick izquierdo o derecho: mover con zoom */
    @Override
    public boolean onGenericMotionEvent(MotionEvent e) {
        if ((e.getSource() & android.view.InputDevice.SOURCE_JOYSTICK) != 0 && e.getAction() == MotionEvent.ACTION_MOVE) {
            float x = e.getAxisValue(MotionEvent.AXIS_X) + e.getAxisValue(MotionEvent.AXIS_Z);
            float y = e.getAxisValue(MotionEvent.AXIS_Y) + e.getAxisValue(MotionEvent.AXIS_RZ);
            if (Math.abs(x) > 0.2f || Math.abs(y) > 0.2f) {
                if (view.zoomed()) view.pan(-x * view.getWidth() * 0.04f, -y * view.getHeight() * 0.04f);
                return true;
            }
        }
        return super.onGenericMotionEvent(e);
    }

    private class PageView extends View {
        private Bitmap bmp;
        private int gen;
        private float zoom = 1f, panX, panY;
        private final Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        private final Paint txt = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final GestureDetector gd;
        private final ScaleGestureDetector sgd;

        PageView() {
            super(PdfActivity.this);
            setBackgroundColor(Color.rgb(20, 8, 26));
            setFocusable(true);
            txt.setColor(Color.WHITE);
            txt.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
            txt.setShadowLayer(2, 2, 2, Color.BLACK);
            gd = new GestureDetector(getContext(), new GestureDetector.SimpleOnGestureListener() {
                @Override public boolean onSingleTapConfirmed(MotionEvent e) {
                    if (zoomed()) return true;
                    if (e.getX() > getWidth() * 0.6f) go(1); else if (e.getX() < getWidth() * 0.4f) go(-1);
                    return true;
                }
                @Override public boolean onDoubleTap(MotionEvent e) { toggleZoom(e.getX(), e.getY()); return true; }
                @Override public boolean onScroll(MotionEvent a, MotionEvent b, float dx, float dy) {
                    if (zoomed()) { pan(-dx, -dy); return true; }
                    return false;
                }
                @Override public boolean onFling(MotionEvent a, MotionEvent b, float vx, float vy) {
                    if (zoomed() || a == null) return false;
                    if (Math.abs(vx) > Math.abs(vy) && Math.abs(b.getX() - a.getX()) > getWidth() * 0.08f) { go(vx < 0 ? 1 : -1); return true; }
                    return false;
                }
            });
            sgd = new ScaleGestureDetector(getContext(), new ScaleGestureDetector.SimpleOnScaleGestureListener() {
                @Override public boolean onScale(ScaleGestureDetector d) {
                    float nz = Math.max(1f, Math.min(4f, zoom * d.getScaleFactor()));
                    float f = nz / zoom;
                    panX = d.getFocusX() - (d.getFocusX() - panX) * f;
                    panY = d.getFocusY() - (d.getFocusY() - panY) * f;
                    zoom = nz;
                    clamp(); invalidate();
                    return true;
                }
                @Override public void onScaleEnd(ScaleGestureDetector d) { if (zoom > 1.05f) render(); }
            });
        }

        boolean zoomed() { return zoom > 1.01f; }
        void resetZoom() { zoom = 1f; panX = 0; panY = 0; }

        void toggleZoom(float fx, float fy) {
            if (zoomed()) { resetZoom(); invalidate(); render(); return; }
            float nz = 2.2f;
            panX = fx - fx * nz; panY = fy - fy * nz;
            zoom = nz; clamp(); invalidate(); render();
        }

        void pan(float dx, float dy) { panX += dx; panY += dy; clamp(); invalidate(); }

        private void clamp() {
            float w = getWidth(), h = getHeight();
            panX = Math.min(0, Math.max(w - w * zoom, panX));
            panY = Math.min(0, Math.max(h - h * zoom, panY));
        }

        @Override protected void onSizeChanged(int w, int h, int ow, int oh) { render(); }

        @Override public boolean onTouchEvent(MotionEvent e) {
            sgd.onTouchEvent(e);
            if (!sgd.isInProgress()) gd.onTouchEvent(e);
            return true;
        }

        /* dibuja las páginas visibles en un mapa de bits del tamaño de la pantalla (por el zoom, hasta 2,2 veces) */
        void render() {
            final int w = getWidth(), h = getHeight();
            if (w <= 0 || h <= 0) return;
            final int[] pages = visible();
            final float q = Math.min(zoom, 2.2f);
            final int g = ++gen;
            new Thread(new Runnable() { public void run() {
                Bitmap out = null;
                synchronized (PdfActivity.this) {
                    if (pdf == null) return;
                    try {
                        /* tamaño total de las páginas puestas una al lado de otra */
                        float tw = 0, th = 0;
                        int[] pw = new int[pages.length], ph = new int[pages.length];
                        for (int i = 0; i < pages.length; i++) {
                            PdfRenderer.Page pg = pdf.openPage(pages[i]);
                            pw[i] = pg.getWidth(); ph[i] = pg.getHeight();
                            pg.close();
                            tw += pw[i]; th = Math.max(th, ph[i]);
                        }
                        float s = Math.min(w / tw, h / th) * q;
                        int bw = Math.max(1, Math.round(tw * s)), bh = Math.max(1, Math.round(th * s));
                        out = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
                        out.eraseColor(Color.WHITE);
                        float x = 0;
                        for (int i = 0; i < pages.length; i++) {
                            PdfRenderer.Page pg = pdf.openPage(pages[i]);
                            Matrix m = new Matrix();
                            m.setScale(s, s);
                            m.postTranslate(x, (bh - ph[i] * s) / 2);
                            pg.render(out, null, m, PdfRenderer.Page.RENDER_MODE_FOR_DISPLAY);
                            pg.close();
                            x += pw[i] * s;
                        }
                    } catch (Throwable t) {
                        NotAHeroApp.trace("visor: error dibujando " + t);
                    }
                }
                final Bitmap fb = out;
                post(new Runnable() { public void run() {
                    if (g != gen) return;
                    bmp = fb;
                    invalidate();
                } });
            } }).start();
        }

        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), h = getHeight();
            if (bmp != null) {
                /* la imagen se ajusta a la pantalla (zoom 1) y luego se amplía con el zoom y el desplazamiento */
                float s = Math.min(w / bmp.getWidth(), h / bmp.getHeight());
                float dw = bmp.getWidth() * s, dh = bmp.getHeight() * s;
                RectF r = new RectF((w - dw) / 2, (h - dh) / 2, (w + dw) / 2, (h + dh) / 2);
                c.save();
                c.translate(panX, panY);
                c.scale(zoom, zoom);
                c.drawBitmap(bmp, null, r, p);
                c.restore();
            }
            /* número de página */
            int[] v = visible();
            String n = (v.length > 1 ? (v[0] + 1) + "-" + (v[1] + 1) : String.valueOf(v[0] + 1)) + " / " + count;
            txt.setTextSize(h * 0.035f);
            txt.setTextAlign(Paint.Align.RIGHT);
            c.drawText(n, w - h * 0.03f, h - h * 0.03f, txt);
            if (page == 0 && !zoomed()) {
                txt.setTextAlign(Paint.Align.LEFT);
                txt.setTextSize(h * 0.026f);
                c.drawText("L1/R1 o tocar: pasar página · A: zoom · Y: una/dos páginas · B: salir", h * 0.03f, h - h * 0.03f, txt);
            }
        }
    }
}
