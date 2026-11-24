package com.notahero.recomp;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.graphics.Typeface;
import android.text.SpannableString;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.util.DisplayMetrics;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.KeyEvent;
import android.graphics.drawable.GradientDrawable;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/* Comprueba permisos y archivos del juego (versión Linux de Steam) y deja elegir opciones antes de jugar */
public class LauncherActivity extends Activity {
    private TextView info;
    private FrameLayout options;
    private Button play;
    private boolean loading;
    private SharedPreferences prefs;

    /* idioma: nombre que espera el juego (como lo daría Steam) y nombre visible */
    private static final String[] LANG_ID = { "auto", "Spanish", "English", "French", "German", "Italian", "Portuguese", "Russian", "Polish", "Japanese" };
    private static final String[] LANG_NAME = { "Automático", "Español", "English", "Français", "Deutsch", "Italiano", "Português", "Русский", "Polski", "日本語" };
    /* escalado: valores del juego 0 ajustar, 1 entero, 2 estirar */
    private static final String[] SCALE_ID = { "0", "1", "2" };
    private static final String[] SCALE_NAME = { "Ajustar", "Píxel perfecto", "Estirar" };
    /* filtros: smooth y sharp los dibuja el propio juego; el resto, el shader de rt/filters.c */
    private static final String[] FILTER_ID = { "smooth", "sharp", "nitido", "scan", "crt", "lcd" };
    private static final String[] FILTER_NAME = { "Suavizado", "Píxel duro", "Nítido", "Scanlines", "CRT", "LCD" };
    private static final String[] COLOR_ID = { "normal", "vivos", "calidos", "frios", "sepia", "bn" };
    private static final String[] COLOR_NAME = { "Normal", "Vivos", "Cálidos", "Fríos", "Sepia", "Blanco y negro" };
    private static final String[] BRIGHT_ID = { "0", "10", "20", "-10" };
    private static final String[] BRIGHT_NAME = { "Normal", "+10 %", "+20 %", "-10 %" };
    private static final String[] TOUCH_ID = { "auto", "always", "off" };
    private static final String[] TOUCH_NAME = { "Automáticos", "Siempre", "Desactivados" };
    private static final String[] TSIZE_ID = { "0.42", "0.52", "0.64" };
    private static final String[] TSIZE_NAME = { "Pequeños", "Medianos", "Grandes" };
    private static final String[] TALPHA_ID = { "90", "150", "210" };
    private static final String[] TALPHA_NAME = { "Mucha", "Media", "Poca" };
    /* 1 completa (también al deslizar y recargar), 2 solo la que pide el juego, 0 nada */
    private static final String[] VIB_ID = { "1", "2", "0" };
    private static final String[] VIB_NAME = { "Completa", "Solo del juego", "Desactivada" };
    /* juego: factor de velocidad de los diálogos y del avance rápido (mantener RT); trucos */
    private static final String[] DIALOG_ID = { "1", "2", "4" };
    private static final String[] DIALOG_NAME = { "Normales", "Rápidos (x2)", "Muy rápidos (x4)" };
    private static final String[] FF_ID = { "0", "2", "3", "4" };
    private static final String[] FF_NAME = { "Desactivado", "x2 con RT", "x3 con RT", "x4 con RT" };
    private static final String[] ONOFF_ID = { "0", "1" };
    /* zoom (rt/zoom.c): desactivado, o activado empezando en ese zoom; auto = distancia de visión */
    private static final String[] ZOOM_ID = { "1", "1.5", "2", "auto", "0" };
    /* barra inferior (rt/zoom.c y rt/filters.c) y botones de zoom de visión y captura */
    private static final String[] HUD_ID = { "mini", "original", "oculta" };
    private static final String[] HUD_NAME = { "Minimalista", "Original", "Oculta" };
    private static final String[] ZBTN_ID = { "ambos", "r3", "r1" };
    private static final String[] ZBTN_NAME = { "R3 y R1", "R3", "R1" };
    private static final String[] PROFILE_ID = { "principal", "desbloqueado" };
    private static final String[] PROFILE_NAME = { "Principal", "Todo desbloqueado" };
    private static final String[] DIFF_ID = { "facil", "normal", "dificil", "muy", "extremo" };
    private static final String[] DIFF_NAME = { "Fácil (daño x0,5)", "Normal", "Difícil (daño x1,5)", "Muy difícil (daño x2)", "Un toque" };
    private static final String[] SHOT_ID = { "ambos", "l3", "l1", "no" };
    private static final String[] SHOT_NAME = { "L3 y L1", "L3", "L1", "Desactivada" };
    private static final String[] ZOOM_NAME = { "Activado (normal)", "Activado (x1,5)", "Activado (x2)", "Distancia de visión", "Desactivado" };
    private static final String[] ONOFF_NAME = { "No", "Sí" };
    private static final String[] PACE_ID = { "auto", "vsync", "juego" };
    private static final String[] PACE_NAME = { "Auto", "Solo vsync", "Limitador del juego" };

    private File[] candidates() {
        File ext = getExternalFilesDir(null);
        return new File[] {
            new File(Environment.getExternalStorageDirectory(), "NotAHero"),
            ext != null ? ext : new File("/nonexistent")
        };
    }

    private boolean hasAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        return checkSelfPermission(android.Manifest.permission.READ_EXTERNAL_STORAGE) == 0;
    }

    private File findGame() {
        for (File d : candidates()) {
            if (new File(d, "bin64/Chowdren").isFile() && new File(d, "Assets.dat").isFile()) return d;
        }
        return null;
    }

    private static int indexOf(String[] a, String v) {
        for (int i = 0; i < a.length; i++) if (a[i].equals(v)) return i;
        return 0;
    }

    private int btnH, btnW, screenW, screenH;

    /* botón que va rotando entre valores: A (o tocar) avanza; con el mando, izquierda/derecha también lo cambian */
    private Button cycler(final String label, final String key, final String[] ids, final String[] names, String def) {
        final BunnyButton b = new BunnyButton(this, false, btnH);
        b.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.22f);
        final int[] cur = { indexOf(ids, prefs.getString(key, def)) };
        b.setText(text(label, names[cur[0]]));
        final Runnable apply = new Runnable() { public void run() {
            prefs.edit().putString(key, ids[cur[0]]).apply();
            b.setText(text(label, names[cur[0]]));
            optionChanged();
        } };
        b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            cur[0] = (cur[0] + 1) % ids.length;
            apply.run();
        } });
        b.setOnKeyListener(new View.OnKeyListener() { public boolean onKey(View v, int code, KeyEvent e) {
            if (e.getAction() != KeyEvent.ACTION_DOWN) return false;
            if (code == KeyEvent.KEYCODE_DPAD_RIGHT) { cur[0] = (cur[0] + 1) % ids.length; apply.run(); return true; }
            if (code == KeyEvent.KEYCODE_DPAD_LEFT) { cur[0] = (cur[0] + ids.length - 1) % ids.length; apply.run(); return true; }
            return false;
        } });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(btnW, btnH);
        lp.setMargins(0, btnH / 14, 0, btnH / 14);
        b.setLayoutParams(lp);
        return b;
    }

    /* nombre de la opción pequeño y en amarillo, valor debajo */
    private static CharSequence text(String label, String value) {
        SpannableString s = new SpannableString(label.toUpperCase() + "\n" + value);
        int n = label.length();
        s.setSpan(new RelativeSizeSpan(0.75f), 0, n, 0);
        s.setSpan(new ForegroundColorSpan(Color.rgb(255, 230, 0)), 0, n, 0);
        return s;
    }

    /* botón de acción (no cambia de valor) */
    private Button action(String label, String sub, View.OnClickListener l) {
        BunnyButton b = new BunnyButton(this, false, btnH);
        b.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.22f);
        b.setText(sub != null ? text(sub, label) : label);
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(btnW, btnH);
        lp.setMargins(0, btnH / 14, 0, btnH / 14);
        b.setLayoutParams(lp);
        return b;
    }

    /* ===== partida: el juego la guarda en Bin/Profile.ini (progreso, estadísticas y botones) ===== */
    private boolean unlockedProfile() { return "desbloqueado".equals(prefs.getString("profile", "principal")); }

    /* partida del perfil elegido: la principal en Bin/Profile.ini y la desbloqueada en Bin/Desbloqueado/Profile.INI
     * (rt/libc_shim.c lleva ahí los accesos del juego cuando se juega con ese perfil) */
    private File saveFile(boolean forWrite) {
        if (game == null) return null;
        String[] names = unlockedProfile() ? new String[] { "Bin/Desbloqueado/Profile.INI", "Bin/Desbloqueado/Profile.ini" }
            : new String[] { "Bin/Profile.ini", "Bin/Profile.INI", "Bin/profile.ini" };
        for (String n : names) {
            File f = new File(game, n);
            if (f.isFile()) return f;
        }
        return forWrite ? new File(game, names[0]) : null;
    }

    /* la primera vez que se juega con el perfil desbloqueado se crea con la partida completa que va en la APK
     * (todos los personajes y niveles, también los del DLC) */
    private void seedUnlockedProfile() {
        if (game == null || !unlockedProfile()) return;
        File f = new File(game, "Bin/Desbloqueado/Profile.INI");
        if (f.isFile() || new File(game, "Bin/Desbloqueado/Profile.ini").isFile()) return;
        try {
            f.getParentFile().mkdirs();
            int id = getResources().getIdentifier("perfil_desbloqueado", "raw", getPackageName());
            copy(getResources().openRawResource(id), new FileOutputStream(f));
            NotAHeroApp.trace("perfil desbloqueado creado: " + f);
        } catch (Exception e) { NotAHeroApp.trace("no se pudo crear el perfil desbloqueado: " + e); }
    }

    private static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] buf = new byte[16384];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        in.close();
        out.close();
    }

    private void toast(String s) { Toast.makeText(this, s, Toast.LENGTH_LONG).show(); }

    private void exportSave() {
        File f = saveFile(false);
        if (f == null) { toast("Todavía no hay partida guardada."); return; }
        String stamp = new SimpleDateFormat("yyyy-MM-dd_HHmm", Locale.US).format(new Date());
        File dir = Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS);
        File out = new File(dir, "NotAHero_partida_" + stamp + ".ini");
        try {
            dir.mkdirs();
            copy(new FileInputStream(f), new FileOutputStream(out));
            toast("Partida exportada a Descargas:\n" + out.getName());
        } catch (Exception e) { toast("No se pudo exportar: " + e.getMessage()); }
    }

    private static final int PICK_SAVE = 7;

    private void importSave() {
        if (game == null) return;
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        try { startActivityForResult(i, PICK_SAVE); } catch (Exception e) { toast("No hay selector de archivos."); }
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req == PICK_PDF) { if (res == RESULT_OK && data != null && data.getData() != null) importPdf(data.getData()); return; }
        if (req != PICK_SAVE || res != RESULT_OK || data == null || data.getData() == null) return;
        try {
            /* se comprueba que es una partida de Not a Hero antes de tocar nada */
            ByteArrayOutputStream bo = new ByteArrayOutputStream();
            copy(getContentResolver().openInputStream(data.getData()), bo);
            String txt = new String(bo.toByteArray(), "ISO-8859-1");
            if (!txt.contains("[P]") && !txt.toUpperCase().contains("AWARDS]") && !txt.contains("[SETTINGS]")) {
                toast("Ese archivo no parece una partida de Not a Hero (Profile.ini).");
                return;
            }
            File f = saveFile(true);
            f.getParentFile().mkdirs();
            if (f.isFile()) {
                /* copia de seguridad de la partida que había */
                String stamp = new SimpleDateFormat("yyyyMMdd_HHmm", Locale.US).format(new Date());
                copy(new FileInputStream(f), new FileOutputStream(new File(f.getParentFile(), "Profile_antes_de_importar_" + stamp + ".ini")));
            }
            copy(new ByteArrayInputStream(bo.toByteArray()), new FileOutputStream(f));
            toast("Partida importada. La anterior se ha guardado en Bin/ como copia de seguridad.");
        } catch (Exception e) { toast("No se pudo importar: " + e.getMessage()); }
    }

    private static String systemLanguage() {
        String l = Locale.getDefault().getLanguage();
        if (l.equals("es") || l.equals("ca") || l.equals("gl") || l.equals("eu")) return "Spanish";
        if (l.equals("fr")) return "French";
        if (l.equals("de")) return "German";
        if (l.equals("it")) return "Italian";
        if (l.equals("pt")) return "Portuguese";
        if (l.equals("ru")) return "Russian";
        if (l.equals("pl")) return "Polish";
        if (l.equals("ja")) return "Japanese";
        return "English";
    }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        Immersive.setup(this);
        NotAHeroApp.trace("launcher: abriendo");
        prefs = getSharedPreferences("opciones", MODE_PRIVATE);
        /* v0.13: la captura pasa a L3 de serie (L1 es la cámara lenta del juego) */
        if (!prefs.getBoolean("v13", false)) {
            SharedPreferences.Editor ed = prefs.edit().putBoolean("v13", true);
            if ("ambos".equals(prefs.getString("shot", "ambos"))) ed.putString("shot", "l3");
            ed.apply();
        }

        /* tamaño real de la pantalla en horizontal, para elegir el fondo (16:9, 4:3 u 8:7) y la disposición */
        DisplayMetrics dm = new DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(dm);
        int sw = Math.max(dm.widthPixels, dm.heightPixels), sh = Math.min(dm.widthPixels, dm.heightPixels);
        float ratio = (float) sw / sh;
        boolean wide = ratio >= 1.5f;
        screenW = sw;
        String wp = wide ? "wp_169" : ratio >= 1.24f ? "wp_43" : "wp_87";

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.WHITE);
        ImageView bg = new ImageView(this);
        bg.setScaleType(ImageView.ScaleType.FIT_CENTER);
        int id = getResources().getIdentifier(wp, "drawable", getPackageName());
        if (id != 0) bg.setImageResource(id);
        root.addView(bg, new FrameLayout.LayoutParams(-1, -1));

        /* menú principal (v0.22): se coloca sobre el fondo en coordenadas de la imagen, para que no tape el logo
         * en ninguna proporción. Panorámica: botones en dos columnas a los lados del dibujo, JUGAR bajo el logo y el
         * rótulo a la derecha del logo. 4:3 y 8:7: JUGAR bajo el logo, dos filas de cuatro botones debajo y el rótulo
         * en la esquina de arriba a la derecha. */
        screenH = sh;
        int m = Math.round(sh * 0.025f);
        btnH = Math.round(sh * (wide ? 0.1f : 0.075f));
        btnW = Math.round(Math.min(sw * 0.3f, sh * 0.62f));
        float[] img = wide ? new float[] { 1920, 1080 } : ratio >= 1.24f ? new float[] { 1600, 1200 } : new float[] { 1600, 1400 };
        float sc = Math.min(sw / img[0], sh / img[1]);
        float ox = (sw - img[0] * sc) / 2, oy = (sh - img[1] * sc) / 2;

        play = new BunnyButton(this, true, 10);
        play.setText("JUGAR");
        play.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { launch(); } });

        mAjustes = menuButton("AJUSTES", new View.OnClickListener() { public void onClick(View v) { openAjustes(); } });
        mPartida = menuButton("PARTIDA", new View.OnClickListener() { public void onClick(View v) { openPartida(); } });
        mSkins = menuButton("SKINS", new View.OnClickListener() { public void onClick(View v) { openSkins(); } });
        mLogros = menuButton("LOGROS", new View.OnClickListener() { public void onClick(View v) { openLogros(); } });
        mComic = menuButton("CÓMIC", new View.OnClickListener() { public void onClick(View v) { openExtra(EXTRA_COMIC); } });
        mArte = menuButton("LIBRO DE ARTE", new View.OnClickListener() { public void onClick(View v) { openExtra(EXTRA_ARTE); } });
        mCreditos = menuButton("CRÉDITOS", new View.OnClickListener() { public void onClick(View v) { openCreditos(); } });
        mMusica = menuButton(musicLabel(), new View.OnClickListener() { public void onClick(View v) { toggleMusic(); } });
        Button[] menu = { mAjustes, mPartida, mSkins, mLogros, mComic, mArte, mCreditos, mMusica };

        options = new FrameLayout(this);
        if (wide) {
            /* columnas laterales: desde el borde de la pantalla hasta donde empieza el dibujo */
            float colL0 = 0, colL1 = ox + 395 * sc, colR0 = ox + 1525 * sc, colR1 = sw;
            int cw = Math.round(Math.min(colL1 - colL0, colR1 - colR0) * 0.86f);
            cw = Math.min(cw, Math.round(sh * 0.42f));
            int bh = Math.round(sh * 0.1f), gap = Math.round(sh * 0.028f);
            int top = Math.round(oy + 95 * sc);
            for (int i = 0; i < 8; i++) {
                boolean left = i < 4;
                float cx = left ? (colL0 + colL1) / 2 : (colR0 + colR1) / 2;
                place(menu[i], Math.round(cx - cw / 2f), top + (i % 4) * (bh + gap), cw, bh);
            }
            int pw = Math.round(470 * sc), ph = Math.round(118 * sc);
            place(play, Math.round(ox + 980 * sc - pw / 2f), Math.round(oy + 918 * sc), pw, ph);
            stickerAt(ox + 1665 * sc, oy + 800 * sc, 440 * sc, -6);
        } else {
            float logoBottom = ratio >= 1.24f ? 815 : 937;
            float freeTop = oy + (logoBottom + 18) * sc, freeBottom = sh - sh * 0.03f;
            float hgt = freeBottom - freeTop;
            int ph = Math.round(hgt * 0.36f), bh = Math.round(hgt * 0.26f), gap = Math.round(hgt * 0.06f);
            int pw = Math.round(Math.min(sw * 0.42f, ph * 4.2f));
            place(play, Math.round(sw / 2f - pw / 2f), Math.round(freeTop), pw, ph);
            int rowW = Math.round(Math.min(sw * 0.96f, img[0] * sc * 0.96f));
            int g2 = Math.round(sw * 0.012f);
            int bw = (rowW - 3 * g2) / 4;
            int x0 = Math.round(sw / 2f - rowW / 2f);
            for (int i = 0; i < 8; i++) {
                int r = i / 4, c = i % 4;
                place(menu[i], x0 + c * (bw + g2), Math.round(freeTop) + ph + gap + r * (bh + gap / 2), bw, bh);
            }
            stickerAt(ox + 1370 * sc, oy + 150 * sc, 420 * sc, -7);
        }
        root.addView(options, new FrameLayout.LayoutParams(-1, -1));
        startMusic();

        /* capa de los paneles de opciones (oscurece el fondo) */
        sub = new FrameLayout(this);
        sub.setBackgroundColor(Color.argb(150, 0, 0, 0));
        sub.setClickable(true);
        sub.setVisibility(View.GONE);
        root.addView(sub, new FrameLayout.LayoutParams(-1, -1));

        /* avisos (permisos, archivos que faltan): un recuadro en el centro */
        panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setGravity(Gravity.CENTER);
        panel.setBackgroundColor(Color.argb(235, 20, 0, 26));
        panel.setPadding(m * 2, m * 2, m * 2, m * 2);
        info = new TextView(this);
        info.setTextColor(Color.WHITE);
        info.setTextSize(TypedValue.COMPLEX_UNIT_PX, sh * 0.032f);
        info.setGravity(Gravity.CENTER);
        info.setPadding(0, 0, 0, m);
        panel.addView(info);
        int rh = Math.round(sh * 0.11f);
        BunnyButton retry = new BunnyButton(this, true, rh);
        retry.setText("Comprobar de nuevo");
        retry.setTextSize(TypedValue.COMPLEX_UNIT_PX, rh * 0.26f);
        retry.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { check(); } });
        retryButton = retry;
        panel.addView(retry, new LinearLayout.LayoutParams(Math.round(sw * 0.36f), rh));
        FrameLayout.LayoutParams pl = new FrameLayout.LayoutParams(Math.round(sw * 0.8f), -2, Gravity.CENTER);
        root.addView(panel, pl);

        setContentView(root);
        getExternalFilesDir(null); /* crea la carpeta de la app */
        new File(Environment.getExternalStorageDirectory(), "NotAHero").mkdirs();
        NotAHeroApp.trace("launcher: pantalla creada (" + sw + "x" + sh + ", fondo " + wp + ")");
    }
    private Button retryButton;
    private LinearLayout panel;
    private FrameLayout sub;
    private Button mImagen, mControles, mPartida, mJuego, mLogros, mSkins, mCreditos, mAjustes, mComic, mArte, mMusica, subOpener;
    private Runnable backTo;
    private ImageView sticker;
    private android.media.MediaPlayer music;
    private Preview preview;
    private ImageView previewView;
    private TextView previewNote;

    private Button menuButton(String t, View.OnClickListener l) {
        BunnyButton b = new BunnyButton(this, false, 10);
        b.setText(t);
        b.setOnClickListener(l);
        return b;
    }

    /* coloca un botón en píxeles de pantalla; el dibujo y el texto se ajustan a su alto */
    private void place(Button b, int x, int y, int w, int h) {
        if (b instanceof BunnyButton) ((BunnyButton) b).setHeightPx(h);
        b.setTextSize(TypedValue.COMPLEX_UNIT_PX, h * (b == play ? 0.38f : 0.3f));
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(w, h);
        lp.leftMargin = x;
        lp.topMargin = y;
        options.addView(b, lp);
    }

    /* rótulo «Super Definitive Snazzy Edition · by Juanmote», inclinado y latiendo */
    private void stickerAt(float cx, float cy, float w, float rot) {
        int id = getResources().getIdentifier("titulo_snazzy", "drawable", getPackageName());
        if (id == 0) return;
        sticker = new ImageView(this);
        sticker.setImageResource(id);
        sticker.setScaleType(ImageView.ScaleType.FIT_CENTER);
        int iw = Math.round(w), ih = Math.round(w * 170f / 300f);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(iw, ih);
        lp.leftMargin = Math.round(cx - iw / 2f);
        lp.topMargin = Math.round(cy - ih / 2f);
        sticker.setRotation(rot);
        options.addView(sticker, 0, lp);
        android.animation.ObjectAnimator a = android.animation.ObjectAnimator.ofPropertyValuesHolder(sticker,
            android.animation.PropertyValuesHolder.ofFloat("scaleX", 1f, 1.06f),
            android.animation.PropertyValuesHolder.ofFloat("scaleY", 1f, 1.06f),
            android.animation.PropertyValuesHolder.ofFloat("rotation", rot, rot + 2.5f));
        a.setDuration(400);
        a.setRepeatCount(android.animation.ValueAnimator.INFINITE);
        a.setRepeatMode(android.animation.ValueAnimator.REVERSE);
        a.setInterpolator(new android.view.animation.AccelerateDecelerateInterpolator());
        a.start();
    }

    /* ===== música del launcher («Campaign Trail Fiasco», hecha para el port) ===== */
    private boolean musicOn() { return prefs.getBoolean("musica", true); }
    private String musicLabel() { return musicOn() ? "MÚSICA: SÍ" : "MÚSICA: NO"; }

    private void startMusic() {
        if (!musicOn() || loading) return;
        try {
            if (music == null) {
                int id = getResources().getIdentifier("musica_launcher", "raw", getPackageName());
                if (id == 0) return;
                music = android.media.MediaPlayer.create(this, id);
                if (music == null) return;
                music.setLooping(true);
                music.setVolume(0.6f, 0.6f);
            }
            if (!music.isPlaying()) music.start();
        } catch (Exception e) { NotAHeroApp.trace("música: " + e); }
    }

    private void stopMusic(boolean release) {
        try {
            if (music != null) {
                if (music.isPlaying()) music.pause();
                if (release) { music.release(); music = null; }
            }
        } catch (Exception e) { }
    }

    private void toggleMusic() {
        prefs.edit().putBoolean("musica", !musicOn()).apply();
        mMusica.setText(musicLabel());
        if (musicOn()) startMusic(); else stopMusic(false);
    }

    @Override
    protected void onPause() {
        super.onPause();
        stopMusic(false);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        stopMusic(true);
    }

    /* ===== paneles de opciones ===== */
    private LinearLayout column() {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setGravity(Gravity.CENTER_HORIZONTAL);
        return c;
    }

    /* abre un panel con título, contenido y VOLVER */
    private void openPanel(String title, View content, Button opener) {
        subOpener = opener;
        sub.removeAllViews();
        int m = Math.round(screenH * 0.03f);
        LinearLayout box = column();
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.argb(235, 34, 0, 44));
        bg.setStroke(Math.max(3, screenH / 180), Color.rgb(255, 230, 0));
        box.setBackground(bg);
        box.setPadding(m, m / 2, m, m);
        TextView t = new TextView(this);
        t.setText(title);
        t.setTextColor(Color.rgb(255, 230, 0));
        t.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        t.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.05f);
        t.setShadowLayer(1f, 3f, 3f, Color.BLACK);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, 0, 0, m / 3);
        box.addView(t, new LinearLayout.LayoutParams(-1, -2));
        box.addView(content, new LinearLayout.LayoutParams(-2, -2));
        Button back = action("VOLVER", null, new View.OnClickListener() { public void onClick(View v) { closePanel(); } });
        LinearLayout.LayoutParams blp = (LinearLayout.LayoutParams) back.getLayoutParams();
        blp.gravity = Gravity.CENTER_HORIZONTAL;
        blp.topMargin = m / 2;
        box.addView(back, blp);
        sub.addView(box, new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        sub.setVisibility(View.VISIBLE);
        options.setVisibility(View.INVISIBLE);
        /* foco en la primera opción, para el mando */
        View first = content.focusSearch(View.FOCUS_DOWN);
        View f0 = findFirstFocusable(content);
        if (f0 != null) f0.requestFocus(); else if (first != null) first.requestFocus();
    }

    private View findFirstFocusable(View v) {
        if (v instanceof Button) return v;
        if (v instanceof android.view.ViewGroup) {
            android.view.ViewGroup g = (android.view.ViewGroup) v;
            for (int i = 0; i < g.getChildCount(); i++) { View r = findFirstFocusable(g.getChildAt(i)); if (r != null) return r; }
        }
        return null;
    }

    private void closePanel() {
        if (backTo != null) { Runnable r = backTo; backTo = null; r.run(); return; }
        sub.setVisibility(View.GONE);
        sub.removeAllViews();
        previewView = null;
        options.setVisibility(View.VISIBLE);
        if (subOpener != null) subOpener.requestFocus(); else play.requestFocus();
    }

    @Override
    public void onBackPressed() {
        if (sub != null && sub.getVisibility() == View.VISIBLE) { closePanel(); return; }
        super.onBackPressed();
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        /* B del mando cierra el panel */
        if (e.getKeyCode() == KeyEvent.KEYCODE_BUTTON_B && sub != null && sub.getVisibility() == View.VISIBLE) {
            if (e.getAction() == KeyEvent.ACTION_UP) closePanel();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    /* AJUSTES agrupa IMAGEN, CONTROLES y JUEGO (antes eran tres botones del menú principal) */
    private void openAjustes() {
        backTo = null;
        LinearLayout opts = column();
        final Runnable back = new Runnable() { public void run() { openAjustes(); } };
        mImagen = action("IMAGEN", "idioma, filtros, color", new View.OnClickListener() { public void onClick(View v) { backTo = back; openImagen(); } });
        mControles = action("CONTROLES", "táctiles y vibración", new View.OnClickListener() { public void onClick(View v) { backTo = back; openControles(); } });
        mJuego = action("JUEGO", "dificultad, zoom, trucos", new View.OnClickListener() { public void onClick(View v) { backTo = back; openJuego(); } });
        opts.addView(mImagen);
        opts.addView(mControles);
        opts.addView(mJuego);
        openPanel("AJUSTES", opts, mAjustes);
    }

    /* ===== extras de la edición especial: el cómic y el libro de arte en PDF (cada uno pone el suyo) ===== */
    private static final int EXTRA_COMIC = 0, EXTRA_ARTE = 1;
    private static final String[] EXTRA_FILE = { "Comic.pdf", "LibroDeArte.pdf" };
    private static final String[] EXTRA_TITLE = { "CÓMIC", "LIBRO DE ARTE" };
    private static final int PICK_PDF = 8;
    private int pickingExtra;

    private File extraDir() { return new File(Environment.getExternalStorageDirectory(), "NotAHero/Extras"); }

    /* el PDF importado; si no hay, se busca uno en la carpeta del juego (la edición especial de Steam trae el
     * libro de arte junto al juego) */
    private File extraFile(int kind) {
        File f = new File(extraDir(), EXTRA_FILE[kind]);
        if (f.isFile()) return f;
        if (game != null) {
            File found = findPdf(game, kind, 0);
            if (found != null) return found;
        }
        return null;
    }

    private File findPdf(File dir, int kind, int depth) {
        File[] l = dir.listFiles();
        if (l == null || depth > 2) return null;
        for (File f : l) {
            String n = f.getName().toLowerCase(Locale.ROOT);
            if (f.isFile() && n.endsWith(".pdf")) {
                boolean art = n.contains("art");
                boolean comic = n.contains("comic") || n.contains("cómic") || n.contains("episod");
                if ((kind == EXTRA_ARTE && art) || (kind == EXTRA_COMIC && comic)) return f;
            }
        }
        for (File f : l) if (f.isDirectory() && !f.getName().startsWith(".")) { File r = findPdf(f, kind, depth + 1); if (r != null) return r; }
        return null;
    }

    private void openExtra(final int kind) {
        backTo = null;
        LinearLayout opts = column();
        final File f = extraFile(kind);
        TextView note = new TextView(this);
        if (f != null) {
            opts.addView(action("LEER", null, new View.OnClickListener() { public void onClick(View v) { readExtra(kind); } }));
            opts.addView(action("CAMBIAR PDF", "elegir otro archivo", new View.OnClickListener() { public void onClick(View v) { pickPdf(kind); } }));
            note.setText("Archivo: " + f.getName() + "\n\nL1/R1 o tocar los lados: pasar página. A o doble toque: zoom. "
                + (kind == EXTRA_COMIC ? "Y: ver una o dos páginas a la vez. " : "") + "B: volver.");
        } else {
            opts.addView(action("IMPORTAR PDF", "elegir archivo", new View.OnClickListener() { public void onClick(View v) { pickPdf(kind); } }));
            note.setText(kind == EXTRA_COMIC
                ? "Importa el PDF del cómic «Episodio cero» de la edición especial del juego. Se copia en NotAHero/Extras."
                : "Importa el PDF del libro de arte digital de la edición especial del juego. Se copia en NotAHero/Extras.");
        }
        note.setTextColor(Color.rgb(220, 200, 230));
        note.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.03f);
        note.setGravity(Gravity.CENTER);
        note.setPadding(0, screenH / 50, 0, 0);
        LinearLayout all = column();
        all.addView(opts);
        all.addView(note, new LinearLayout.LayoutParams(Math.round(Math.min(screenW * 0.7f, btnW * 2.1f)), -2));
        openPanel(EXTRA_TITLE[kind], all, kind == EXTRA_COMIC ? mComic : mArte);
    }

    private void readExtra(int kind) {
        File f = extraFile(kind);
        if (f == null) return;
        Intent i = new Intent(this, PdfActivity.class);
        i.putExtra("path", f.getAbsolutePath());
        i.putExtra("title", EXTRA_FILE[kind]);
        i.putExtra("double", false);
        startActivity(i);
    }

    private void pickPdf(int kind) {
        pickingExtra = kind;
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("application/pdf");
        try { startActivityForResult(i, PICK_PDF); } catch (Exception e) { toast("No hay selector de archivos."); }
    }

    private void importPdf(final Uri uri) {
        final int kind = pickingExtra;
        toast("Copiando el PDF...");
        new Thread(new Runnable() { public void run() {
            String msg;
            try {
                InputStream in = getContentResolver().openInputStream(uri);
                byte[] head = new byte[5];
                java.io.BufferedInputStream bin = new java.io.BufferedInputStream(in);
                bin.mark(16);
                int n = bin.read(head);
                bin.reset();
                if (n < 5 || !new String(head, "ISO-8859-1").startsWith("%PDF")) { bin.close(); msg = "Ese archivo no es un PDF."; }
                else {
                    File dir = extraDir();
                    dir.mkdirs();
                    File tmp = new File(dir, EXTRA_FILE[kind] + ".tmp");
                    copy(bin, new FileOutputStream(tmp));
                    File dst = new File(dir, EXTRA_FILE[kind]);
                    dst.delete();
                    msg = tmp.renameTo(dst) ? "PDF importado." : "No se pudo guardar el PDF.";
                }
            } catch (Exception e) { msg = "No se pudo importar: " + e.getMessage(); }
            final String fm = msg;
            runOnUiThread(new Runnable() { public void run() {
                toast(fm);
                if (sub.getVisibility() == View.VISIBLE) openExtra(kind);
            } });
        } }).start();
    }

    private void openImagen() {
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.HORIZONTAL);
        content.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout opts = column();
        opts.addView(cycler("Idioma", "lang", LANG_ID, LANG_NAME, "auto"));
        opts.addView(cycler("Pantalla", "scale", SCALE_ID, SCALE_NAME, "0"));
        opts.addView(cycler("Filtro", "filter", FILTER_ID, FILTER_NAME, defaultFilter()));
        opts.addView(cycler("Colores", "color", COLOR_ID, COLOR_NAME, "normal"));
        opts.addView(cycler("Brillo", "bright", BRIGHT_ID, BRIGHT_NAME, "0"));
        content.addView(opts);
        /* vista previa a la derecha */
        LinearLayout pv = column();
        int pw = Math.round(Math.min(screenW * 0.4f, screenH * 0.72f)), ph = Math.round(pw * 450f / 700f);
        previewView = new ImageView(this);
        previewView.setScaleType(ImageView.ScaleType.FIT_XY);
        GradientDrawable fr = new GradientDrawable();
        fr.setColor(Color.BLACK);
        fr.setStroke(Math.max(2, screenH / 300), Color.rgb(150, 30, 166));
        previewView.setBackground(fr);
        int pad = Math.max(2, screenH / 300);
        previewView.setPadding(pad, pad, pad, pad);
        pv.addView(previewView, new LinearLayout.LayoutParams(pw, ph));
        previewNote = new TextView(this);
        previewNote.setTextColor(Color.rgb(220, 200, 230));
        previewNote.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.026f);
        previewNote.setGravity(Gravity.CENTER);
        previewNote.setPadding(0, screenH / 80, 0, 0);
        pv.addView(previewNote, new LinearLayout.LayoutParams(pw, -2));
        LinearLayout.LayoutParams pvl = new LinearLayout.LayoutParams(-2, -2);
        pvl.leftMargin = Math.round(screenH * 0.04f);
        content.addView(pv, pvl);
        if (preview == null) preview = new Preview();
        preview.load(this);
        previewNote.setText("Vista previa ampliada");
        previewSize = new int[] { pw - 2 * pad, ph - 2 * pad };
        openPanel("IMAGEN", content, mImagen);
        updatePreview();
    }

    private int[] previewSize;
    private int previewGen;

    private void optionChanged() { updatePreview(); }

    /* recalcula la vista previa fuera del hilo de la interfaz */
    private void updatePreview() {
        if (previewView == null || preview == null || previewSize == null) return;
        final String f = prefs.getString("filter", defaultFilter()), c = prefs.getString("color", "normal");
        int b0 = 0;
        try { b0 = Integer.parseInt(prefs.getString("bright", "0")); } catch (Exception e) { }
        final int b = b0, gen = ++previewGen;
        final int w = previewSize[0], h = previewSize[1];
        final ImageView iv = previewView;
        new Thread(new Runnable() { public void run() {
            final android.graphics.Bitmap bm;
            synchronized (preview) { bm = preview.render(w, h, f, c, b); }
            runOnUiThread(new Runnable() { public void run() { if (gen == previewGen && iv == previewView && bm != null) iv.setImageBitmap(bm); } });
        } }).start();
    }

    private void openControles() {
        LinearLayout opts = column();
        opts.addView(cycler("Táctiles", "touch", TOUCH_ID, TOUCH_NAME, "auto"));
        opts.addView(cycler("Tamaño", "tsize", TSIZE_ID, TSIZE_NAME, "0.52"));
        opts.addView(cycler("Transparencia", "talpha", TALPHA_ID, TALPHA_NAME, "150"));
        opts.addView(cycler("Vibración", "vibrate", VIB_ID, VIB_NAME, "1"));
        openPanel("CONTROLES", opts, mControles);
    }

    private void openJuego() {
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout a = column(), b = column();
        a.addView(cycler("Dificultad", "diff", DIFF_ID, DIFF_NAME, "normal"));
        a.addView(cycler("Diálogos", "dialog", DIALOG_ID, DIALOG_NAME, "1"));
        a.addView(cycler("Zoom", "zoom", ZOOM_ID, ZOOM_NAME, "1"));
        a.addView(cycler("Zoom de visión", "zbtn", ZBTN_ID, ZBTN_NAME, "ambos"));
        a.addView(cycler("Barra inferior", "hud", HUD_ID, HUD_NAME, "mini"));
        b.addView(cycler("Invulnerable", "god", ONOFF_ID, ONOFF_NAME, "0"));
        b.addView(cycler("Munición infinita", "ammo", ONOFF_ID, ONOFF_NAME, "0"));
        b.addView(cycler("Captura", "shot", SHOT_ID, SHOT_NAME, "l3"));
        b.addView(cycler("Ritmo", "pace", PACE_ID, PACE_NAME, "auto"));
        content.addView(a);
        LinearLayout.LayoutParams bl = new LinearLayout.LayoutParams(-2, -2);
        bl.leftMargin = Math.round(screenH * 0.03f);
        content.addView(b, bl);
        LinearLayout all = column();
        all.addView(content);
        TextView note = new TextView(this);
        note.setText("Zoom: stick derecho o R2/L2. Zoom de visión: ajusta el zoom a lo que ven los enemigos. Captura: se guarda en NotAHero/Capturas.\nMando de serie: Y disparo, B deslizar, A lanzar, X recargar, L1 cámara lenta (R1 queda libre para el zoom). Si pones la captura en L1, cambia la cámara lenta en las opciones del juego.\nRitmo: Auto quita la espera del juego en pantallas de 60 Hz (menos tirones).");
        note.setTextColor(Color.rgb(220, 200, 230));
        note.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.026f);
        note.setGravity(Gravity.CENTER);
        note.setPadding(0, screenH / 60, 0, 0);
        all.addView(note, new LinearLayout.LayoutParams(Math.round(btnW * 2.1f), -2));
        openPanel("JUEGO", all, mJuego);
    }

    /* créditos: el juego, su editora y el port */
    private void openCreditos() {
        LinearLayout all = column();
        String[][] lines = {
            { "NOT A HERO", "" },
            { "Desarrollado por", "Roll7" },
            { "Editado por", "Devolver Digital" },
            { "Motor de la versión de Linux (Chowdren)", "Mathias Kaerlev" },
            { "Port nativo para Android", "-Ported by Juanmote-" },
            { "Super Definitive Snazzy Edition", "rótulo, launcher y música «Campaign Trail Fiasco» hechos para el port" },
            { "Extras", "cómic «Episodio cero» y libro de arte de la edición especial (traducción del libro de arte para el port)" },
            { "Bibliotecas", "SDL2 · gl4es · OpenAL Soft · zlib" },
        };
        android.widget.ScrollView sv = new android.widget.ScrollView(this);
        LinearLayout list = column();
        for (String[] l : lines) {
            TextView a = new TextView(this);
            a.setText(l[0]);
            a.setGravity(Gravity.CENTER);
            a.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
            boolean head = l[1].length() == 0;
            a.setTextColor(head ? Color.WHITE : Color.rgb(255, 230, 0));
            a.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * (head ? 0.05f : 0.028f));
            a.setPadding(0, screenH / 60, 0, 0);
            list.addView(a, new LinearLayout.LayoutParams(-1, -2));
            if (head) continue;
            TextView b = new TextView(this);
            b.setText(l[1]);
            b.setGravity(Gravity.CENTER);
            b.setTextColor(Color.WHITE);
            b.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * (l[1].startsWith("-Ported") ? 0.045f : 0.036f));
            list.addView(b, new LinearLayout.LayoutParams(-1, -2));
        }
        TextView n = new TextView(this);
        n.setText("Not a Hero © Roll7 / Devolver Digital. Este port no incluye archivos del juego: necesita tu copia de Steam (versión de Linux).");
        n.setTextColor(Color.rgb(220, 200, 230));
        n.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.024f);
        n.setGravity(Gravity.CENTER);
        n.setPadding(0, screenH / 40, 0, 0);
        list.addView(n, new LinearLayout.LayoutParams(-1, -2));
        sv.addView(list);
        int w = Math.round(Math.min(screenW * 0.8f, screenH * 1.1f));
        all.addView(sv, new LinearLayout.LayoutParams(w, Math.round(screenH * 0.55f)));
        openPanel("CRÉDITOS", all, mCreditos);
    }

    private int skinChar;
    private void openSkins() {
        SkinEditor ed = new SkinEditor(this, prefs, game, screenW, screenH, btnH, btnW);
        View v = ed.build(skinChar);
        openPanel("SKINS", v, mSkins);
        if (ed.firstFocus() != null) ed.firstFocus().requestFocus();
    }

    /* lista de logros: desbloqueados en amarillo con la fecha, el resto en gris */
    private void openLogros() {
        java.util.Map<String, String> got = Achievements.unlocked(this);
        int n = 0;
        for (String id : Achievements.ID) if (got.containsKey(id)) n++;
        LinearLayout all = column();
        TextView count = new TextView(this);
        count.setText(n + " de " + Achievements.ID.length + " desbloqueados");
        count.setTextColor(Color.WHITE);
        count.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.032f);
        count.setGravity(Gravity.CENTER);
        count.setPadding(0, 0, 0, screenH / 80);
        all.addView(count, new LinearLayout.LayoutParams(-1, -2));
        android.widget.ScrollView sv = new android.widget.ScrollView(this);
        sv.setVerticalScrollBarEnabled(true);
        LinearLayout list = column();
        int rowW = Math.round(Math.min(screenW * 0.7f, screenH * 1.25f));
        for (int i = 0; i < Achievements.ID.length; i++) {
            boolean ok = got.containsKey(Achievements.ID[i]);
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setFocusable(true);
            final GradientDrawable rb = new GradientDrawable();
            rb.setColor(Color.argb(ok ? 90 : 40, 255, 255, 255));
            rb.setCornerRadius(screenH * 0.01f);
            row.setBackground(rb);
            row.setOnFocusChangeListener(new View.OnFocusChangeListener() { public void onFocusChange(View v, boolean f) {
                rb.setStroke(f ? Math.max(3, screenH / 200) : 0, Color.rgb(255, 230, 0));
            } });
            int pad = Math.round(screenH * 0.012f);
            row.setPadding(pad, pad, pad, pad);
            int is = Math.round(screenH * 0.085f);
            LinearLayout.LayoutParams il = new LinearLayout.LayoutParams(is, is);
            il.rightMargin = pad;
            row.addView(Achievements.icon(this, Achievements.ID[i], ok, is), il);
            TextView t = new TextView(this);
            String d = Achievements.DESC[i] + (ok ? "\nConseguido: " + got.get(Achievements.ID[i]) : "");
            SpannableString ss = new SpannableString(Achievements.NAME[i] + "\n" + d);
            int nl = Achievements.NAME[i].length();
            ss.setSpan(new ForegroundColorSpan(ok ? Color.rgb(255, 230, 0) : Color.rgb(200, 190, 205)), 0, nl, 0);
            ss.setSpan(new android.text.style.StyleSpan(Typeface.BOLD), 0, nl, 0);
            ss.setSpan(new RelativeSizeSpan(0.8f), nl, ss.length(), 0);
            t.setText(ss);
            t.setTextColor(ok ? Color.WHITE : Color.rgb(160, 150, 165));
            t.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.032f);
            row.addView(t, new LinearLayout.LayoutParams(0, -2, 1f));
            LinearLayout.LayoutParams rl = new LinearLayout.LayoutParams(rowW, -2);
            rl.bottomMargin = screenH / 120;
            list.addView(row, rl);
        }
        sv.addView(list);
        all.addView(sv, new LinearLayout.LayoutParams(-2, Math.round(screenH * 0.58f)));
        openPanel("LOGROS", all, mLogros);
        if (list.getChildCount() > 0) list.getChildAt(0).requestFocus();
    }

    private void openPartida() {
        LinearLayout opts = column();
        opts.addView(cycler("Perfil", "profile", PROFILE_ID, PROFILE_NAME, "principal"));
        opts.addView(action("Exportar", "copia a Descargas", new View.OnClickListener() { public void onClick(View v) { exportSave(); } }));
        opts.addView(action("Importar", "elegir archivo", new View.OnClickListener() { public void onClick(View v) { importSave(); } }));
        LinearLayout all = column();
        all.addView(opts);
        TextView note = new TextView(this);
        note.setText("Todo desbloqueado: partida aparte con todos los personajes y niveles (también el DLC). La principal no se toca. Con este perfil no se consiguen logros.\nExportar e importar usan el perfil elegido.");
        note.setTextColor(Color.rgb(220, 200, 230));
        note.setTextSize(TypedValue.COMPLEX_UNIT_PX, screenH * 0.026f);
        note.setGravity(Gravity.CENTER);
        note.setPadding(0, screenH / 60, 0, 0);
        all.addView(note, new LinearLayout.LayoutParams(Math.round(btnW * 2.1f), -2));
        openPanel("PARTIDA", all, mPartida);
    }

    /* antes solo había "suavizado / píxel duro" (clave smooth) */
    private String defaultFilter() { return "0".equals(prefs.getString("smooth", "1")) ? "sharp" : "smooth"; }

    private void hideBars() { Immersive.apply(this); }

    @Override
    public void onWindowFocusChanged(boolean f) {
        super.onWindowFocusChanged(f);
        if (f) hideBars();
    }

    @Override
    protected void onResume() {
        super.onResume();
        hideBars();
        check();
        startMusic();
        NotAHeroApp.trace("launcher: visible (" + (panel.getVisibility() == View.VISIBLE ? info.getText().toString().split("\n")[0] : "opciones") + ")");
    }

    private File game;

    private void check() {
        options.setVisibility(View.GONE);
        if (sub.getVisibility() == View.VISIBLE && hasAccess() && findGame() != null) { options.setVisibility(View.INVISIBLE); return; }
        panel.setVisibility(View.VISIBLE);
        retryButton.setVisibility(View.VISIBLE);
        if (!hasAccess()) {
            info.setText("Not a Hero necesita acceso a los archivos para leer los datos del juego.\n\nConcede el permiso \"Acceso a todos los archivos\" y vuelve a la app.");
            if (Build.VERSION.SDK_INT >= 30) {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
                } catch (Exception e) {
                    startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                }
            } else {
                requestPermissions(new String[] { android.Manifest.permission.READ_EXTERNAL_STORAGE, android.Manifest.permission.WRITE_EXTERNAL_STORAGE }, 1);
            }
            return;
        }
        game = findGame();
        if (game == null) {
            info.setText("No encuentro los archivos del juego.\n\nCopia el contenido de la versión LINUX de Not a Hero (Steam) en:\n\n"
                + candidates()[0].getAbsolutePath() + "\n\nDebe quedar así:\n  NotAHero/Assets.dat\n  NotAHero/bin64/Chowdren\n  NotAHero/Audio, Bin, Src, menu...\n\n"
                + "(En Steam: Propiedades > Compatibilidad > forzar Steam Linux Runtime, o descarga el depot de Linux).");
            return;
        }
        if (loading) return;
        panel.setVisibility(View.GONE);
        if (sub.getVisibility() == View.VISIBLE) return; /* volviendo del selector de archivos: el panel sigue abierto */
        options.setVisibility(View.VISIBLE);
        play.requestFocus();
    }

    private void launch() {
        if (loading || game == null) return;
        loading = true;
        stopMusic(true);
        options.setVisibility(View.GONE);
        panel.setVisibility(View.VISIBLE);
        retryButton.setVisibility(View.GONE);
        final File g = game;
        String lang = prefs.getString("lang", "auto");
        if (lang.equals("auto")) lang = systemLanguage();
        NotAHeroApp.trace("JUGAR pulsado");
        seedUnlockedProfile();
        final String fFilter = prefs.getString("filter", defaultFilter());
        /* el escalado propio del juego solo se usa con "Suavizado"; con los demás se apaga (lo hace el shader o es píxel duro) */
        final String fLang = lang, fScale = prefs.getString("scale", "0"), fSmooth = fFilter.equals("smooth") ? "1" : "0";
        info.setText("Cargando Not a Hero...\n\n(la primera vez puede tardar un poco)");
        /* las librerías se cargan aquí, fuera del hilo principal: libmain es muy grande y
         * cargarla en el hilo de la interfaz dejaba la pantalla en negro hasta el aviso de "esperar o cerrar" */
        new Thread(new Runnable() { public void run() {
            String err = null;
            File logdir = getExternalFilesDir(null);
            try {
                NotAHeroActivity.startLogcat(logdir, g);
                for (String lib : new String[] { "SDL2", "openal", "main" }) {
                    NotAHeroApp.trace("cargando lib" + lib + ".so");
                    System.loadLibrary(lib);
                }
                NotAHeroApp.trace("librerías cargadas");
            } catch (Throwable t) {
                err = t.toString();
                NotAHeroActivity.writeText(new File(logdir, "notahero_error.txt"), err);
                NotAHeroActivity.writeText(new File(g, "notahero_error.txt"), err);
            }
            final String e = err;
            runOnUiThread(new Runnable() { public void run() {
                if (e != null) { loading = false; info.setText("Error cargando las librerías:\n\n" + e); retryButton.setVisibility(View.VISIBLE); return; }
                Intent i = new Intent(LauncherActivity.this, NotAHeroActivity.class);
                i.putExtra("gamedir", g.getAbsolutePath());
                i.putExtra("lang", fLang);
                i.putExtra("scale", fScale);
                i.putExtra("smooth", fSmooth);
                i.putExtra("filter", fFilter);
                i.putExtra("color", prefs.getString("color", "normal"));
                i.putExtra("bright", prefs.getString("bright", "0"));
                for (String k : new String[] { "touch", "tsize", "talpha", "vibrate" }) i.putExtra(k, prefs.getString(k, ""));
                i.putExtra("ff", "0"); /* avance rápido aparcado: los gatillos son del zoom */
                i.putExtra("zoom", prefs.getString("zoom", "1"));
                i.putExtra("dialog", prefs.getString("dialog", "1"));
                i.putExtra("god", prefs.getString("god", "0"));
                i.putExtra("ammo", prefs.getString("ammo", "0"));
                i.putExtra("hud", prefs.getString("hud", "mini"));
                i.putExtra("zbtn", prefs.getString("zbtn", "ambos"));
                i.putExtra("shot", prefs.getString("shot", "l3"));
                i.putExtra("diff", prefs.getString("diff", "normal"));
                i.putExtra("profile", prefs.getString("profile", "principal"));
                i.putExtra("pace", prefs.getString("pace", "auto"));
                SkinEditor.writeFile(LauncherActivity.this, prefs);
                startActivity(i);
                finish();
            } });
        } }).start();
    }
}
