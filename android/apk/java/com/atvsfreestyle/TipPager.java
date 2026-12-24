package com.atvsfreestyle;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;

/* Dicas lado a lado: arrastar para os lados troca, sem começo nem fim. Trocam
   sozinhas a cada 7 s; depois de um toque, a primeira espera é de 12 s. */
final class TipPager extends FrameLayout {
    private final int n;
    private float pos, downX, downPos;   /* pos = dica no centro, com fração durante o arrasto */
    private long downT;
    private ValueAnimator anim;
    private View dots;
    private final Runnable auto = () -> { go(Math.round(pos) + 1); later(7000); };

    TipPager(Context c, String[] tips, float px, int color) {
        super(c);
        n = tips.length;
        for (String s : tips) {
            TextView t = new TextView(c);
            t.setText(s); t.setTextColor(color); t.setGravity(Gravity.CENTER);
            t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, px);
            addView(t, new LayoutParams(LayoutParams.MATCH_PARENT, LayoutParams.MATCH_PARENT));
        }
        setClipChildren(true);
    }
    private void later(long ms) { removeCallbacks(auto); postDelayed(auto, ms); }
    @Override protected void onAttachedToWindow() { super.onAttachedToWindow(); later(7000); }
    @Override protected void onDetachedFromWindow() { removeCallbacks(auto); if (anim != null) anim.cancel(); super.onDetachedFromWindow(); }
    @Override protected void onLayout(boolean ch, int l, int t, int r, int b) { super.onLayout(ch, l, t, r, b); place(); }
    int current() { return Math.floorMod(Math.round(pos), n); }
    private void set(float p) { pos = p; place(); if (dots != null) dots.invalidate(); }
    private void place() {
        for (int i = 0; i < n; i++) {
            float d = (i - pos) % n;
            if (d > n / 2f) d -= n; else if (d < -n / 2f) d += n;
            View v = getChildAt(i);
            v.setTranslationX(d * getWidth());
            v.setVisibility(Math.abs(d) < 1 ? VISIBLE : INVISIBLE);
            v.setAlpha(1 - 0.6f * Math.min(1, Math.abs(d)));
        }
    }
    void go(int to) {
        if (anim != null) anim.cancel();
        anim = ValueAnimator.ofFloat(pos, to);
        anim.setDuration(260);
        anim.addUpdateListener(a -> set((float) a.getAnimatedValue()));
        anim.start();
    }
    @Override public boolean onInterceptTouchEvent(MotionEvent e) { return true; }
    @Override public boolean onTouchEvent(MotionEvent e) {
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
            if (anim != null) anim.cancel();
            removeCallbacks(auto);
            getParent().requestDisallowInterceptTouchEvent(true);
            downX = e.getRawX(); downPos = pos; downT = e.getEventTime();
            return true;
        case MotionEvent.ACTION_MOVE:
            set(downPos - (e.getRawX() - downX) / Math.max(1, getWidth()));
            return true;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_CANCEL: {
            float d = pos - downPos;
            int from = Math.round(downPos);
            boolean flick = Math.abs(d) > 0.04f && e.getEventTime() - downT < 250;
            go(flick || Math.abs(d) > 0.2f ? from + (d > 0 ? 1 : -1) : from);
            later(12000);
            return true; }
        }
        return super.onTouchEvent(e);
    }
    /* controle: esquerda e direita também passam as dicas */
    final OnKeyListener keys = (v, k, e) -> {
        if (k != KeyEvent.KEYCODE_DPAD_LEFT && k != KeyEvent.KEYCODE_DPAD_RIGHT) return false;
        if (e.getAction() == KeyEvent.ACTION_DOWN) { go(Math.round(pos) + (k == KeyEvent.KEYCODE_DPAD_RIGHT ? 1 : -1)); later(12000); }
        return true;
    };
    View dots(float u) {
        dots = new View(getContext()) {
            final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(Canvas c) {
                float gap = 42 * u, x = getWidth() / 2f - gap * (n - 1) / 2f, y = getHeight() / 2f;
                int cur = current();
                for (int i = 0; i < n; i++) {
                    p.setColor(i == cur ? 0xffece8be : 0xff4a4f5c);
                    c.drawCircle(x + i * gap, y, (i == cur ? 12 : 8) * u, p);
                }
            }
        };
        return dots;
    }
}
