package com.notahero.recomp;

import android.app.Application;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import java.io.File;
import java.io.FileOutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/* Diagnóstico desde el primer instante: traza de arranque, errores Java y vigilante de bloqueos
 * (si el hilo principal se queda colgado, guarda dónde está atascado antes del aviso de "esperar o cerrar"). */
public class NotAHeroApp extends Application {
    private static File[] dirs = new File[0];
    private static volatile long lastPong;

    static volatile boolean nativeReady;

    public static synchronized void trace(String msg) {
        if (nativeReady) try { NotAHeroActivity.nativeLog(msg); } catch (Throwable t) { }
        String line = new SimpleDateFormat("HH:mm:ss.SSS", Locale.ROOT).format(new Date()) + "  " + msg + "\n";
        for (File d : dirs) {
            try {
                FileOutputStream o = new FileOutputStream(new File(d, "notahero_arranque.txt"), true);
                o.write(line.getBytes("UTF-8"));
                o.close();
            } catch (Throwable t) { }
        }
    }

    @Override
    public void onCreate() {
        super.onCreate();
        File app = getExternalFilesDir(null);
        File game = new File(Environment.getExternalStorageDirectory(), "NotAHero");
        dirs = app != null ? new File[] { app, game } : new File[] { game };
        for (File d : dirs) new File(d, "notahero_arranque.txt").delete();
        trace("proceso iniciado (pid " + android.os.Process.myPid() + ")");

        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            public void uncaughtException(Thread th, Throwable e) {
                StringBuilder sb = new StringBuilder("ERROR JAVA en hilo " + th.getName() + ": " + e + "\n");
                for (StackTraceElement s : e.getStackTrace()) sb.append("    at ").append(s).append("\n");
                trace(sb.toString());
                if (prev != null) prev.uncaughtException(th, e);
            }
        });

        final Handler main = new Handler(Looper.getMainLooper());
        lastPong = System.currentTimeMillis();
        Thread w = new Thread(new Runnable() { public void run() {
            long reported = 0;
            while (true) {
                main.post(new Runnable() { public void run() { lastPong = System.currentTimeMillis(); } });
                try { Thread.sleep(1000); } catch (InterruptedException e) { return; }
                long stuck = System.currentTimeMillis() - lastPong;
                if (stuck > 3000 && System.currentTimeMillis() - reported > 10000) {
                    reported = System.currentTimeMillis();
                    StringBuilder sb = new StringBuilder("HILO PRINCIPAL BLOQUEADO " + stuck + " ms. Está en:\n");
                    for (StackTraceElement s : Looper.getMainLooper().getThread().getStackTrace()) sb.append("    at ").append(s).append("\n");
                    trace(sb.toString());
                }
            }
        } }, "vigilante");
        w.setDaemon(true);
        w.start();
    }
}
