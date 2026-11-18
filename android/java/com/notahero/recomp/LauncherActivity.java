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
    private LinearLayout options;
    private Button play;
    private boolean loading;
    private SharedPreferences prefs;

    /* idioma: nombre que espera el juego (como lo daría Steam) y nombre visible */
    private static final String[] LANG_ID = { "auto", "Spanish", "English", "French", "German", "Italian", "Portuguese", "Russian", "Polish", "Japanese" };
    private static final String[] LANG_NAME = { "Automático", "Español", "English", "Français", "Deutsch", "Italiano", "Português", "Русский", "Polski", "日本語" };
    /* escalado: valores del juego 0 ajustar, 1 entero, 2 estirar */
    private static final String[] SCALE_ID = { "0", "1", "2" };
    private static final String[] SCALE_NAME = { "Ajustar", "Píxel perfecto", "Estirar" };
    private static final String[] SMOOTH_ID = { "1", "0" };
    private static final String[] SMOOTH_NAME = { "Suavizado", "Píxel duro" };
    private static final String[] TOUCH_ID = { "auto", "always", "off" };
    private static final String[] TOUCH_NAME = { "Automáticos", "Siempre", "Desactivados" };
    private static final String[] TSIZE_ID = { "0.42", "0.52", "0.64" };
    private static final String[] TSIZE_NAME = { "Pequeños", "Medianos", "Grandes" };
    private static final String[] TALPHA_ID = { "90", "150", "210" };
    private static final String[] TALPHA_NAME = { "Mucha", "Media", "Poca" };
    /* 1 completa (también al deslizar y recargar), 2 solo la que pide el juego, 0 nada */
    private static final String[] VIB_ID = { "1", "2", "0" };
    private static final String[] VIB_NAME = { "Completa", "Solo del juego", "Desactivada" };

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

    private int btnH, btnW, screenW;

    /* botón que va rotando entre valores (cómodo con mando: A para cambiar) */
    private Button cycler(final String label, final String key, final String[] ids, final String[] names, String def) {
        final BunnyButton b = new BunnyButton(this, false, btnH);
        b.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.2f);
        final int[] cur = { indexOf(ids, prefs.getString(key, def)) };
        b.setText(text(label, names[cur[0]]));
        b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            cur[0] = (cur[0] + 1) % ids.length;
            prefs.edit().putString(key, ids[cur[0]]).apply();
            b.setText(text(label, names[cur[0]]));
        } });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(btnW, btnH);
        lp.setMargins(0, btnH / 12, 0, btnH / 12);
        b.setLayoutParams(lp);
        return b;
    }

    /* nombre de la opción pequeño y en amarillo, valor debajo */
    private static CharSequence text(String label, String value) {
        SpannableString s = new SpannableString(label.toUpperCase() + "\n" + value);
        int n = label.length();
        s.setSpan(new RelativeSizeSpan(0.78f), 0, n, 0);
        s.setSpan(new ForegroundColorSpan(Color.rgb(255, 230, 0)), 0, n, 0);
        return s;
    }

    private LinearLayout group(String title) {
        LinearLayout g = new LinearLayout(this);
        g.setOrientation(LinearLayout.VERTICAL);
        g.setGravity(Gravity.CENTER_HORIZONTAL);
        TextView t = new TextView(this);
        t.setText(title);
        t.setTextColor(Color.BLACK);
        t.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        t.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.24f);
        t.setGravity(Gravity.CENTER);
        g.addView(t);
        return g;
    }

    /* botón de acción (no cambia de valor) */
    private Button action(String label, String sub, View.OnClickListener l) {
        BunnyButton b = new BunnyButton(this, false, btnH);
        b.setTextSize(TypedValue.COMPLEX_UNIT_PX, btnH * 0.2f);
        b.setText(text(sub, label));
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(btnW, btnH);
        lp.setMargins(0, btnH / 12, 0, btnH / 12);
        b.setLayoutParams(lp);
        return b;
    }

    /* ===== partida: el juego la guarda en Bin/Profile.ini (progreso, estadísticas y botones) ===== */
    private File saveFile(boolean forWrite) {
        if (game == null) return null;
        for (String n : new String[] { "Bin/Profile.ini", "Bin/Profile.INI", "Bin/profile.ini" }) {
            File f = new File(game, n);
            if (f.isFile()) return f;
        }
        return forWrite ? new File(game, "Bin/Profile.ini") : null;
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
        NotAHeroApp.trace("launcher: abriendo");
        prefs = getSharedPreferences("opciones", MODE_PRIVATE);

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

        /* botones: en 16:9 columnas a los lados y JUGAR abajo en el centro, bajo el logo;
         * en 4:3 y 8:7 una franja abajo con los dos grupos y JUGAR en medio */
        btnH = Math.round(sh * (wide ? 0.105f : 0.075f));
        btnW = Math.round(wide ? sw * 0.19f : sw * 0.27f);

        LinearLayout imagen = group("IMAGEN");
        imagen.addView(cycler("Idioma", "lang", LANG_ID, LANG_NAME, "auto"));
        imagen.addView(cycler("Pantalla", "scale", SCALE_ID, SCALE_NAME, "0"));
        imagen.addView(cycler("Filtro", "smooth", SMOOTH_ID, SMOOTH_NAME, "1"));
        LinearLayout partida = group("PARTIDA");
        partida.addView(action("Exportar", "copia a Descargas", new View.OnClickListener() { public void onClick(View v) { exportSave(); } }));
        partida.addView(action("Importar", "elegir archivo", new View.OnClickListener() { public void onClick(View v) { importSave(); } }));
        LinearLayout controles = group("CONTROLES");
        controles.addView(cycler("Táctiles", "touch", TOUCH_ID, TOUCH_NAME, "auto"));
        controles.addView(cycler("Tamaño", "tsize", TSIZE_ID, TSIZE_NAME, "0.52"));
        controles.addView(cycler("Transparencia", "talpha", TALPHA_ID, TALPHA_NAME, "150"));
        controles.addView(cycler("Vibración", "vibrate", VIB_ID, VIB_NAME, "1"));

        int playH = Math.round(sh * (wide ? 0.14f : 0.12f));
        play = new BunnyButton(this, true, playH);
        play.setText("JUGAR");
        play.setTextSize(TypedValue.COMPLEX_UNIT_PX, playH * 0.34f);
        play.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { launch(); } });
        int playW = Math.round(sw * (wide ? 0.24f : 0.26f));

        options = new LinearLayout(this);
        int m = Math.round(sh * 0.025f);
        if (wide) {
            options.setOrientation(LinearLayout.HORIZONTAL);
            options.setPadding(m, m, m, m);
            imagen.setGravity(Gravity.CENTER);
            controles.setGravity(Gravity.CENTER);
            LinearLayout left = new LinearLayout(this);
            left.setOrientation(LinearLayout.VERTICAL);
            left.setGravity(Gravity.CENTER);
            left.addView(imagen);
            View gap = new View(this);
            left.addView(gap, new LinearLayout.LayoutParams(1, btnH / 4));
            left.addView(partida);
            options.addView(left, new LinearLayout.LayoutParams(-2, -1));
            FrameLayout mid = new FrameLayout(this);
            mid.addView(play, new FrameLayout.LayoutParams(playW, playH, Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));
            options.addView(mid, new LinearLayout.LayoutParams(0, -1, 1));
            options.addView(controles, new LinearLayout.LayoutParams(-2, -1));
        } else {
            options.setOrientation(LinearLayout.VERTICAL);
            options.setPadding(m, 0, m, m);
            options.addView(new View(this), new LinearLayout.LayoutParams(-1, 0, 1));
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.BOTTOM);
            /* 4 botones en la columna de controles: se reparten en dos columnas para que quepan */
            controles = twoCols(controles);
            imagen = twoCols(imagen);
            partida = twoCols(partida);
            LinearLayout left = new LinearLayout(this);
            left.setOrientation(LinearLayout.VERTICAL);
            left.setGravity(Gravity.CENTER_HORIZONTAL);
            left.addView(imagen);
            left.addView(partida);
            row.addView(left, new LinearLayout.LayoutParams(0, -2, 1));
            FrameLayout mid = new FrameLayout(this);
            mid.addView(play, new FrameLayout.LayoutParams(playW, playH, Gravity.CENTER));
            row.addView(mid, new LinearLayout.LayoutParams(playW + 2 * m, Math.round(sh * 0.3f)));
            row.addView(controles, new LinearLayout.LayoutParams(0, -2, 1));
            options.addView(row, new LinearLayout.LayoutParams(-1, -2));
        }
        root.addView(options, new FrameLayout.LayoutParams(-1, -1));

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

        /* ruta del juego, pequeña, abajo a la izquierda */
        status = new TextView(this);
        status.setTextColor(Color.GRAY);
        status.setTextSize(TypedValue.COMPLEX_UNIT_PX, sh * 0.02f);
        status.setPadding(m, 0, m, m / 3);
        root.addView(status, new FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM | Gravity.LEFT));

        setContentView(root);
        getExternalFilesDir(null); /* crea la carpeta de la app */
        new File(Environment.getExternalStorageDirectory(), "NotAHero").mkdirs();
        NotAHeroApp.trace("launcher: pantalla creada (" + sw + "x" + sh + ", fondo " + wp + ")");
    }
    private Button retryButton;
    private LinearLayout panel;
    private TextView status;

    /* reparte los botones de un grupo en dos columnas (título arriba) */
    private LinearLayout twoCols(LinearLayout g) {
        LinearLayout out = new LinearLayout(this);
        out.setOrientation(LinearLayout.VERTICAL);
        out.setGravity(Gravity.CENTER_HORIZONTAL);
        View title = g.getChildAt(0);
        g.removeViewAt(0);
        out.addView(title);
        LinearLayout row = null;
        int n = g.getChildCount();
        View[] kids = new View[n];
        for (int i = 0; i < n; i++) kids[i] = g.getChildAt(i);
        g.removeAllViews();
        for (int i = 0; i < n; i++) {
            if (i % 2 == 0) {
                row = new LinearLayout(this);
                row.setOrientation(LinearLayout.HORIZONTAL);
                row.setGravity(Gravity.CENTER);
                out.addView(row);
            }
            LinearLayout.LayoutParams lp = (LinearLayout.LayoutParams) kids[i].getLayoutParams();
            lp.width = Math.round(screenW * 0.145f);
            lp.setMargins(btnH / 12, btnH / 12, btnH / 12, btnH / 12);
            row.addView(kids[i], lp);
        }
        return out;
    }

    private void hideBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    @Override
    public void onWindowFocusChanged(boolean f) {
        super.onWindowFocusChanged(f);
        if (f) hideBars();
    }

    @Override
    protected void onResume() {
        super.onResume();
        check();
        NotAHeroApp.trace("launcher: visible (" + (panel.getVisibility() == View.VISIBLE ? info.getText().toString().split("\n")[0] : "opciones") + ")");
    }

    private File game;

    private void check() {
        options.setVisibility(View.GONE);
        panel.setVisibility(View.VISIBLE);
        retryButton.setVisibility(View.VISIBLE);
        status.setText("");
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
        status.setText("Juego: " + game.getAbsolutePath());
        panel.setVisibility(View.GONE);
        options.setVisibility(View.VISIBLE);
        play.requestFocus();
    }

    private void launch() {
        if (loading || game == null) return;
        loading = true;
        options.setVisibility(View.GONE);
        panel.setVisibility(View.VISIBLE);
        retryButton.setVisibility(View.GONE);
        final File g = game;
        String lang = prefs.getString("lang", "auto");
        if (lang.equals("auto")) lang = systemLanguage();
        NotAHeroApp.trace("JUGAR pulsado");
        final String fLang = lang, fScale = prefs.getString("scale", "0"), fSmooth = prefs.getString("smooth", "1");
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
                for (String k : new String[] { "touch", "tsize", "talpha", "vibrate" }) i.putExtra(k, prefs.getString(k, ""));
                startActivity(i);
                finish();
            } });
        } }).start();
    }
}
