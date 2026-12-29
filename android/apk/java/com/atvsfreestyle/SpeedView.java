package com.atvsfreestyle;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import java.io.File;

/* Velocímetro, logo à esquerda da barra de adrenalina, com a base e a altura do
   marcador de volta. Os valores vêm do jogo (runtime/velocimetro.c), que também diz
   quando o HUD dele está na tela. A janela tem só o tamanho do desenho.
   Medidas do desenho: 204 x 120; lugar medido em 2712 x 1220. */
final class SpeedView extends View {
    static native boolean nativeSpeed(float[] out);
    private static final float W = 204, H = 120, X = 1502, Y = 1045, K = 1.015f, SCR_W = 2712, SCR_H = 1220, PAD = 6;
    private static final int BARS = 20, RED = 16;   /* 0 a 10000 rpm; vermelho a partir de 8000 */

    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint alt = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final GameFont font, thin;
    private final Path panel = new Path();
    private final Path[] bar = new Path[BARS];
    private final Shader dark, blue;
    private final float[] v = new float[4];
    private int speed = -1, gear = -1, lit = -1, neutral, pw, ph;
    private boolean mph;

    SpeedView(Context c, String gameDir) {
        super(c);
        setFocusable(false); setVisibility(GONE);
        File d = new File(gameDir);
        for (String n : new String[] { "Data", "UI", "Fonts", "Fonts_Latin.gfx" }) if (d != null) d = Recomp.find(d, n);
        font = d != null ? GameFont.load(d, "Etelka Medium Pro") : null;
        thin = d != null ? GameFont.load(d, "Etelka Light Pro") : null;
        alt.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD_ITALIC)); alt.setTextSize(100);
        panel.moveTo(1.5f, 118.5f); panel.lineTo(1.5f, 38); panel.quadTo(4, 1.5f, 42, 1.5f); panel.lineTo(164, 1.5f);
        panel.quadTo(202.5f, 3, 202.5f, 44); panel.lineTo(202.5f, 82); panel.quadTo(201, 116, 168, 118.5f); panel.close();
        for (int i = 0; i < BARS; i++) {
            float f = (i + 0.5f) / BARS, h = 11 + f * 13, x = 15 + i * 8.7f;
            Path b = bar[i] = new Path();
            b.moveTo(x, 109); b.lineTo(x + h * 0.3f, 109 - h); b.lineTo(x + h * 0.3f + 5.8f, 109 - h); b.lineTo(x + 5.8f, 109); b.close();
        }
        dark = new LinearGradient(0, 0, W, 0, new int[] { 0xed1b1b1d, 0xd11b1b1d, 0x991b1b1d }, new float[] { 0, 0.6f, 1 }, Shader.TileMode.CLAMP);
        blue = new LinearGradient(15, 0, 170, 0, 0xff1767d8, 0xff5cc8ff, Shader.TileMode.CLAMP);
    }

    /* 20 vezes por segundo na corrida. free: corrida na tela, sem menu lateral nem modo foto.
       Devolve se está à vista. */
    boolean update(boolean free) {
        if (!free || !nativeSpeed(v)) { if (getVisibility() != GONE) setVisibility(GONE); return false; }
        place();
        int g = Math.round(v[1]);
        if (g != 6) neutral = 0; else if (gear > 0 && gear < 6 && ++neutral < 8) g = gear;   /* o ponto morto entre duas marchas não pisca */
        set(Math.round(v[0]), g, v[2], v[3] != 0);
        if (getVisibility() != VISIBLE) setVisibility(VISIBLE);
        return true;
    }
    void set(int s, int g, float rpm, boolean m) {
        int n = Math.max(0, Math.min(BARS, (int) Math.ceil(rpm / 10000f * BARS - 0.5f)));
        if (s == speed && g == gear && n == lit && m == mph) return;
        speed = s; gear = g; lit = n; mph = m;
        invalidate();
    }
    private void place() {
        View up = (View) getParent();
        if (up == null || up.getWidth() == 0 || up.getWidth() == pw && up.getHeight() == ph) return;
        pw = up.getWidth(); ph = up.getHeight();
        float sx = pw / SCR_W, sy = ph / SCR_H;
        FrameLayout.LayoutParams l = new FrameLayout.LayoutParams(Math.round((W * K + 2 * PAD) * sx), Math.round((H * K + 2 * PAD) * sy));
        l.leftMargin = Math.round((X - PAD) * sx); l.topMargin = Math.round((Y - PAD) * sy);
        setLayoutParams((ViewGroup.LayoutParams) l);
    }

    private float text(GameFont f, String s, Path out) {
        if (f != null) return f.text(s, out);
        alt.getTextPath(s, 0, s.length(), 0, 0, out);
        Matrix m = new Matrix(); m.setScale(0.01f, 0.01f); out.transform(m);
        return alt.measureText(s) / 100;
    }
    /* base da letra em y; align: 1 = termina em x, 0.5 = centralizado; track = distância extra entre as letras */
    private void draw(Canvas c, GameFont f, String s, float x, float y, float size, float stretch, float align, float track, int color) {
        Path all = new Path(); float w = 0;
        for (int i = 0; i < s.length(); i++) {
            Path t = new Path(); float a = text(f, s.substring(i, i + 1), t);
            all.addPath(t, w, 0); w += a + track / size;
        }
        Matrix m = new Matrix(); m.setScale(size * stretch, size); m.postTranslate(x - w * size * stretch * align, y);
        all.transform(m);
        p.setShader(null);
        c.save(); c.translate(2.5f, 3);
        p.setStyle(Paint.Style.STROKE); p.setStrokeJoin(Paint.Join.ROUND);
        p.setStrokeWidth(3); p.setColor(0x40000000); c.drawPath(all, p);
        p.setStrokeWidth(1.4f); p.setColor(0x66000000); c.drawPath(all, p);
        p.setStyle(Paint.Style.FILL); p.setColor(0xd9000000); c.drawPath(all, p);
        c.restore();
        p.setColor(color); c.drawPath(all, p);
    }

    @Override protected void onDraw(Canvas c) {
        if (speed < 0 || getWidth() == 0) return;
        c.save();
        c.scale(getWidth() / (W * K + 2 * PAD), getHeight() / (H * K + 2 * PAD));
        c.translate(PAD, PAD); c.scale(K, K);
        p.setStyle(Paint.Style.FILL); p.setColor(0xff000000); p.setShader(dark); c.drawPath(panel, p);
        p.setShader(null); p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2); p.setColor(0x6be1e1e1); c.drawPath(panel, p);
        p.setStyle(Paint.Style.FILL);
        draw(c, font, String.valueOf(speed), 136, 71, 56, 1.24f, 1, -1.5f, 0xffffffff);
        draw(c, font, gear == 0 ? "R" : gear >= 6 ? "N" : String.valueOf(gear), 166, 40, 37, 1.2f, 0.5f, 0, 0xffffc62e);
        draw(c, thin, mph ? "mph" : "km/h", 166, 71, 19.5f, 1.16f, 0.5f, 0, 0xffdedede);
        for (int i = 0; i < BARS; i++) {
            boolean red = i >= RED, on = i < lit;
            p.setShader(null); p.setColor(on ? red ? 0xffff3028 : 0xff000000 : red ? 0x99e12d26 : 0x3dffffff);
            if (on && !red) p.setShader(blue);
            c.drawPath(bar[i], p);
        }
        p.setShader(null);
        c.restore();
    }
}
