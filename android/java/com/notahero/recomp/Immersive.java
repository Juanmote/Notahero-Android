package com.notahero.recomp;

import android.app.Activity;
import android.os.Build;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

/* Pantalla completa de verdad en el launcher y en el juego: la ventana ocupa también la zona de la barra de
 * navegación y de los recortes de la pantalla, y las barras del sistema se ocultan (se ven un momento al deslizar
 * desde el borde). Con solo las banderas antiguas (SYSTEM_UI_FLAG_*), en algunas consolas (Retroid Pocket Classic,
 * 1240x1080) la ventana se quedaba sin el hueco de la barra de navegación: una franja negra abajo que en el juego
 * tapaba parte de la imagen. */
final class Immersive {
    private Immersive() { }

    /* antes de setContentView / super.onCreate */
    static void setup(Activity a) {
        Window w = a.getWindow();
        WindowManager.LayoutParams lp = w.getAttributes();
        lp.layoutInDisplayCutoutMode = Build.VERSION.SDK_INT >= 30
            ? WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
            : WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        w.setAttributes(lp);
        w.addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        w.clearFlags(WindowManager.LayoutParams.FLAG_FORCE_NOT_FULLSCREEN);
        if (Build.VERSION.SDK_INT >= 30) w.setDecorFitsSystemWindows(false);
        clearBarBackgrounds(w);
        apply(a);
    }

    /* La ventana pinta su propio fondo de la barra de navegación (negro por defecto) encima de su contenido.
     * Con el juego, que se dibuja en un SurfaceView (detrás de la ventana), ese fondo tapa la parte de abajo de
     * la imagen aunque la barra esté oculta: en la Retroid Pocket Classic quedaba una franja negra. Se hacen
     * transparentes los fondos de las barras y se quita el contraste forzado. */
    static void clearBarBackgrounds(Window w) {
        try {
            w.clearFlags(WindowManager.LayoutParams.FLAG_TRANSLUCENT_NAVIGATION | WindowManager.LayoutParams.FLAG_TRANSLUCENT_STATUS);
            w.addFlags(WindowManager.LayoutParams.FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS);
            w.setNavigationBarColor(0);
            w.setStatusBarColor(0);
            if (Build.VERSION.SDK_INT >= 28) w.setNavigationBarDividerColor(0);
            if (Build.VERSION.SDK_INT >= 29) { w.setNavigationBarContrastEnforced(false); w.setStatusBarContrastEnforced(false); }
        } catch (Throwable t) { }
    }

    /* también al recuperar el foco (al volver de otra aplicación o tras ver las barras) */
    @SuppressWarnings("deprecation")
    static void apply(Activity a) {
        Window w = a.getWindow();
        View d = w.getDecorView();
        clearBarBackgrounds(w);
        d.setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
        if (Build.VERSION.SDK_INT >= 30) {
            w.setDecorFitsSystemWindows(false);
            WindowInsetsController c = w.getInsetsController();
            if (c != null) {
                c.hide(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        }
    }
}
