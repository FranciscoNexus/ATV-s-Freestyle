package com.atvsfreestyle;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.view.View;
import java.io.File;

/* Tela do logo ("Aperte A"): a versão do jogo e se há atualização, na linha e na
   letra do "© 2008 Disney" do jogo, no centro. Medidas em telas de 900 de altura,
   tiradas de uma captura em 2712x1220. */
final class UpdateView extends View {
    static native int nativeScreen();   /* 0 = outra, 1 = tela do logo, 2 = menu principal */
    private static final float BASE = 786.6f, SIZE = 19.35f, STRETCH = 1.28f, SHADOW = 1.2f, MAX = 0.56f;

    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG), alt = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final String dir;
    private GameFont font;
    private boolean loaded, shown;
    private String msg = "";

    UpdateView(Context c, String gameDir) {
        super(c);
        dir = gameDir;
        setFocusable(false); setVisibility(GONE);
        alt.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.ITALIC)); alt.setTextSize(100);
    }
    void update(boolean on, String s) {
        if (on && !s.equals(msg)) { msg = s; invalidate(); }
        if (on == shown) return;
        shown = on;
        animate().cancel();
        if (on) { setAlpha(0); setVisibility(VISIBLE); animate().alpha(1).setDuration(300); }
        else setVisibility(GONE);
    }
    private float text(String s, Path out) {
        if (!loaded) {   /* só na primeira vez que a tela aparece */
            loaded = true;
            File d = new File(dir);
            for (String n : new String[] { "Data", "UI", "Fonts", "Fonts_Latin.gfx" }) if (d != null) d = Recomp.find(d, n);
            font = d != null ? GameFont.load(d, "Etelka Light Pro") : null;
        }
        if (font != null) return font.text(s, out);
        alt.getTextPath(s, 0, s.length(), 0, 0, out);
        Matrix m = new Matrix(); m.setScale(0.01f, 0.01f); out.transform(m);
        return alt.measureText(s) / 100;
    }
    @Override protected void onDraw(Canvas c) {
        if (getHeight() == 0 || msg.isEmpty()) return;
        float s = getHeight() / 900f, sw = getWidth() / s;
        /* o jogo estica a tela de 16:9 para a do celular; a letra acompanha */
        float k = STRETCH * (sw / 900f) / (16f / 9);
        Path t = new Path(); float w = text(msg, t) * SIZE * k;
        if (w > MAX * sw) { k *= MAX * sw / w; w = MAX * sw; }
        Matrix m = new Matrix(); m.setScale(SIZE * k, SIZE); m.postTranslate((sw - w) / 2, BASE); t.transform(m);
        c.save(); c.scale(s, s);
        p.setStyle(Paint.Style.STROKE); p.setStrokeJoin(Paint.Join.ROUND);
        p.setStrokeWidth(4 * SHADOW); p.setColor(0x40000000); c.drawPath(t, p);
        p.setStrokeWidth(2 * SHADOW); p.setColor(0x80000000); c.drawPath(t, p);
        p.setStyle(Paint.Style.FILL);
        c.translate(SHADOW, SHADOW); p.setColor(0xaa000000); c.drawPath(t, p); c.translate(-SHADOW, -SHADOW);
        p.setColor(0xffcdcdcd); c.drawPath(t, p);
        c.restore();
    }
}
