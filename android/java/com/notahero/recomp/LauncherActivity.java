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
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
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
    private static final String[] LANG_NAME = { "Automático (idioma del sistema)", "Español", "English", "Français", "Deutsch", "Italiano", "Português", "Русский", "Polski", "日本語" };
    /* escalado: valores del juego 0 ajustar, 1 entero, 2 estirar */
    private static final String[] SCALE_ID = { "0", "1", "2" };
    private static final String[] SCALE_NAME = { "Ajustar (mantiene la proporción, con bandas)", "Píxel perfecto (escala entera)", "Estirar a toda la pantalla" };
    private static final String[] SMOOTH_ID = { "1", "0" };
    private static final String[] SMOOTH_NAME = { "Suavizado del juego (nítido)", "Píxel duro (sin filtro)" };
    private static final String[] TOUCH_ID = { "auto", "always", "off" };
    private static final String[] TOUCH_NAME = { "Automáticos (se ocultan al usar el mando)", "Siempre visibles", "Desactivados" };
    private static final String[] TSIZE_ID = { "0.42", "0.52", "0.64" };
    private static final String[] TSIZE_NAME = { "Pequeños", "Medianos", "Grandes" };
    private static final String[] TALPHA_ID = { "90", "150", "210" };
    private static final String[] TALPHA_NAME = { "Muy transparentes", "Semitransparentes", "Poco transparentes" };
    private static final String[] VIB_ID = { "1", "0" };
    private static final String[] VIB_NAME = { "Activada", "Desactivada" };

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

    /* botón que va rotando entre valores (cómodo con mando: A para cambiar) */
    private Button cycler(final String label, final String key, final String[] ids, final String[] names, String def) {
        final Button b = new Button(this);
        b.setAllCaps(false);
        b.setTextSize(16);
        final int[] cur = { indexOf(ids, prefs.getString(key, def)) };
        b.setText(label + ":  " + names[cur[0]]);
        b.setOnClickListener(new View.OnClickListener() { public void onClick(View v) {
            cur[0] = (cur[0] + 1) % ids.length;
            prefs.edit().putString(key, ids[cur[0]]).apply();
            b.setText(label + ":  " + names[cur[0]]);
        } });
        return b;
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
        ScrollView sv = new ScrollView(this);
        sv.setBackgroundColor(Color.BLACK);
        sv.setFillViewport(true);
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setGravity(Gravity.CENTER);
        l.setPadding(48, 32, 48, 32);
        sv.addView(l);

        TextView title = new TextView(this);
        title.setText("NOT A HERO");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28);
        title.setGravity(Gravity.CENTER);
        l.addView(title);

        info = new TextView(this);
        info.setTextColor(Color.WHITE);
        info.setTextSize(16);
        info.setGravity(Gravity.CENTER);
        info.setPadding(0, 16, 0, 16);
        l.addView(info);

        options = new LinearLayout(this);
        options.setOrientation(LinearLayout.VERTICAL);
        options.addView(cycler("Idioma", "lang", LANG_ID, LANG_NAME, "auto"));
        options.addView(cycler("Pantalla", "scale", SCALE_ID, SCALE_NAME, "0"));
        options.addView(cycler("Filtro", "smooth", SMOOTH_ID, SMOOTH_NAME, "1"));
        options.addView(cycler("Controles táctiles", "touch", TOUCH_ID, TOUCH_NAME, "auto"));
        options.addView(cycler("Tamaño de los controles", "tsize", TSIZE_ID, TSIZE_NAME, "0.52"));
        options.addView(cycler("Transparencia", "talpha", TALPHA_ID, TALPHA_NAME, "150"));
        options.addView(cycler("Vibración", "vibrate", VIB_ID, VIB_NAME, "1"));
        play = new Button(this);
        play.setText("JUGAR");
        play.setTextSize(22);
        play.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { launch(); } });
        options.addView(play);
        l.addView(options);

        Button retry = new Button(this);
        retry.setText("Comprobar de nuevo");
        retry.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { check(); } });
        retryButton = retry;
        l.addView(retry);
        setContentView(sv);
        getExternalFilesDir(null); /* crea la carpeta de la app */
        new File(Environment.getExternalStorageDirectory(), "NotAHero").mkdirs();
        NotAHeroApp.trace("launcher: pantalla creada");
    }
    private Button retryButton;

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
        NotAHeroApp.trace("launcher: visible (" + info.getText().toString().split("\n")[0] + ")");
    }

    private File game;

    private void check() {
        options.setVisibility(View.GONE);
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
        info.setText("Juego encontrado en " + game.getAbsolutePath());
        retryButton.setVisibility(View.GONE);
        options.setVisibility(View.VISIBLE);
        play.requestFocus();
    }

    private void launch() {
        if (loading || game == null) return;
        loading = true;
        options.setVisibility(View.GONE);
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
                if (e != null) { loading = false; info.setText("Error cargando las librerías:\n\n" + e); return; }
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
