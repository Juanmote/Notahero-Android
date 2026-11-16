package com.notahero.recomp;

import android.app.Activity;
import android.content.Intent;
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
import android.widget.TextView;
import java.io.File;

/* Comprueba permisos y que estén los archivos del juego (versión Linux de Steam) */
public class LauncherActivity extends Activity {
    private TextView info;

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

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        l.setGravity(Gravity.CENTER);
        l.setBackgroundColor(Color.BLACK);
        l.setPadding(48, 48, 48, 48);
        info = new TextView(this);
        info.setTextColor(Color.WHITE);
        info.setTextSize(18);
        l.addView(info);
        Button retry = new Button(this);
        retry.setText("Comprobar de nuevo");
        retry.setOnClickListener(new View.OnClickListener() { public void onClick(View v) { check(); } });
        l.addView(retry);
        setContentView(l);
        File ext = getExternalFilesDir(null); /* crea la carpeta de la app */
        new File(Environment.getExternalStorageDirectory(), "NotAHero").mkdirs();
    }

    @Override
    protected void onResume() {
        super.onResume();
        check();
    }

    private void check() {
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
        File g = findGame();
        if (g == null) {
            info.setText("No encuentro los archivos del juego.\n\nCopia el contenido de la versión LINUX de Not a Hero (Steam) en:\n\n"
                + candidates()[0].getAbsolutePath() + "\n\nDebe quedar así:\n  NotAHero/Assets.dat\n  NotAHero/bin64/Chowdren\n  NotAHero/Audio, Bin, Src, menu...\n\n"
                + "(En Steam: Propiedades > Compatibilidad > forzar Steam Linux Runtime, o descarga el depot de Linux).");
            return;
        }
        Intent i = new Intent(this, NotAHeroActivity.class);
        i.putExtra("gamedir", g.getAbsolutePath());
        startActivity(i);
        finish();
    }
}
