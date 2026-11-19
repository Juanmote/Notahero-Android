package com.notahero.recomp;

import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.ArrayDeque;
import java.util.HashMap;
import java.util.Map;

/* Los 17 logros de Steam de Not a Hero. El código nativo los guarda en logros.txt (carpeta de la app)
 * con una línea "ID fecha hora [trucos]" por logro (rt/gameplay.c). */
public class Achievements {
    static final String[] ID = {
        "MAYOR", "PRIMINISTER", "KING_OF_ENGLAND", "MEGALORD",
        "LIKE_A_BOSS", "PACIFISTING", "GET_THE_CHOPPA", "RABBIT_RAMPAGE",
        "MYSTERY_DOOR", "YIPPEE_KAI_AY", "EASTERN_PROMISE",
        "KILL_BOGDAN", "KILL_UPGRAYDD", "EXECUTIONER", "DEAD_EYE",
        "SELF_HELP_101", "SELF_HELP_DIPLOMA"
    };
    static final String[] NAME = {
        "KEY TO THE CITY", "HEAD OF STATE", "I'M THE KING", "MEGALORD",
        "LIKE A BOSS", "PACIFISTING", "GET THE CHOPPA!", "RABBIT RAMPAGE",
        "MYSTERY DOOR", "YIPPEE-KAI-AY", "EASTERN PROMISE",
        "OVERKILL", "BARE CARDIO", "EXECUTIONER", "DEAD EYE",
        "SELF-HELP 101", "SELF-HELP DIPLOMA"
    };
    static final String[] DESC = {
        "Haz a BunnyLord alcalde de Inglaterra.",
        "Haz a BunnyLord primer ministro.",
        "Haz a BunnyLord rey de Gran Bretaña.",
        "Haz a BunnyLord megalord mundial.",
        "Mata al jefe de la banda en \"Todays News Yesterday\".",
        "Termina \"Milkshake Shakedown\" sin matar a nadie.",
        "Derriba el helicóptero.",
        "Mata a todos (menos al Killinator) en \"To Kill a Killinator\".",
        "Encuentra la puerta secreta de Vodkaville.",
        "Encuentra la puerta secreta de Bredrin Park.",
        "Encuentra la puerta secreta de Sushi Central.",
        "Mata a Bogdan.",
        "Mata a Upgraydd.",
        "Haz 300 ejecuciones en total.",
        "Consigue 300 golpes críticos en total.",
        "Llega al final de la campaña \"Me, Myself & BunnyLord\".",
        "Completa todos los objetivos de la campaña \"Me, Myself & BunnyLord\"."
    };

    static int index(String id) {
        for (int i = 0; i < ID.length; i++) if (ID[i].equals(id)) return i;
        return -1;
    }

    static File file(Context c) {
        File d = c.getExternalFilesDir(null);
        return new File(d != null ? d : c.getFilesDir(), "logros.txt");
    }

    /* id -> "fecha hora" (y " (con trucos)" si estaban activados) */
    static Map<String, String> unlocked(Context c) {
        Map<String, String> m = new HashMap<String, String>();
        try {
            BufferedReader r = new BufferedReader(new FileReader(file(c)));
            String l;
            while ((l = r.readLine()) != null) {
                l = l.trim();
                if (l.isEmpty()) continue;
                String[] p = l.split(" ", 2);
                String rest = p.length > 1 ? p[1] : "";
                if (rest.endsWith(" trucos")) rest = rest.substring(0, rest.length() - 7) + " (con trucos)";
                if (!m.containsKey(p[0])) m.put(p[0], rest);
            }
            r.close();
        } catch (Exception e) { }
        return m;
    }

    /* icono del logro (res/drawable-nodpi/logro_<id>.jpg y logro_<id>_gris.jpg, los de Steam, que baja
     * el workflow iconos.yml). Si no hay icono, una estrella. */
    static View icon(Context c, String id, boolean ok, int size) {
        String base = "logro_" + id.toLowerCase(java.util.Locale.ROOT);
        int res = c.getResources().getIdentifier(base, "drawable", c.getPackageName());
        int gris = ok ? 0 : c.getResources().getIdentifier(base + "_gris", "drawable", c.getPackageName());
        if (res != 0) {
            android.widget.ImageView iv = new android.widget.ImageView(c);
            iv.setImageResource(gris != 0 ? gris : res);
            iv.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
            if (!ok && gris == 0) {
                android.graphics.ColorMatrix cm = new android.graphics.ColorMatrix();
                cm.setSaturation(0);
                iv.setColorFilter(new android.graphics.ColorMatrixColorFilter(cm));
                iv.setImageAlpha(110);
            }
            return iv;
        }
        TextView t = new TextView(c);
        t.setText(ok ? "★" : "☆");
        t.setTextColor(ok ? Color.rgb(255, 230, 0) : Color.rgb(120, 110, 125));
        t.setGravity(Gravity.CENTER);
        t.setTextSize(TypedValue.COMPLEX_UNIT_PX, size * 0.6f);
        return t;
    }

    /* ===== aviso en pantalla durante la partida ===== */
    private static final ArrayDeque<String> queue = new ArrayDeque<String>();
    private static boolean showing;

    static void show(final Activity a, final ViewGroup parent, String id) {
        synchronized (queue) {
            queue.add(id);
            if (showing) return;
            showing = true;
        }
        a.runOnUiThread(new Runnable() { public void run() { next(a, parent); } });
    }

    private static void next(final Activity a, final ViewGroup parent) {
        final String id;
        synchronized (queue) {
            id = queue.poll();
            if (id == null) { showing = false; return; }
        }
        final View card = card(a, id);
        parent.addView(card);
        card.setAlpha(0f);
        card.setTranslationY(-card.getResources().getDisplayMetrics().heightPixels * 0.08f);
        card.animate().alpha(1f).translationY(0f).setDuration(350).start();
        new Handler(Looper.getMainLooper()).postDelayed(new Runnable() { public void run() {
            card.animate().alpha(0f).setDuration(450).withEndAction(new Runnable() { public void run() {
                parent.removeView(card);
                next(a, parent);
            } }).start();
        } }, 4200);
    }

    private static View card(Context c, String id) {
        int i = index(id);
        String name = i >= 0 ? NAME[i] : id.replace('_', ' ');
        String desc = i >= 0 ? DESC[i] : "";
        int sh = Math.min(c.getResources().getDisplayMetrics().widthPixels, c.getResources().getDisplayMetrics().heightPixels);
        int pad = Math.round(sh * 0.02f);

        LinearLayout box = new LinearLayout(c);
        box.setOrientation(LinearLayout.HORIZONTAL);
        box.setGravity(Gravity.CENTER_VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.argb(235, 34, 0, 44));
        bg.setStroke(Math.max(3, sh / 200), Color.rgb(255, 230, 0));
        bg.setCornerRadius(sh * 0.02f);
        box.setBackground(bg);
        box.setPadding(pad, pad, pad * 2, pad);

        int is = Math.round(sh * 0.11f);
        View icon = icon(c, id, true, is);
        if (icon instanceof TextView) {
            ((TextView) icon).setTextColor(Color.rgb(40, 0, 50));
            GradientDrawable ib = new GradientDrawable();
            ib.setShape(GradientDrawable.OVAL);
            ib.setColor(Color.rgb(255, 230, 0));
            icon.setBackground(ib);
        }
        LinearLayout.LayoutParams il = new LinearLayout.LayoutParams(is, is);
        il.rightMargin = pad;
        box.addView(icon, il);

        LinearLayout txt = new LinearLayout(c);
        txt.setOrientation(LinearLayout.VERTICAL);
        TextView t1 = new TextView(c);
        t1.setText("LOGRO DESBLOQUEADO");
        t1.setTextColor(Color.rgb(255, 230, 0));
        t1.setTextSize(TypedValue.COMPLEX_UNIT_PX, sh * 0.026f);
        t1.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        TextView t2 = new TextView(c);
        t2.setText(name);
        t2.setTextColor(Color.WHITE);
        t2.setTextSize(TypedValue.COMPLEX_UNIT_PX, sh * 0.042f);
        t2.setTypeface(Typeface.DEFAULT_BOLD);
        TextView t3 = new TextView(c);
        t3.setText(desc);
        t3.setTextColor(Color.rgb(220, 200, 230));
        t3.setTextSize(TypedValue.COMPLEX_UNIT_PX, sh * 0.028f);
        txt.addView(t1);
        txt.addView(t2);
        txt.addView(t3);
        box.addView(txt);

        FrameLayout wrap = new FrameLayout(c);
        FrameLayout.LayoutParams bl = new FrameLayout.LayoutParams(-2, -2, Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        bl.topMargin = Math.round(sh * 0.04f);
        wrap.addView(box, bl);
        wrap.setLayoutParams(new ViewGroup.LayoutParams(-1, -1));
        return wrap;
    }
}
