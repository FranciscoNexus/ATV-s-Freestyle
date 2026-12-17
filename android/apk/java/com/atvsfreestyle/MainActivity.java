package com.atvsfreestyle;

import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Environment;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;

import org.libsdl.app.SDLActivity;

/* Atividade do jogo: o SDL cria a superfície, lê toque e controles e chama
   SDL_main (o main do runtime) na libmain.so. A pasta do jogo vem da
   LauncherActivity (ATV_GAME_DIR); os logs vão para ATVsFreestyle/logs.

   Menu lateral do app: Select no controle, botão voltar do Android ou arrastar
   o dedo a partir da borda esquerda congelam o jogo e abrem o menu (painel de
   desempenho, criar atalho, trocar pasta, sair). Start fica com o jogo (Esc). */
public class MainActivity extends SDLActivity {
    static native void nativeSetMenu(boolean open);

    private HudOverlay hud;
    private LinearLayout menu;
    private TextView hudItem;
    private boolean menuOpen;
    private float dp;
    private SharedPreferences prefs;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        prefs = getSharedPreferences(LauncherActivity.PREFS, MODE_PRIVATE);
        String dir = prefs.getString(LauncherActivity.KEY_DIR, "");
        File logs = new File(Environment.getExternalStorageDirectory(), "ATVsFreestyle/logs");
        logs.mkdirs();
        File ext = getExternalFilesDir(null);
        if (ext != null) new File(ext, "userdata").mkdirs();
        try {
            android.system.Os.setenv("ATV_GAME_DIR", dir, true);
            if (logs.isDirectory() && logs.canWrite()) android.system.Os.setenv("ATV_LOG_DIR", logs.getAbsolutePath(), true);
            if (prefs.getBoolean("prof", false)) android.system.Os.setenv("ATV_PROF", "2000", true);
        } catch (Exception e) { }
        super.onCreate(savedInstanceState);
        dp = getResources().getDisplayMetrics().density;
        /* usa também a área do furo da câmera: imagem na tela inteira */
        try {
            android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        } catch (Throwable e) { }
        try {
            hud = new HudOverlay(this);
            hud.setVisibility(prefs.getBoolean("hud", true) ? View.VISIBLE : View.GONE);
            addContentView(hud, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP));
            addContentView(edgeStrip(), new FrameLayout.LayoutParams((int) (18 * dp), ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
            buildMenu();
        } catch (Exception e) { }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "dxvk_d3d9", "main" };
    }

    /* faixa invisível na borda esquerda: arrastar para a direita abre o menu */
    private View edgeStrip() {
        View v = new View(this);
        v.setOnTouchListener(new View.OnTouchListener() {
            float x0;
            @Override public boolean onTouch(View view, MotionEvent e) {
                if (e.getActionMasked() == MotionEvent.ACTION_DOWN) { x0 = e.getRawX(); return true; }
                if (e.getActionMasked() == MotionEvent.ACTION_MOVE && !menuOpen && e.getRawX() - x0 > 40 * dp) { openMenu(); return true; }
                return true;
            }
        });
        return v;
    }

    private TextView item(String text, View.OnClickListener l) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextColor(Color.WHITE);
        t.setTextSize(17);
        int p = (int) (14 * dp);
        t.setPadding(p, p, p, p);
        t.setFocusable(true);
        t.setClickable(true);
        GradientDrawable sel = new GradientDrawable();
        sel.setCornerRadius(8 * dp);
        sel.setColor(Color.TRANSPARENT);
        t.setBackground(sel);
        t.setOnFocusChangeListener((v, has) -> ((GradientDrawable) v.getBackground()).setColor(has ? Color.argb(90, 120, 200, 255) : Color.TRANSPARENT));
        t.setOnClickListener(l);
        menu.addView(t, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return t;
    }

    private void buildMenu() {
        menu = new LinearLayout(this);
        menu.setOrientation(LinearLayout.VERTICAL);
        int p = (int) (16 * dp);
        menu.setPadding(p, p, p, p);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.argb(235, 20, 22, 26));
        menu.setBackground(bg);
        TextView title = new TextView(this);
        title.setText("ATV's Freestyle");
        title.setTextColor(Color.rgb(120, 200, 255));
        title.setTextSize(20);
        title.setPadding((int) (14 * dp), 0, 0, (int) (10 * dp));
        menu.addView(title);
        item("Continuar", v -> closeMenu());
        hudItem = item(hudLabel(), v -> {
            boolean on = !prefs.getBoolean("hud", true);
            prefs.edit().putBoolean("hud", on).apply();
            if (hud != null) hud.setVisibility(on ? View.VISIBLE : View.GONE);
            hudItem.setText(hudLabel());
        });
        profItem = item(profLabel(), v -> {
            prefs.edit().putBoolean("prof", !prefs.getBoolean("prof", false)).apply();
            profItem.setText(profLabel());
        });
        item("Criar atalho na tela inicial", v -> startActivity(new Intent(this, ShortcutActivity.class)));
        item("Trocar pasta do jogo", v -> {
            Intent i = new Intent("com.atvsfreestyle.TROCAR_PASTA");
            i.setClassName(getPackageName(), LauncherActivity.class.getName());
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
            startActivity(i);
            quit();
        });
        item("Sair do jogo", v -> quit());
        menu.setVisibility(View.GONE);
        addContentView(menu, new FrameLayout.LayoutParams((int) (300 * dp), ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
    }

    private TextView profItem;
    /* grava logs/prof.bin (onde o processador gasta tempo); vale a partir da próxima abertura */
    private String profLabel() { return "Medir uso do processador: " + (prefs.getBoolean("prof", false) ? "ligado" : "desligado") + " (vale ao reabrir)"; }
    private String hudLabel() { return "Painel de desempenho: " + (prefs.getBoolean("hud", true) ? "ligado" : "desligado"); }

    private void openMenu() {
        if (menu == null || menuOpen) return;
        menuOpen = true;
        try { nativeSetMenu(true); } catch (Throwable e) { }
        menu.setVisibility(View.VISIBLE);
        menu.setTranslationX(-300 * dp);
        menu.animate().translationX(0).setDuration(180).start();
        if (menu.getChildCount() > 1) menu.getChildAt(1).requestFocus();
    }

    private void closeMenu() {
        if (menu == null || !menuOpen) return;
        menuOpen = false;
        menu.animate().translationX(-300 * dp).setDuration(150).withEndAction(() -> menu.setVisibility(View.GONE)).start();
        try { nativeSetMenu(false); } catch (Throwable e) { }
        View s = getWindow().getDecorView().findFocus();
        if (s != null) s.clearFocus();
        if (mSurface != null) mSurface.requestFocus();
    }

    private void quit() {
        finishAndRemoveTask();
        android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int k = e.getKeyCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        if (k == KeyEvent.KEYCODE_BUTTON_SELECT || k == KeyEvent.KEYCODE_BACK) {
            if (down && e.getRepeatCount() == 0) { if (menuOpen) closeMenu(); else openMenu(); }
            return true;
        }
        if (menuOpen) {
            /* com o menu aberto, o controle navega nele: direcional move, A confirma, B fecha */
            if (k == KeyEvent.KEYCODE_BUTTON_B) { if (down) closeMenu(); return true; }
            if (k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_BUTTON_START) {
                if (down) { View f = menu.findFocus(); if (f != null) f.performClick(); }
                return true;
            }
            if (k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_DOWN) {
                if (down) {
                    View f = menu.findFocus();
                    int i = f != null ? menu.indexOfChild(f) : 0;
                    i += k == KeyEvent.KEYCODE_DPAD_DOWN ? 1 : -1;
                    if (i < 1) i = menu.getChildCount() - 1;
                    if (i >= menu.getChildCount()) i = 1;
                    menu.getChildAt(i).requestFocus();
                }
                return true;
            }
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    /* direcional "hat" e analógico também navegam no menu */
    private long lastNav;
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (!menuOpen) return super.dispatchGenericMotionEvent(e);
        float y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (Math.abs(y) < 0.5f) y = e.getAxisValue(MotionEvent.AXIS_Y);
        long now = android.os.SystemClock.uptimeMillis();
        if (Math.abs(y) > 0.6f && now - lastNav > 220) {
            lastNav = now;
            View f = menu.findFocus();
            int i = f != null ? menu.indexOfChild(f) : 0;
            i += y > 0 ? 1 : -1;
            if (i < 1) i = menu.getChildCount() - 1;
            if (i >= menu.getChildCount()) i = 1;
            menu.getChildAt(i).requestFocus();
        }
        return true;
    }

    @Override
    public void onBackPressed() {
        if (menuOpen) closeMenu(); else openMenu();
    }
}
