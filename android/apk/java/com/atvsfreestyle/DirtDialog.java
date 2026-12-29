package com.atvsfreestyle;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/* Pergunta de Sim ou Não no fundo de terra, por cima do menu lateral. Funciona
   no toque e no controle: ◀ ▶ escolhe, A confirma, B cancela. Começa no "Não". */
final class DirtDialog {
    private final FrameLayout root;
    private final TextView[] bt = new TextView[2];
    private final Runnable yes, onClose;
    private final float s;
    private int sel = 1;

    DirtDialog(Activity a, float s, String title, String msg, String yesText, String noText, Runnable yes, Runnable onClose) {
        this.yes = yes; this.onClose = onClose; this.s = s;
        root = new FrameLayout(a);
        root.setBackgroundColor(Color.argb(150, 0, 0, 0));
        root.setClickable(true);
        root.setOnClickListener(v -> { if (!isDeaf()) close(false); });   /* tocar fora = Não */
        LinearLayout box = new LinearLayout(a);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setClickable(true);
        Bitmap b = SideMenu.bmp(a, "painel_terra");
        /* tamanho próprio zero: a terra estica com o texto, não o contrário */
        if (b != null) box.setBackground(new BitmapDrawable(a.getResources(), b) {
            @Override public int getIntrinsicWidth() { return -1; }
            @Override public int getIntrinsicHeight() { return -1; }
            @Override public int getMinimumWidth() { return 0; }
            @Override public int getMinimumHeight() { return 0; }
        }); else box.setBackgroundColor(Color.rgb(58, 43, 30));
        box.setPadding(px(100), px(74), px(100), px(80));
        box.addView(SideMenu.text(a, s, title, 60, SideMenu.C_AMBER, true));
        TextView m = SideMenu.text(a, s, msg, 40, SideMenu.C_CREAM, false);
        m.setLineSpacing(px(8), 1);
        m.setPadding(0, px(24), 0, px(40));
        box.addView(m);
        LinearLayout r = new LinearLayout(a);
        String[] t = { yesText, noText };
        for (int i = 0; i < 2; i++) {
            final int k = i;
            bt[i] = SideMenu.text(a, s, t[i], 46, i == 0 ? Color.rgb(20, 33, 13) : SideMenu.C_CREAM, true);
            if (i == 0) bt[i].setShadowLayer(0, 0, 0, 0);
            bt[i].setGravity(Gravity.CENTER);
            bt[i].setClickable(true);
            bt[i].setOnClickListener(v -> { if (!isDeaf()) close(k == 0); });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, px(104), 1);
            if (i == 1) lp.leftMargin = px(36);
            r.addView(bt[i], lp);
        }
        box.addView(r);
        root.addView(box, new FrameLayout.LayoutParams(px(1100), ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.CENTER));
        mark();
        a.addContentView(root, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        root.bringToFront();
    }
    private int px(float v) { return Math.round(v * s); }
    private void mark() {
        for (int i = 0; i < 2; i++) {
            GradientDrawable g = new GradientDrawable();
            g.setCornerRadius(px(18));
            g.setColor(i == 0 ? SideMenu.C_ON : Color.rgb(29, 21, 16));
            g.setStroke(px(i == sel ? 7 : 2), i == sel ? SideMenu.C_AMBER : Color.argb(120, 240, 228, 206));
            bt[i].setBackground(g);
        }
    }
    private boolean closed;
    private long deaf;   /* até quando ignora toques e botões */
    /* aberto sem o jogador pedir: o toque ou botão que ele já ia dar não pode responder */
    DirtDialog guard(int ms) { deaf = android.os.SystemClock.uptimeMillis() + ms; return this; }
    private boolean isDeaf() { return android.os.SystemClock.uptimeMillis() < deaf; }
    void close(boolean ok) {
        if (closed) return;
        closed = true;
        ((ViewGroup) root.getParent()).removeView(root);
        onClose.run();
        if (ok) yes.run();
    }
    void step(int dx) { if (dx != 0) { sel = dx < 0 ? 0 : 1; mark(); } }
    void key(int k, boolean down, int rep) {
        if (!down || rep > 0 || isDeaf()) return;
        if (k == KeyEvent.KEYCODE_DPAD_LEFT) step(-1);
        else if (k == KeyEvent.KEYCODE_DPAD_RIGHT) step(1);
        else if (k == KeyEvent.KEYCODE_BUTTON_B || k == KeyEvent.KEYCODE_BACK) close(false);
        else if (k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_BUTTON_START || k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER) close(sel == 0);
    }
}
