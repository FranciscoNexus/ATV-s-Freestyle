package com.atvsfreestyle;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.View;

/* Bandeira do Brasil ou dos EUA, desenhada: fica nítida em qualquer tamanho. */
final class FlagView extends View {
    private final boolean us;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path clip = new Path(), q = new Path();

    FlagView(Context c, boolean us) { super(c); this.us = us; }

    /* largura para uma altura, na proporção de cada bandeira */
    static float ratio(boolean us) { return us ? 1.5f : 10 / 7f; }

    @Override protected void onDraw(Canvas c) {
        float w = getWidth(), h = getHeight(), r = h * 0.09f;
        clip.reset(); clip.addRoundRect(new RectF(0, 0, w, h), r, r, Path.Direction.CW);
        c.save(); c.clipPath(clip);
        p.setStyle(Paint.Style.FILL);
        if (us) usa(c, w, h); else brazil(c, w, h);
        c.restore();
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(1, h * 0.02f)); p.setColor(Color.argb(90, 255, 255, 255));
        c.drawPath(clip, p);
    }
    private void star(Canvas c, float x, float y, float r) {
        q.reset();
        for (int i = 0; i < 10; i++) {
            double a = -Math.PI / 2 + i * Math.PI / 5; float k = i % 2 == 0 ? r : r * 0.382f;
            float sx = x + (float) Math.cos(a) * k, sy = y + (float) Math.sin(a) * k;
            if (i == 0) q.moveTo(sx, sy); else q.lineTo(sx, sy);
        }
        q.close(); c.drawPath(q, p);
    }
    private void usa(Canvas c, float w, float h) {
        for (int i = 0; i < 13; i++) { p.setColor(i % 2 == 0 ? 0xffb22234 : 0xffffffff); c.drawRect(0, h * i / 13, w, h * (i + 1) / 13, p); }
        float cw = w * 0.4f, ch = h * 7 / 13;
        p.setColor(0xff3c3b6e); c.drawRect(0, 0, cw, ch, p);
        p.setColor(0xffffffff);
        for (int y = 0; y < 9; y++) for (int x = 0; x < (y % 2 == 0 ? 6 : 5); x++)
            star(c, cw * (2 * x + (y % 2 == 0 ? 1 : 2)) / 12, ch * (y + 1) / 10, h * 0.031f);
    }
    /* medidas oficiais em módulos: 20 x 14 */
    private void brazil(Canvas c, float w, float h) {
        float m = h / 14, x = w / 2, y = h / 2;
        c.drawColor(0xff009c3b);
        q.reset(); q.moveTo(1.7f * m, y); q.lineTo(x, 1.7f * m); q.lineTo(w - 1.7f * m, y); q.lineTo(x, h - 1.7f * m); q.close();
        p.setColor(0xffffdf00); c.drawPath(q, p);
        p.setColor(0xff002776); c.drawCircle(x, y, 3.5f * m, p);
        c.save(); q.reset(); q.addCircle(x, y, 3.5f * m, Path.Direction.CW); c.clipPath(q);
        /* faixa: arco com centro 2 módulos à esquerda, na base do losango */
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(0.5f * m); p.setColor(0xffffffff);
        c.drawCircle(x - 2 * m, h, 8.25f * m, p);
        p.setStyle(Paint.Style.FILL);
        float[][] st = { { 0.9f, -1.5f }, { -2.4f, 0.3f }, { -1.6f, 1.2f }, { -0.7f, 0.7f }, { 0.1f, 1.5f }, { 0.2f, 2.5f }, { 1.1f, 1.1f }, { 1.9f, 1.8f }, { 2.4f, 0.9f }, { -0.7f, 2.2f }, { 1.0f, 2.3f } };
        for (float[] s : st) star(c, x + s[0] * m, y + s[1] * m, 0.27f * m);
        c.restore();
    }
}
