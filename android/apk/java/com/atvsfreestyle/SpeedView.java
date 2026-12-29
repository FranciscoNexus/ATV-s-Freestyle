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
   Medidas do desenho completo: 204 x 120; lugar medido em 2712 x 1220. O jogador escolhe o que
   aparece, e o cartão fica do tamanho disso, com a direita e a base no mesmo lugar. */
final class SpeedView extends View {
    static native boolean nativeSpeed(float[] out);
    private static final int SPEED = 1, RPM = 2, GEAR = 4, ALL = 7;
    /* largura e altura do cartão para cada soma dessas partes */
    private static final float[] CW = { 0, 204, 204, 204, 66, 204, 204, 204 }, CH = { 0, 66, 46, 102, 66, 82, 56, 120 };
    private static final float W0 = 204, H0 = 120, X = 1502, Y = 1045, K = 1.015f, SCR_W = 2712, SCR_H = 1220, PAD = 6;
    private static final int BARS = 20, RED = 16;   /* 0 a 10000 rpm; vermelho a partir de 8000 */

    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint alt = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final GameFont font, thin;
    private final Path panel = new Path();
    private final Path[] bar = new Path[BARS];
    private Shader dark, blue;
    private float W, H;
    private int what;
    private final float[] v = new float[5];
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
    }
    /* o cartão e as barras para o que o jogador escolheu */
    private void shape(int w) {
        what = w & ALL; W = CW[what]; H = CH[what]; pw = 0;
        if (what == 0) return;
        float r = W - 1.5f, b = H - 1.5f, q = Math.min(40, H * 0.4f), e = Math.min(34, Math.min(H * 0.34f, W * 0.4f));
        panel.rewind();
        if (what == ALL) {
            panel.moveTo(1.5f, 118.5f); panel.lineTo(1.5f, 38); panel.quadTo(4, 1.5f, 42, 1.5f); panel.lineTo(164, 1.5f);
            panel.quadTo(202.5f, 3, 202.5f, 44); panel.lineTo(202.5f, 82); panel.quadTo(201, 116, 168, 118.5f);
        } else {
            panel.moveTo(1.5f, b); panel.lineTo(1.5f, q); panel.quadTo(3, 1.5f, q + 2, 1.5f); panel.lineTo(r - q, 1.5f);
            panel.quadTo(r, 2.5f, r, q + 3); panel.lineTo(r, b - e); panel.quadTo(r - 1, b - 2, r - e, b);
        }
        panel.close();
        boolean pair = what == (RPM | GEAR);   /* a marcha ao lado das barras: elas ficam mais juntas e mais altas */
        float step = pair ? 6.9f : 8.7f, bw = pair ? 4.6f : 5.8f, y = H - 11;
        for (int i = 0; i < BARS; i++) {
            float f = (i + 0.5f) / BARS, h = 11 + f * (pair ? 19 : 13), x = 15 + i * step;
            Path t = bar[i] = new Path();
            t.moveTo(x, y); t.lineTo(x + h * 0.3f, y - h); t.lineTo(x + h * 0.3f + bw, y - h); t.lineTo(x + bw, y); t.close();
        }
        dark = new LinearGradient(0, 0, W, 0, new int[] { 0xed1b1b1d, 0xd11b1b1d, 0x991b1b1d }, new float[] { 0, 0.6f, 1 }, Shader.TileMode.CLAMP);
        blue = new LinearGradient(15, 0, what == ALL ? 170 : 15 + 18 * step, 0, 0xff1767d8, 0xff5cc8ff, Shader.TileMode.CLAMP);
        invalidate();
    }

    /* 20 vezes por segundo na corrida. free: corrida na tela, sem menu lateral nem modo foto.
       Devolve se está à vista. */
    boolean update(boolean free) {
        if (!free || !nativeSpeed(v)) { if (getVisibility() != GONE) setVisibility(GONE); return false; }
        if (Math.round(v[4]) != what) shape(Math.round(v[4]));
        if (what == 0) { if (getVisibility() != GONE) setVisibility(GONE); return false; }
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
        l.leftMargin = Math.round((X + (W0 - W) * K - PAD) * sx); l.topMargin = Math.round((Y + (H0 - H) * K - PAD) * sy);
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
        if (speed < 0 || what == 0 || getWidth() == 0) return;
        c.save();
        c.scale(getWidth() / (W * K + 2 * PAD), getHeight() / (H * K + 2 * PAD));
        c.translate(PAD, PAD); c.scale(K, K);
        p.setStyle(Paint.Style.FILL); p.setColor(0xff000000); p.setShader(dark); c.drawPath(panel, p);
        p.setShader(null); p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2); p.setColor(0x6be1e1e1); c.drawPath(panel, p);
        p.setStyle(Paint.Style.FILL);
        if ((what & SPEED) != 0) {
            float y = what == SPEED ? 52 : what == (SPEED | RPM) ? 56 : what == (SPEED | GEAR) ? 66 : 71;
            draw(c, font, String.valueOf(speed), 136, y, 56, 1.24f, 1, -1.5f, 0xffffffff);
            draw(c, thin, mph ? "mph" : "km/h", 166, y, 19.5f, 1.16f, 0.5f, 0, 0xffdedede);
        }
        if ((what & GEAR) != 0) {
            String g = gear == 0 ? "R" : gear >= 6 ? "N" : String.valueOf(gear);
            if (what == GEAR) draw(c, font, g, 33, 50, 48, 1.2f, 0.5f, 0, 0xffffc62e);
            else if (what == (RPM | GEAR)) draw(c, font, g, 178, 42, 40, 1.2f, 0.5f, 0, 0xffffc62e);
            else draw(c, font, g, 166, what == ALL ? 40 : 37, 37, 1.2f, 0.5f, 0, 0xffffc62e);
        }
        for (int i = 0; i < BARS && (what & RPM) != 0; i++) {
            boolean red = i >= RED, on = i < lit;
            p.setShader(null); p.setColor(on ? red ? 0xffff3028 : 0xff000000 : red ? 0x99e12d26 : 0x3dffffff);
            if (on && !red) p.setShader(blue);
            c.drawPath(bar[i], p);
        }
        p.setShader(null);
        c.restore();
    }
}
