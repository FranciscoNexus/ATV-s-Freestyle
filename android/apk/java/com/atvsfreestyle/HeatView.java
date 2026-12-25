package com.atvsfreestyle;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;

/* Emoji que mostra o quanto o celular está quente, pela temperatura da bateria
   (a do processador sobe e desce rápido demais). A volta para o emoji anterior
   só acontece meio grau abaixo do limite, para ele não ficar trocando. */
final class HeatView extends View {
    static final int OFF = 0, TL = 1, TC = 2, TR = 3, BL = 4, BC = 5, BR = 6, PADRAO = TL;
    static final String[] FACE = { "🥶", "🙂", "😥", "🥵", "🔥" };
    private static final float[] LIMIT = { 30, 37, 40, 43 };
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint.FontMetrics fm;
    private final float s;
    private int pos, left;
    private volatile int level = -1;
    private final RectF hud = new RectF();   /* onde está o painel de desempenho; vazio = escondido */

    /* s: altura da tela / 1220 */
    HeatView(Context c, float s) {
        super(c);
        this.s = s;
        p.setTextSize(59 * s);
        fm = p.getFontMetrics();
        setFocusable(false);
    }

    static int levelFor(float t, int old) {
        int n = 0;
        while (n < LIMIT.length && t >= LIMIT[n]) n++;
        return old > n && t > LIMIT[old - 1] - 0.5f ? old : n;
    }
    /* chamado pela thread dos sensores */
    void setTemp(float t) {
        int n = levelFor(t, level);
        if (n != level) { level = n; postInvalidate(); }
    }
    /* left: largura do menu lateral, quando ele está aberto */
    void place(int pos, int left, View panel) {
        this.pos = pos; this.left = left;
        if (panel == null || panel.getVisibility() != VISIBLE) hud.setEmpty();
        else hud.set(panel.getX(), panel.getY(), panel.getX() + panel.getWidth() * panel.getScaleX(), panel.getY() + panel.getHeight() * panel.getScaleY());
        invalidate();
    }

    /* canto de cima e da esquerda do emoji, desviando do painel de desempenho */
    float[] spot(float w) {
        float h = fm.descent - fm.ascent, m = 34 * s, gap = 6 * s;
        int col = (pos - 1) % 3;
        float x = col == 0 ? left + m : col == 1 ? left + (getWidth() - left - w) / 2 : getWidth() - m - w;
        /* no topo direito fica embaixo da pausa e do AUTO */
        float y = pos == TR ? 122 * s : pos <= TR ? 20 * s : getHeight() - 24 * s - h;
        if (hud.intersects(x, y, x + w, y + h)) {
            float to = pos <= TR ? hud.bottom + gap : hud.top - gap - h;
            if (to >= 0 && to + h <= getHeight()) y = to;
        }
        return new float[] { x, y };
    }

    @Override protected void onDraw(Canvas c) {
        int l = level;
        if (pos == OFF || l < 0) return;
        float[] at = spot(p.measureText(FACE[l]));
        c.drawText(FACE[l], at[0], at[1] - fm.ascent, p);
    }
}
