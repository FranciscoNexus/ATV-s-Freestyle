package com.atvsfreestyle;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.View;
import java.io.File;
import java.util.ArrayList;

/* Corrida em rede: a linha no rodapé com o nome de cada jogador, na cor dele no
   lobby, com a etiqueta LOBBY em cima de quem saiu da prova; e o aviso de quem
   saiu, por 3 segundos. O que mostrar vem de lan_overlay (runtime/lan.c).
   Medidas em telas de 900 de altura. */
final class LanView extends View {
    static native String nativeOverlay(boolean names, boolean msg);
    static final int MSG_MS = 3000;
    static final int[] COLORS = { 0xffaf080a, 0xff0c54be, 0xff188224, 0xffd67006, 0xff781ea0, 0xff00828c, 0xffc41e6e, 0xffaa8c00,
                                  0xff5a3214, 0xff4a5a6a, 0xff64a00a, 0xffe05a50, 0xff28288c, 0xff009664, 0xffa06ec8, 0xff303030 };
    private static final float BAR_W = 119.5f, BAR_H = 27, GAP = 5, SIDE = 8, TOP = 871, NAME = 17, TAG_H = 12, TAG = 10.5f, MSG = 30, MSG_Y = 143, MSG_HALF = 340;

    private static final class Tag { int color; boolean lobby; String name; }
    private final ArrayList<Tag> tags = new ArrayList<>();
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint alt = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final GameFont font;
    private String shown = "", msg;
    private final Runnable hide = () -> { msg = null; invalidate(); };

    LanView(Context c, String gameDir) {
        super(c);
        setFocusable(false);
        File d = new File(gameDir);
        for (String n : new String[] { "Data", "UI", "Fonts", "Fonts_Latin.gfx" }) if (d != null) d = Recomp.find(d, n);
        font = d != null ? GameFont.load(d, "Etelka Medium Pro") : null;
        alt.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD_ITALIC)); alt.setTextSize(100);
    }

    /* 5 vezes por segundo. free: sem menu lateral nem modo foto; race: corrida na tela */
    void update(boolean free, boolean race) {
        setVisibility(free ? VISIBLE : GONE);
        if (!free) return;
        set(nativeOverlay(race, msg == null));
    }
    void set(String s) {
        StringBuilder names = new StringBuilder();
        if (s != null) for (String l : s.split("\n")) {
            if (l.startsWith("N")) names.append(l).append('\n');
            else if (l.startsWith("M")) { msg = l.substring(1); removeCallbacks(hide); postDelayed(hide, MSG_MS); invalidate(); }
        }
        if (names.toString().equals(shown)) return;
        shown = names.toString(); tags.clear();
        for (String l : shown.split("\n")) {
            String[] f = l.split(" ", 3);
            if (f.length < 3) continue;
            Tag t = new Tag();
            t.color = COLORS[Integer.parseInt(f[0].substring(1)) & 15]; t.lobby = f[1].equals("1"); t.name = f[2];
            tags.add(t);
        }
        invalidate();
    }

    private float text(String s, Path out) {
        if (font != null) return font.text(s, out);
        alt.getTextPath(s, 0, s.length(), 0, 0, out);
        Matrix m = new Matrix(); m.setScale(0.01f, 0.01f); out.transform(m);
        return alt.measureText(s) / 100;
    }
    /* centralizado em (x, y); aperta na horizontal o que passar de max */
    private void draw(Canvas c, String s, float x, float y, float size, float stretch, float max, int color, float shadow) {
        Path t = new Path(); float w = text(s, t) * size * stretch, k = w > max ? max / w : 1;
        Matrix m = new Matrix(); m.setScale(size * stretch * k, size); m.postTranslate(x - w * k / 2, y + size * 0.35f);
        t.transform(m);
        p.setShader(null);
        if (shadow > 0) {
            c.save(); c.translate(shadow, shadow); p.setColor(0xaa000000); c.drawPath(t, p); c.restore();
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(shadow * 1.6f); p.setStrokeJoin(Paint.Join.ROUND); p.setColor(0x66000000); c.drawPath(t, p);
            p.setStyle(Paint.Style.FILL);
        }
        p.setColor(color); c.drawPath(t, p);
    }
    private static int mix(int a, int b, float k) {
        int r = 0xff;
        for (int s = 16; s >= 0; s -= 8) r = r << 8 | Math.round((a >> s & 255) * (1 - k) + (b >> s & 255) * k);
        return r;
    }

    /* larguras: todas iguais; só cresce a de nome comprido, enquanto couber na tela */
    static float[] widths(float[] text, float screen) {
        int n = text.length; float room = screen - 2 * SIDE - GAP * (n - 1), base = Math.min(BAR_W, room / n), more = 0;
        float[] w = new float[n];
        for (int i = 0; i < n; i++) { w[i] = Math.max(0, text[i] + 26 - base); more += w[i]; }
        float k = more > room - base * n ? Math.max(0, room - base * n) / more : 1;
        for (int i = 0; i < n; i++) w[i] = base + w[i] * k;
        return w;
    }

    @Override protected void onDraw(Canvas c) {
        if (tags.isEmpty() && msg == null || getHeight() == 0) return;
        float s = getHeight() / 900f, sw = getWidth() / s;
        c.save(); c.scale(s, s);
        int n = tags.size();
        if (n > 0) {
            float[] w = new float[n]; float sum = GAP * (n - 1);
            for (int i = 0; i < n; i++) w[i] = text(tags.get(i).name, new Path()) * NAME;
            w = widths(w, sw);
            for (float v : w) sum += v;
            float x = (sw - sum) / 2;
            for (int i = 0; i < n; x += w[i++] + GAP) bar(c, tags.get(i), x, w[i]);
        }
        if (msg != null) draw(c, msg, sw / 2, MSG_Y, MSG, 1.2f, 2 * MSG_HALF, 0xffffffff, 2);
        c.restore();
    }
    private void bar(Canvas c, Tag t, float x, float w) {
        int col = t.lobby ? mix(mix(t.color, 0xff505050, 0.45f), 0xff000000, 0.2f) : t.color;
        float y = TOP, h = BAR_H, r = x + w, b = y + h;
        if (t.lobby) {
            p.setShader(null); p.setColor(0xffffffff);
            float ty = y - TAG_H + 2;
            c.drawRoundRect(new RectF(x, ty, r, y + 6), 4, 4, p);
            draw(c, "LOBBY", x + w / 2, ty + TAG_H / 2 - 0.5f, TAG, 1.1f, w - 10, 0xff111111, 0);
        }
        /* a barra do lobby deitada: canto de cima da esquerda e de baixo da direita arredondados */
        Path o = new Path();
        o.moveTo(x + 3, b); o.lineTo(x, y + 0.6f * h); o.lineTo(x, y + 0.35f * h);
        o.quadTo(x + 1, y, x + 0.35f * h, y); o.lineTo(r, y); o.quadTo(r - 1, b, r - 0.5f * h, b); o.close();
        p.setShader(new LinearGradient(x, y, r, y, new int[] { mix(col, 0xffffffff, 0.16f), col, mix(col, 0xff000000, 0.22f), col },
                                       new float[] { 0, 0.35f, 0.75f, 1 }, Shader.TileMode.CLAMP));
        c.drawPath(o, p);
        p.setShader(null); p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(1); p.setColor(0x73ffffff); c.drawPath(o, p); p.setStyle(Paint.Style.FILL);
        draw(c, t.name, x + w / 2, y + h / 2, NAME, 1, w - 20, t.lobby ? 0xffc8c8c8 : 0xffffffff, 1.3f);
    }
}
