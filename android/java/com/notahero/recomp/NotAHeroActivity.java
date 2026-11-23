package com.notahero.recomp;

import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;
import java.io.File;
import java.io.FileOutputStream;
import org.libsdl.app.SDLActivity;

public class NotAHeroActivity extends SDLActivity {
    private static Process logcat;
    private static NotAHeroActivity self;
    private TouchControls touch;
    private String touchMode = "auto";
    private static boolean vibrate = true;

    /* estado de los controles táctiles -> código nativo (se suma al del mando) */
    static native void nativeTouch(int mask);
    /* botones (SDL) de deslizar y recargar para sus vibraciones; -1 = sin vibración extra */
    static native void nativeVibe(int slide, int reload);
    /* 1 si se está jugando (partida en marcha), 0 en logos, menús, pausa y carga */
    static native int nativeInGame();
    /* C y Z de las consolas de seis botones -> RB/LB del juego (máscara de botones SDL) */
    static native void nativeCZ(int mask);
    /* 1 = consola de seis botones: L1/R1/L2/R2 físicos solo para el port */
    static native void nativeSixButtons(int on);
    /* 1 al suspender / salir de la app (pausa el sonido), 0 al volver */
    static native void nativeSuspend(int on);
    /* línea al registro del juego (notahero_log.txt) */
    static native void nativeLog(String s);

    static boolean inGame() {
        try { return nativeInGame() != 0; } catch (Throwable t) { return true; }
    }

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
            /* solo lo del juego y los errores: el registro completo del sistema le costaba CPU y escrituras */
            logcat = Runtime.getRuntime().exec(new String[] { "logcat", "-v", "time", "-f", out.getAbsolutePath(),
                "NotAHero:V", "SDL:V", "SDL/APP:V", "SDLActivity:V", "SDLControllerManager:V", "DEBUG:V", "libc:V", "*:E" });
        } catch (Throwable t) { }
    }

    @Override
    protected void onCreate(Bundle b) {
        String dir = getIntent().getStringExtra("gamedir");
        self = this;
        NotAHeroApp.trace("abriendo el juego");
        File gd = new File(dir != null ? dir : "/sdcard/NotAHero");
        startLogcat(getExternalFilesDir(null), gd);
        super.onCreate(b);
        NotAHeroApp.nativeReady = true;   /* libmain ya cargada: las trazas van también a notahero_log.txt */
        Immersive.setup(this);
        watchScreen();
        TouchControls.profile = extra("profile");
        String vm = extra("vibrate");
        vibrate = !"0".equals(vm);
        /* "1" = completa (también al deslizar y recargar), "2" = solo la que pide el juego */
        try {
            if (vibrate && !"2".equals(vm)) { int[] m = TouchControls.mapping(gd); nativeVibe(m[2], m[1]); }
            else nativeVibe(-1, -1);
        } catch (Throwable t) { }
        touchMode = extra("touch");
        if (touchMode.isEmpty()) touchMode = "auto";
        if (!touchMode.equals("off") && mLayout != null) {
            float size = 0.5f;
            try { size = Float.parseFloat(extra("tsize")); } catch (Exception e) { }
            int alpha = 150;
            try { alpha = Integer.parseInt(extra("talpha")); } catch (Exception e) { }
            touch = new TouchControls(this, gd, size, alpha);
            mLayout.addView(touch, new ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            /* en automático, si ya hay un mando conectado (o la consola tiene uno integrado) empiezan ocultos */
            if (touchMode.equals("auto") && hasGamepad()) touch.setShown(false);
            NotAHeroApp.trace("controles táctiles: " + touchMode + (touch.isShown2() ? " (visibles)" : " (ocultos, hay mando)"));
        }
        try { if (getSharedPreferences("consola", MODE_PRIVATE).getBoolean("seis_botones", false)) { six = true; nativeSixButtons(1); } } catch (Throwable t) { }
        NotAHeroApp.trace("SDL iniciado");
    }

    static boolean isPadSource(int s) {
        return (s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
            || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    static boolean hasGamepad() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && isPadSource(d.getSources())) return true;
        }
        return false;
    }

    private void padUsed() {
        if (touch != null && touchMode.equals("auto") && touch.isShown2()) {
            runOnUiThread(new Runnable() { public void run() { touch.setShown(false); } });
        }
    }

    /* Botones C y Z (Retroid Pocket Classic de seis botones, Arc...): no forman parte del mando estándar de SDL,
     * así que el juego no los ve. Se le pasan directamente como RB (C) y LB (Z), sin que SDL los reciba, y la
     * consola pasa a "seis botones": los gatillos físicos L1/R1/L2/R2 quedan solo para el zoom, el zoom de visión y
     * la captura (el juego ya no los ve). Se recuerda para las siguientes partidas. */
    private static final int SDL_LB = 9, SDL_RB = 10;
    private int czMask;
    private boolean six;

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (isPadSource(e.getSource()) || KeyEvent.isGamepadButton(e.getKeyCode())) padUsed();
        int k = e.getKeyCode();
        if (k == KeyEvent.KEYCODE_BUTTON_C || k == KeyEvent.KEYCODE_BUTTON_Z) {
            int bit = 1 << (k == KeyEvent.KEYCODE_BUTTON_C ? SDL_RB : SDL_LB);
            if (e.getAction() == KeyEvent.ACTION_DOWN) czMask |= bit;
            else if (e.getAction() == KeyEvent.ACTION_UP) czMask &= ~bit;
            try {
                nativeCZ(czMask);
                if (!six) {
                    six = true;
                    nativeSixButtons(1);
                    getSharedPreferences("consola", MODE_PRIVATE).edit().putBoolean("seis_botones", true).apply();
                    NotAHeroApp.trace("botones C/Z detectados (" + KeyEvent.keyCodeToString(k) + "): modo seis botones");
                }
            } catch (Throwable t) { }
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    /* ======== suspensión: el sonido (OpenAL) no se paraba solo ======== */
    @Override
    protected void onPause() {
        NotAHeroApp.trace("juego en pausa (suspensión o cambio de app)");
        try { nativeSuspend(1); } catch (Throwable t) { }
        try { stopAll(); } catch (Throwable t) { }
        czMask = 0;
        try { nativeCZ(0); } catch (Throwable t) { }
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        NotAHeroApp.trace("juego reanudado");
        try { nativeSuspend(0); } catch (Throwable t) { }
        Immersive.apply(this);
    }

    /* ======== pantalla ========
     * Las barras del sistema se ocultan (Immersive). Si alguna se queda visible (en la Retroid Pocket Classic la
     * barra de navegación tapaba la parte de abajo de la imagen), el juego se dibuja solo en la zona libre en vez
     * de quedar tapado; y en el registro se apunta la geometría para poder revisarla. */
    private int[] pad = new int[4];
    private String lastGeo = "";

    private void watchScreen() {
        if (mLayout == null) return;
        if (Build.VERSION.SDK_INT >= 30) {
            mLayout.setOnApplyWindowInsetsListener(new android.view.View.OnApplyWindowInsetsListener() {
                public android.view.WindowInsets onApplyWindowInsets(android.view.View v, android.view.WindowInsets ins) {
                    final android.view.View lv = v;
                    v.removeCallbacks(fitBars);
                    v.postDelayed(fitBars, 1200);   /* las barras que salen un momento al deslizar no cuentan */
                    fitBarsNow(lv, ins, false);
                    return android.view.WindowInsets.CONSUMED;
                }
            });
        }
        mLayout.addOnLayoutChangeListener(new android.view.View.OnLayoutChangeListener() {
            public void onLayoutChange(android.view.View v, int l, int t, int r, int bt, int ol, int ot, int or, int ob) { logGeometry(); }
        });
        /* SDL vuelve a poner sus banderas al crear la ventana del juego: se repite el modo inmersivo */
        mLayout.postDelayed(new Runnable() { public void run() { Immersive.apply(NotAHeroActivity.this); } }, 1500);
        mLayout.postDelayed(new Runnable() { public void run() { Immersive.apply(NotAHeroActivity.this); logGeometry(); } }, 4000);
        mLayout.postDelayed(new Runnable() { public void run() { logGeometry(); } }, 12000);
    }

    private final Runnable fitBars = new Runnable() {
        public void run() {
            if (mLayout == null || Build.VERSION.SDK_INT < 30) return;
            android.view.WindowInsets ins = mLayout.getRootWindowInsets();
            if (ins != null) fitBarsNow(mLayout, ins, true);
        }
    };

    /* margen = lo que tapan las barras visibles (y los recortes de pantalla); al ocultarse vuelve a 0 enseguida */
    private void fitBarsNow(android.view.View v, android.view.WindowInsets ins, boolean settled) {
        if (Build.VERSION.SDK_INT < 30) return;
        android.graphics.Insets s = ins.getInsets(android.view.WindowInsets.Type.systemBars() | android.view.WindowInsets.Type.displayCutout());
        int[] p = { s.left, s.top, s.right, s.bottom };
        boolean zero = p[0] == 0 && p[1] == 0 && p[2] == 0 && p[3] == 0;
        if (!settled && !zero) return;
        if (java.util.Arrays.equals(p, pad)) return;
        pad = p;
        v.setPadding(p[0], p[1], p[2], p[3]);
        NotAHeroApp.trace("pantalla: margen por barras del sistema " + p[0] + "," + p[1] + "," + p[2] + "," + p[3]);
    }

    private void logGeometry() {
        try {
            android.util.DisplayMetrics m = new android.util.DisplayMetrics();
            getWindowManager().getDefaultDisplay().getRealMetrics(m);
            android.view.View d = getWindow().getDecorView();
            int[] at = new int[2];
            String sv = "-";
            if (mSurface != null) { mSurface.getLocationOnScreen(at); sv = mSurface.getWidth() + "x" + mSurface.getHeight() + " en " + at[0] + "," + at[1]; }
            String ins = "-";
            if (Build.VERSION.SDK_INT >= 30 && d.getRootWindowInsets() != null) {
                android.view.WindowInsets wi = d.getRootWindowInsets();
                android.graphics.Insets b = wi.getInsets(android.view.WindowInsets.Type.systemBars());
                ins = b.left + "," + b.top + "," + b.right + "," + b.bottom
                    + (wi.isVisible(android.view.WindowInsets.Type.navigationBars()) ? " nav visible" : " nav oculta")
                    + (wi.isVisible(android.view.WindowInsets.Type.statusBars()) ? ", estado visible" : ", estado oculta");
            }
            String phys = "";
            try { android.view.Display.Mode md = getWindowManager().getDefaultDisplay().getMode(); phys = " (física " + md.getPhysicalWidth() + "x" + md.getPhysicalHeight() + ")"; } catch (Throwable t) { }
            String sf = "";
            try { if (mSurface != null) { android.graphics.Rect r = mSurface.getHolder().getSurfaceFrame(); sf = ", búfer " + r.width() + "x" + r.height(); } } catch (Throwable t) { }
            String lay = mLayout != null ? ", margen " + mLayout.getPaddingLeft() + "," + mLayout.getPaddingTop() + "," + mLayout.getPaddingRight() + "," + mLayout.getPaddingBottom() : "";
            /* fondo de la barra de navegación que pinta la propia ventana (sospechoso de la franja negra) */
            String nb = "";
            try {
                android.view.View v = d.findViewById(android.R.id.navigationBarBackground);
                if (v != null) {
                    v.getLocationOnScreen(at);
                    int col = 0;
                    if (v.getBackground() instanceof android.graphics.drawable.ColorDrawable) col = ((android.graphics.drawable.ColorDrawable) v.getBackground()).getColor();
                    nb = ", fondo barra nav " + v.getWidth() + "x" + v.getHeight() + " en " + at[0] + "," + at[1]
                        + (v.getVisibility() == android.view.View.VISIBLE ? " visible" : " oculto") + " color " + Integer.toHexString(col);
                } else nb = ", sin fondo de barra nav";
                nb += ", color barra " + Integer.toHexString(getWindow().getNavigationBarColor());
            } catch (Throwable t) { }
            String g = "pantalla " + m.widthPixels + "x" + m.heightPixels + phys + ", ventana " + d.getWidth() + "x" + d.getHeight()
                + ", juego " + sv + sf + lay + ", barras " + ins + nb;
            if (!g.equals(lastGeo)) { lastGeo = g; NotAHeroApp.trace(g); }
        } catch (Throwable t) { }
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (isPadSource(e.getSource())) {
            float m = 0;
            for (int a : new int[] { MotionEvent.AXIS_X, MotionEvent.AXIS_Y, MotionEvent.AXIS_Z, MotionEvent.AXIS_RZ,
                    MotionEvent.AXIS_HAT_X, MotionEvent.AXIS_HAT_Y, MotionEvent.AXIS_LTRIGGER, MotionEvent.AXIS_RTRIGGER })
                m = Math.max(m, Math.abs(e.getAxisValue(a)));
            if (m > 0.4f) padUsed();
        }
        return super.dispatchGenericMotionEvent(e);
    }

    /* ======== vibración ======== */
    private static long lastTick;

    /* toque corto al pulsar un control táctil */
    static void tick() {
        if (!vibrate || self == null || !inGame()) return;
        long now = System.currentTimeMillis();
        if (now - lastTick < 40) return;
        lastTick = now;
        Vibrator v = (Vibrator) self.getSystemService(Context.VIBRATOR_SERVICE);
        if (v == null || !v.hasVibrator()) return;
        try { v.vibrate(VibrationEffect.createOneShot(12, 60)); } catch (Throwable t) { }
    }

    /* La llama el código nativo cuando el juego pide vibración (SDL_HapticRumblePlay).
     * Vibra el mando externo si tiene motor; si no, la consola o el móvil. */
    public static void rumble(float strength, int ms) {
        if (!vibrate || self == null) return;
        try {
            boolean done = false;
            int amp = Math.max(1, Math.min(255, Math.round(strength * 255)));
            if (ms <= 0 || strength <= 0) { stopAll(); return; }
            ms = Math.min(ms, 1500);
            VibrationEffect eff = VibrationEffect.createOneShot(ms, amp);
            for (int id : InputDevice.getDeviceIds()) {
                InputDevice d = InputDevice.getDevice(id);
                if (d == null || d.isVirtual() || !isPadSource(d.getSources())) continue;
                if (Build.VERSION.SDK_INT >= 31) {
                    VibratorManager vm = d.getVibratorManager();
                    for (int vid : vm.getVibratorIds()) { Vibrator v = vm.getVibrator(vid); if (v.hasVibrator()) { v.vibrate(eff); done = true; } }
                } else {
                    Vibrator v = d.getVibrator();
                    if (v != null && v.hasVibrator()) { v.vibrate(eff); done = true; }
                }
            }
            if (!done) {
                Vibrator v = (Vibrator) self.getSystemService(Context.VIBRATOR_SERVICE);
                if (v != null && v.hasVibrator()) v.vibrate(eff);
            }
        } catch (Throwable t) { }
    }

    /* La llama el código nativo al desbloquear un logro (rt/gameplay.c) */
    public static void achievement(String id) {
        final NotAHeroActivity a = self;
        if (a == null || a.mLayout == null) return;
        NotAHeroApp.trace("logro: " + id);
        Achievements.show(a, a.mLayout, id);
    }

    /* La llama el código nativo al guardar una captura (rt/filters.c): galería y aviso */
    public static void screenshot(final String path) {
        final NotAHeroActivity a = self;
        if (a == null) return;
        NotAHeroApp.trace("captura: " + path);
        try { android.media.MediaScannerConnection.scanFile(a, new String[] { path }, new String[] { "image/png" }, null); } catch (Throwable t) { }
        a.runOnUiThread(new Runnable() { public void run() {
            android.widget.Toast.makeText(a, "Captura guardada en NotAHero/Capturas", android.widget.Toast.LENGTH_SHORT).show();
        } });
    }

    private static void stopAll() {
        if (self == null) return;
        Vibrator v = (Vibrator) self.getSystemService(Context.VIBRATOR_SERVICE);
        if (v != null) v.cancel();
    }

    /* SDL espera en onDestroy a que termine el hilo del juego, sin límite: si el juego no sale,
     * el proceso se queda colgado y la siguiente vez que abres la app sale "esperar o cerrar".
     * Al cerrar la actividad se termina el proceso directamente. */
    @Override
    protected void onDestroy() {
        NotAHeroApp.trace("juego cerrado: fin del proceso");
        if (logcat != null) try { logcat.destroy(); } catch (Throwable t) { }
        android.os.Process.killProcess(android.os.Process.myPid());
        System.exit(0);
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
            extra("lang"), extra("scale"), extra("smooth"), extra("filter"), extra("color"), extra("bright"),
            extra("ff"), extra("dialog"), extra("god"), extra("ammo"), extra("zoom"), extra("hud"), extra("zbtn"), extra("shot"),
            extra("diff"), extra("profile"), "" /* hueco de la antigua opción de campaña */, extra("pace") };
    }

    private String extra(String k) {
        String v = getIntent().getStringExtra(k);
        return v != null ? v : "";
    }

    @Override
    public void onWindowFocusChanged(boolean f) {
        super.onWindowFocusChanged(f);
        if (f) Immersive.apply(this);
    }
}
