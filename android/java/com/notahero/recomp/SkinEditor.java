package com.notahero.recomp;

import android.app.Activity;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.GradientDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.RandomAccessFile;
import java.util.zip.Inflater;

/* Editor de skins: para cada personaje jugable se cambian sus colores principales.
 *
 * Los dibujos salen del Assets.dat del jugador (la tabla de posiciones de las imágenes empieza en 0xa28a; cada
 * imagen: ancho, alto, 4 int16 de puntos de acción, tamaño comprimido y RGBA en zlib). Los colores principales de
 * cada personaje (SkinData.PALETTE) y su imagen de muestra se sacaron del juego al hacer el port.
 *
 * Se guarda en las preferencias (skin_<PERSONAJE> = "origen=nuevo ...") y en <carpeta de la app>/skins.txt,
 * que lee rt/skins.c al cargar las imágenes del juego (mismo cálculo que la vista previa). */
final class SkinEditor {
    private final Activity act;
    private final SharedPreferences prefs;
    private final File game;
    private final int screenH, btnH, btnW;
    private final int eh;               /* alto "útil": en pantallas casi cuadradas (8:7) se reduce para que quepa a lo ancho */
    private int ch;                     /* personaje elegido */
    private int slot = -1;              /* color que se está cambiando (-1 = ninguno) */
    private ImageView preview;
    private Button charBtn;
    private final Button[] swatches = new Button[8];
    private LinearLayout chooser;
    private TextView hint;
    private int[] sprite; private int sw, shh;   /* imagen de muestra original (ARGB) */

    SkinEditor(Activity a, SharedPreferences p, File gameDir, int screenW, int screenH, int btnH, int btnW) {
        act = a; prefs = p; game = gameDir; this.screenH = screenH; this.btnH = btnH; this.btnW = btnW;
        eh = Math.round(Math.min(screenH, screenW / 1.5f));
    }

    /* ---------- datos: colores cambiados de un personaje */
    private int[] mapping(int c) {
        int[] pal = SkinData.PALETTE[c];
        int[] out = new int[pal.length];
        for (int i = 0; i < pal.length; i++) out[i] = pal[i];
        String s = prefs.getString("skin_" + SkinData.ID[c], "");
        for (String t : s.trim().split("\\s+")) {
            int eq = t.indexOf('=');
            if (eq < 0) continue;
            try {
                int a = Integer.parseInt(t.substring(0, eq), 16), b = Integer.parseInt(t.substring(eq + 1), 16);
                for (int i = 0; i < pal.length; i++) if (pal[i] == a) out[i] = b;
            } catch (Exception e) { }
        }
        return out;
    }
    private void save(int c, int[] map) {
        int[] pal = SkinData.PALETTE[c];
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < pal.length; i++) if (map[i] != pal[i]) sb.append(String.format("%06x=%06x ", pal[i], map[i]));
        prefs.edit().putString("skin_" + SkinData.ID[c], sb.toString().trim()).apply();
        writeFile(act, prefs);
    }
    /* skins.txt en la carpeta de la app (también se llama al lanzar el juego) */
    static void writeFile(Activity a, SharedPreferences p) {
        File dir = a.getExternalFilesDir(null);
        if (dir == null) return;
        StringBuilder sb = new StringBuilder();
        for (String id : SkinData.ID) {
            String s = p.getString("skin_" + id, "");
            if (s.length() > 0) sb.append(id).append(' ').append(s).append('\n');
        }
        try { FileOutputStream o = new FileOutputStream(new File(dir, "skins.txt")); o.write(sb.toString().getBytes("UTF-8")); o.close(); }
        catch (Exception e) { }
    }

    /* ---------- imagen de muestra desde Assets.dat */
    private void loadSprite(int c) {
        sprite = null;
        if (game == null) return;
        try {
            RandomAccessFile f = new RandomAccessFile(new File(game, "Assets.dat"), "r");
            int id = SkinData.PREVIEW[c];
            f.seek(SkinData.OFFSET_TABLE + 4L * id);
            long off = le32(f) & 0xffffffffL;
            f.seek(off);
            byte[] h = new byte[16];
            f.readFully(h);
            int w = (h[0] & 0xff) | (h[1] << 8), hh = (h[2] & 0xff) | (h[3] << 8);
            int cs = (h[12] & 0xff) | (h[13] & 0xff) << 8 | (h[14] & 0xff) << 16 | (h[15] & 0xff) << 24;
            if (w <= 0 || hh <= 0 || w > 2048 || hh > 2048 || cs <= 0 || cs > 16 << 20) { f.close(); return; }
            byte[] z = new byte[cs];
            f.readFully(z);
            f.close();
            byte[] raw = new byte[w * hh * 4];
            Inflater inf = new Inflater();
            inf.setInput(z);
            inf.inflate(raw);
            inf.end();
            sprite = new int[w * hh];
            for (int i = 0; i < w * hh; i++)
                sprite[i] = (raw[i * 4 + 3] & 0xff) << 24 | (raw[i * 4] & 0xff) << 16 | (raw[i * 4 + 1] & 0xff) << 8 | (raw[i * 4 + 2] & 0xff);
            /* recorte a lo que tiene dibujo, para que el personaje salga centrado */
            int x0 = w, y0 = hh, x1 = -1, y1 = -1;
            for (int y = 0; y < hh; y++) for (int x = 0; x < w; x++) if ((sprite[y * w + x] >>> 24) != 0) {
                if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            }
            if (x1 < 0) { sw = w; shh = hh; return; }
            int cw = x1 - x0 + 1, chh = y1 - y0 + 1;
            int[] cut = new int[cw * chh];
            for (int y = 0; y < chh; y++) System.arraycopy(sprite, (y + y0) * w + x0, cut, y * cw, cw);
            sprite = cut; sw = cw; shh = chh;
        } catch (Exception e) { sprite = null; }
    }
    private static int le32(RandomAccessFile f) throws java.io.IOException {
        byte[] b = new byte[4]; f.readFully(b);
        return (b[0] & 0xff) | (b[1] & 0xff) << 8 | (b[2] & 0xff) << 16 | (b[3] & 0xff) << 24;
    }

    /* mismo cálculo que rt/skins.c */
    private static int clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
    private void updatePreview() {
        if (preview == null) return;
        if (sprite == null) { preview.setImageDrawable(null); return; }
        int[] pal = SkinData.PALETTE[ch], map = mapping(ch);
        int[] out = new int[sprite.length];
        for (int i = 0; i < sprite.length; i++) {
            int p = sprite[i];
            if ((p >>> 24) == 0) { out[i] = 0; continue; }
            int r = p >> 16 & 0xff, g = p >> 8 & 0xff, b = p & 0xff;
            int best = -1, bd = SkinData.TOL + 1;
            for (int k = 0; k < pal.length; k++) {
                if (pal[k] == map[k]) continue;
                int d = Math.max(Math.abs(r - (pal[k] >> 16 & 0xff)), Math.max(Math.abs(g - (pal[k] >> 8 & 0xff)), Math.abs(b - (pal[k] & 0xff))));
                if (d < bd) { bd = d; best = k; }
            }
            if (best >= 0) {
                int s = pal[best], t = map[best];
                r = clamp((t >> 16 & 0xff) + r - (s >> 16 & 0xff));
                g = clamp((t >> 8 & 0xff) + g - (s >> 8 & 0xff));
                b = clamp((t & 0xff) + b - (s & 0xff));
            }
            out[i] = (p & 0xff000000) | r << 16 | g << 8 | b;
        }
        /* ampliado con píxeles duros */
        int sc = Math.max(1, Math.min(Math.round(eh * 0.40f) / shh, Math.round(eh * 0.55f) / sw));
        Bitmap bm = Bitmap.createBitmap(sw * sc, shh * sc, Bitmap.Config.ARGB_8888);
        int[] row = new int[sw * sc];
        for (int y = 0; y < shh; y++) {
            for (int x = 0; x < sw; x++) for (int k = 0; k < sc; k++) row[x * sc + k] = out[y * sw + x];
            for (int k = 0; k < sc; k++) bm.setPixels(row, 0, sw * sc, 0, y * sc + k, sw * sc, 1);
        }
        preview.setImageBitmap(bm);
    }

    /* ---------- interfaz */
    View build(int startChar) {
        ch = startChar;
        LinearLayout all = new LinearLayout(act);
        all.setOrientation(LinearLayout.HORIZONTAL);
        all.setGravity(Gravity.CENTER_VERTICAL);

        /* izquierda: personaje y vista previa */
        LinearLayout left = new LinearLayout(act);
        left.setOrientation(LinearLayout.VERTICAL);
        left.setGravity(Gravity.CENTER_HORIZONTAL);
        charBtn = new BunnyButton(act, false, btnH);
        charBtn.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.26f);
        charBtn.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { setChar((ch + 1) % SkinData.ID.length); } });
        charBtn.setOnKeyListener(new View.OnKeyListener() { public boolean onKey(View v, int code, KeyEvent e) {
            if (e.getAction() != KeyEvent.ACTION_DOWN) return false;
            if (code == KeyEvent.KEYCODE_DPAD_RIGHT) { setChar((ch + 1) % SkinData.ID.length); return true; }
            if (code == KeyEvent.KEYCODE_DPAD_LEFT) { setChar((ch + SkinData.ID.length - 1) % SkinData.ID.length); return true; }
            return false;
        } });
        left.addView(charBtn, new LinearLayout.LayoutParams(Math.min(btnW, Math.round(eh * 0.53f)), btnH));
        preview = new ImageView(act);
        preview.setScaleType(ImageView.ScaleType.CENTER);
        GradientDrawable fr = new GradientDrawable();
        fr.setColor(Color.rgb(40, 40, 48));
        fr.setStroke(Math.max(2, eh / 300), Color.rgb(150, 30, 166));
        preview.setBackground(fr);
        int pv = Math.round(eh * 0.46f);
        LinearLayout.LayoutParams pl = new LinearLayout.LayoutParams(Math.round(pv * 1.15f), pv);
        pl.topMargin = eh / 80;
        left.addView(preview, pl);
        all.addView(left);

        /* derecha: colores, o la tabla para elegir uno nuevo */
        LinearLayout right = new LinearLayout(act);
        right.setOrientation(LinearLayout.VERTICAL);
        right.setGravity(Gravity.CENTER_HORIZONTAL);
        hint = new TextView(act);
        hint.setTextColor(Color.rgb(220, 200, 230));
        hint.setTextSize(TypedValue.COMPLEX_UNIT_PX, eh * 0.032f);
        hint.setGravity(Gravity.CENTER);
        right.addView(hint, new LinearLayout.LayoutParams(-2, -2));
        LinearLayout grid = new LinearLayout(act);
        grid.setOrientation(LinearLayout.VERTICAL);
        int ss = Math.round(eh * 0.085f);
        for (int r = 0; r < 2; r++) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            for (int k = 0; k < 4; k++) {
                final int idx = r * 4 + k;
                Button b = swatch(0, ss);
                b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { openChooser(idx); } });
                swatches[idx] = b;
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ss * 3 / 2, ss);
                lp.setMargins(ss / 8, ss / 8, ss / 8, ss / 8);
                row.addView(b, lp);
            }
            grid.addView(row);
        }
        right.addView(grid);
        chooser = new LinearLayout(act);
        chooser.setOrientation(LinearLayout.VERTICAL);
        chooser.setVisibility(View.GONE);
        right.addView(chooser);
        Button reset = new BunnyButton(act, false, btnH);
        reset.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.24f);
        reset.setText("Colores originales");
        reset.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            prefs.edit().remove("skin_" + SkinData.ID[ch]).apply();
            writeFile(act, prefs);
            closeChooser();
            refresh();
        } });
        int bw = Math.min(btnW, Math.round(eh * 0.62f));
        LinearLayout.LayoutParams rl = new LinearLayout.LayoutParams(bw, btnH);
        rl.topMargin = eh / 60;
        right.addView(reset, rl);
        /* exportar / importar: archivos .skin en NotAHero/Skins */
        LinearLayout io = new LinearLayout(act);
        io.setOrientation(LinearLayout.HORIZONTAL);
        Button exp = new BunnyButton(act, false, btnH);
        exp.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.22f);
        exp.setText("Exportar");
        exp.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { exportSkin(); } });
        Button imp = new BunnyButton(act, false, btnH);
        imp.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.22f);
        imp.setText("Importar");
        imp.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { openImport(); } });
        io.addView(exp, new LinearLayout.LayoutParams(bw / 2, btnH));
        io.addView(imp, new LinearLayout.LayoutParams(bw / 2, btnH));
        LinearLayout.LayoutParams iol = new LinearLayout.LayoutParams(-2, -2);
        iol.topMargin = eh / 100;
        right.addView(io, iol);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(-2, -2);
        rlp.leftMargin = Math.round(eh * 0.04f);
        all.addView(right, rlp);
        setChar(ch);
        return all;
    }

    View firstFocus() { return charBtn; }

    private Button swatch(int color, int size) {
        final Button b = new Button(act);
        b.setMinHeight(0); b.setMinimumHeight(0); b.setMinWidth(0); b.setMinimumWidth(0);
        b.setFocusable(true);
        b.setStateListAnimator(null);
        final GradientDrawable d = new GradientDrawable();
        d.setColor(0xff000000 | color);
        d.setCornerRadius(size * 0.12f);
        d.setStroke(Math.max(2, size / 14), Color.BLACK);
        b.setBackground(d);
        b.setTag(d);
        b.setOnFocusChangeListener(new View.OnFocusChangeListener() { public void onFocusChange(View v, boolean f) {
            d.setStroke(Math.max(2, (f ? size / 7 : size / 14)), f ? Color.rgb(255, 230, 0) : Color.BLACK);
        } });
        return b;
    }
    private void paint(Button b, int color) { ((GradientDrawable) b.getTag()).setColor(0xff000000 | color); }

    private void setChar(int c) {
        ch = c;
        closeChooser();
        charBtn.setText(SkinData.NAME[c] + "  ◀ ▶");
        loadSprite(c);
        refresh();
    }
    private void refresh() {
        int[] map = mapping(ch);
        for (int i = 0; i < swatches.length; i++) {
            boolean has = i < map.length;
            swatches[i].setVisibility(has ? View.VISIBLE : View.INVISIBLE);
            if (has) paint(swatches[i], map[i]);
        }
        hint.setText(sprite == null ? "No encuentro Assets.dat: elige la carpeta del juego" : "Elige un color para cambiarlo");
        updatePreview();
    }

    /* tabla de colores: 12 tonos en 3 intensidades, grises y "el original" */
    private void openChooser(int idx) {
        slot = idx;
        chooser.removeAllViews();
        int ss = Math.round(eh * 0.058f);
        int[] pal = SkinData.PALETTE[ch];
        hint.setText("Nuevo color (el primero es el original)");
        for (int r = 0; r < 4; r++) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            for (int k = 0; k < 8; k++) {
                int col;
                if (r == 3) col = k == 0 ? pal[idx] : grey(k);
                else col = hsv(k * 45 + (r == 1 ? 20 : 0), r == 2 ? 0.45f : 0.85f, r == 0 ? 0.95f : r == 1 ? 0.6f : 1f);
                final int cc = col;
                Button b = swatch(col, ss);
                b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { pick(cc); } });
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ss, ss);
                lp.setMargins(ss / 10, ss / 10, ss / 10, ss / 10);
                row.addView(b, lp);
            }
            chooser.addView(row);
        }
        chooser.setVisibility(View.VISIBLE);
        chooser.getChildAt(3).requestFocus();
        ((LinearLayout) chooser.getChildAt(3)).getChildAt(0).requestFocus();
    }
    private static int grey(int k) { int v = Math.round(255f * (k - 1) / 6f); return v << 16 | v << 8 | v; }
    private static int hsv(float h, float s, float v) { return Color.HSVToColor(new float[] { h % 360, s, v }) & 0xffffff; }
    private void closeChooser() {
        slot = -1;
        if (chooser != null) { chooser.removeAllViews(); chooser.setVisibility(View.GONE); }
    }
    private void pick(int color) {
        if (slot < 0) return;
        int[] map = mapping(ch);
        int s = slot;
        map[s] = color;
        save(ch, map);
        closeChooser();
        refresh();
        swatches[s].requestFocus();
    }

    /* ---------- exportar / importar (como en Outfoxies): un archivo de texto por skin
     *   NOTAHERO-SKIN 1
     *   PERSONAJE STANLEY
     *   COLORES 804000=ff0000 00ff80=0000ff ...
     * Se guardan en NotAHero/Skins (o en Skins de la carpeta de la app si no hay carpeta del juego). */
    private File skinDir() {
        File d = game != null ? new File(game, "Skins") : new File(act.getExternalFilesDir(null), "Skins");
        d.mkdirs();
        return d;
    }
    private void toast(String t) { android.widget.Toast.makeText(act, t, android.widget.Toast.LENGTH_LONG).show(); }
    private void exportSkin() {
        String cols = prefs.getString("skin_" + SkinData.ID[ch], "").trim();
        if (cols.length() == 0) { toast(SkinData.NAME[ch] + " tiene los colores originales: no hay nada que exportar"); return; }
        String stamp = new java.text.SimpleDateFormat("yyyyMMdd_HHmmss", java.util.Locale.US).format(new java.util.Date());
        File f = new File(skinDir(), SkinData.NAME[ch].replace(" ", "") + "_" + stamp + ".skin");
        try {
            FileOutputStream o = new FileOutputStream(f);
            o.write(("NOTAHERO-SKIN 1\nPERSONAJE " + SkinData.ID[ch] + "\nCOLORES " + cols + "\n").getBytes("UTF-8"));
            o.close();
            toast("Skin guardada en " + f.getParentFile().getName() + "/" + f.getName());
        } catch (Exception e) { toast("No se pudo guardar la skin: " + e.getMessage()); }
    }
    /* lee un .skin: {índice del personaje, colores} o null */
    private static Object[] readSkin(File f) {
        try {
            java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(new java.io.FileInputStream(f), "UTF-8"));
            String line, id = null, cols = null;
            while ((line = r.readLine()) != null) {
                line = line.trim();
                if (line.startsWith("PERSONAJE ")) id = line.substring(10).trim().toUpperCase();
                else if (line.startsWith("COLORES ")) cols = line.substring(8).trim();
            }
            r.close();
            if (id == null || cols == null) return null;
            for (int i = 0; i < SkinData.ID.length; i++) if (SkinData.ID[i].equals(id)) return new Object[] { i, cols };
        } catch (Exception e) { }
        return null;
    }
    /* lista de archivos .skin en el sitio de la tabla de colores; primero los del personaje elegido */
    private void openImport() {
        closeChooser();
        File[] fs = skinDir().listFiles();
        java.util.ArrayList<File> mine = new java.util.ArrayList<>(), rest = new java.util.ArrayList<>();
        if (fs != null) {
            java.util.Arrays.sort(fs, new java.util.Comparator<File>() { public int compare(File a, File b) { return Long.compare(b.lastModified(), a.lastModified()); } });
            for (File f : fs) {
                if (!f.getName().toLowerCase().endsWith(".skin")) continue;
                Object[] k = readSkin(f);
                if (k == null) continue;
                if ((Integer) k[0] == ch) mine.add(f); else rest.add(f);
            }
        }
        mine.addAll(rest);
        if (mine.isEmpty()) { toast("No hay archivos .skin en NotAHero/Skins"); return; }
        hint.setText("Elige una skin para importar");
        android.widget.ScrollView sv = new android.widget.ScrollView(act);
        LinearLayout list = new LinearLayout(act);
        list.setOrientation(LinearLayout.VERTICAL);
        int bh = Math.round(btnH * 0.8f), bw = Math.min(btnW, Math.round(eh * 0.62f));
        Button first = null;
        for (final File f : mine) {
            final Object[] k = readSkin(f);
            Button b = new BunnyButton(act, false, bh);
            b.setTextSize(TypedValue.COMPLEX_UNIT_PX, bh * 0.22f);
            String n = f.getName(); n = n.substring(0, n.length() - 5);
            b.setText(SkinData.NAME[(Integer) k[0]] + ": " + n);
            b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
                int c = (Integer) k[0];
                prefs.edit().putString("skin_" + SkinData.ID[c], (String) k[1]).apply();
                writeFile(act, prefs);
                toast("Skin importada para " + SkinData.NAME[c]);
                setChar(c);
                charBtn.requestFocus();
            } });
            list.addView(b, new LinearLayout.LayoutParams(bw, bh));
            if (first == null) first = b;
        }
        sv.addView(list);
        chooser.removeAllViews();
        chooser.addView(sv, new LinearLayout.LayoutParams(-2, Math.min(mine.size(), 4) * bh));
        chooser.setVisibility(View.VISIBLE);
        if (first != null) first.requestFocus();
    }
}
