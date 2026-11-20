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
        Immersive.setup(this);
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

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        if (isPadSource(e.getSource()) || KeyEvent.isGamepadButton(e.getKeyCode())) padUsed();
        return super.dispatchKeyEvent(e);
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
            extra("diff"), extra("profile") };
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
