package com.notahero.recomp;

import android.os.Bundle;
import java.io.File;
import java.io.FileOutputStream;
import org.libsdl.app.SDLActivity;

public class NotAHeroActivity extends SDLActivity {
    private static Process logcat;

    static void writeText(File f, String s) {
        try { FileOutputStream o = new FileOutputStream(f); o.write(s.getBytes("UTF-8")); o.close(); } catch (Throwable t) { }
    }

    /* copia del logcat de la app (errores de SDL, gl4es, EGL, cierres) en Android/data/.../files */
    static synchronized void startLogcat(File dir, File gamedir) {
        if (logcat != null) return;
        try {
            if (dir != null) dir.mkdirs();
            File out = new File(dir != null ? dir : gamedir, "notahero_logcat.txt");
            Runtime.getRuntime().exec(new String[] { "logcat", "-c" }).waitFor();
            logcat = Runtime.getRuntime().exec(new String[] { "logcat", "-v", "time", "-f", out.getAbsolutePath() });
        } catch (Throwable t) { }
    }

    @Override
    protected void onCreate(Bundle b) {
        String dir = getIntent().getStringExtra("gamedir");
        startLogcat(getExternalFilesDir(null), new File(dir != null ? dir : "/sdcard/NotAHero"));
        super.onCreate(b);
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "openal", "main" };
    }

    @Override
    protected String[] getArguments() {
        String dir = getIntent().getStringExtra("gamedir");
        File app = getExternalFilesDir(null);
        return new String[] { dir != null ? dir : "", app != null ? app.getAbsolutePath() : "",
            extra("lang"), extra("scale"), extra("smooth") };
    }

    private String extra(String k) {
        String v = getIntent().getStringExtra(k);
        return v != null ? v : "";
    }
}
