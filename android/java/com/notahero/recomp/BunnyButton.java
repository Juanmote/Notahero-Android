package com.notahero.recomp;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.view.Gravity;
import android.widget.Button;

/* Botón con la forma de la cabeza de BunnyLord (sin cara), estirada en rectángulo:
 * cabeza morada con borde negro y dos orejas arriba, en estilo píxel.
 * Con el mando, el botón seleccionado se pone rosa con borde amarillo. */
public class BunnyButton extends Button {
    private final Paint p = new Paint();
    private final boolean big;
    private int hpx;

    /* hpx: alto del botón en píxeles de pantalla */
    public BunnyButton(Context c, boolean big, int hpx) {
        super(c);
        this.big = big;
        this.hpx = hpx;
        setMinHeight(0); setMinimumHeight(0); setMinWidth(0); setMinimumWidth(0);
        float u0 = Math.max(2f, hpx / (big ? 16f : 13f));
        int pad = Math.round(u0 * 2.5f);
        setPadding(pad * 2, Math.round(u0 * 4.5f), pad * 2, pad);
        setIncludeFontPadding(false);
        setLineSpacing(0, 0.95f);
        setBackground(null);
        setAllCaps(false);
        setTextColor(Color.WHITE);
        setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        setShadowLayer(1f, 3f, 3f, Color.BLACK);
        setGravity(Gravity.CENTER);
        setFocusable(true);
        setStateListAnimator(null);
        p.setAntiAlias(false);
    }

    /* alto real del botón (cuando se coloca después de crearlo) */
    public void setHeightPx(int h) {
        hpx = h;
        float u0 = Math.max(2f, hpx / (big ? 16f : 13f));
        int pad = Math.round(u0 * 2.5f);
        setPadding(pad * 2, Math.round(u0 * 4.5f), pad * 2, pad);
        invalidate();
    }

    /* tamaño del "píxel" del dibujo */
    private float unit() { return Math.max(2f, hpx / (big ? 16f : 13f)); }

    private void shape(Canvas c, float in, int color) {
        float u = unit(), w = getWidth(), h = getHeight();
        float ear = u * 3, earW = Math.max(u * 4, w * 0.09f), earX = u;
        p.setColor(color);
        /* cabeza */
        c.drawRect(in, ear + in, w - in, h - in, p);
        /* orejas */
        c.drawRect(earX + in, in, earX + earW - in, ear + in + u, p);
        c.drawRect(w - earX - earW + in, in, w - earX - in, ear + in + u, p);
    }

    @Override
    protected void onDraw(Canvas c) {
        float u = unit(), w = getWidth(), h = getHeight();
        boolean sel = isFocused() || isHovered();
        boolean down = isPressed();
        int fill = down ? Color.rgb(74, 0, 86) : sel ? Color.rgb(226, 30, 150) : Color.rgb(115, 0, 128);
        int light = down ? Color.rgb(100, 0, 116) : sel ? Color.rgb(255, 92, 190) : Color.rgb(150, 30, 166);
        int dark = down ? Color.rgb(50, 0, 60) : sel ? Color.rgb(170, 0, 110) : Color.rgb(80, 0, 92);
        /* sombra */
        c.save(); c.translate(u, u); shape(c, 0, Color.argb(90, 0, 0, 0)); c.restore();
        shape(c, 0, sel ? Color.rgb(255, 230, 0) : Color.rgb(0, 0, 8));
        shape(c, u, fill);
        /* luz arriba y sombra abajo, como los sprites del juego */
        p.setColor(light);
        c.drawRect(u, u * 4, w - u, u * 5, p);
        p.setColor(dark);
        c.drawRect(u, h - u * 2, w - u, h - u, p);
        super.onDraw(c);
    }

    /* el texto se encoge si no cabe en el ancho del botón (pantallas 8:7 y 4:3): nunca se corta una palabra */
    private float baseSize = -1;

    @Override
    public void setTextSize(int unit, float size) {
        super.setTextSize(unit, size);
        baseSize = getTextSize();
        post(new Runnable() { public void run() { fit(); } });
    }

    @Override
    public void setText(CharSequence t, BufferType type) {
        super.setText(t, type);
        post(new Runnable() { public void run() { fit(); } });
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        post(new Runnable() { public void run() { fit(); } });
    }

    private void fit() {
        int avail = getWidth() - getPaddingLeft() - getPaddingRight();
        if (avail <= 0 || baseSize <= 0) return;
        String[] lines = getText().toString().split("\n");
        android.graphics.Paint pp = new android.graphics.Paint(getPaint());
        pp.setTextSize(baseSize);
        float wmax = 0;
        for (String l : lines) wmax = Math.max(wmax, pp.measureText(l));
        float sz = wmax > avail ? baseSize * avail / wmax * 0.97f : baseSize;
        if (Math.abs(sz - getTextSize()) > 0.5f) super.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, sz);
    }

    @Override
    protected void drawableStateChanged() {
        super.drawableStateChanged();
        invalidate();
    }
}
