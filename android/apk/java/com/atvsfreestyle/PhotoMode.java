package com.atvsfreestyle;

import android.content.Context;
import android.view.MotionEvent;
import android.view.View;

/* Modo foto: camada invisível por cima de tudo. Um dedo arrastando gira a câmera em
   volta do piloto; a pinça de dois dedos aproxima e afasta; soltar deixa a câmera
   onde está. Nada é desenhado aqui, para a captura de tela sair limpa. O
   congelamento, o HUD do jogo e a câmera ficam no runtime (overrides.c, "modo foto"). */
final class PhotoMode extends View {
    static native void nativePhoto(boolean on);
    static native void nativePhotoDrag(float dx, float dy);   /* em alturas de tela */
    static native void nativePhotoZoom(float lnk);            /* ln(abertura nova / antiga dos dedos) */
    static native int nativePhotoState();                     /* 0 = fora, 1 = entrando, 2 = na tela */

    private static final float SLOP = 0.008f;     /* folga até começar a girar */
    private static final float PINCH = 0.02f;     /* folga até a pinça começar */
    private float x0, y0, x, y, sumX, sumY, span0, span, sumZ;
    private long t0;
    private boolean turning, pinching, two, dead;

    PhotoMode(Context c) { super(c); setVisibility(GONE); }

    void open() { dead = turning = pinching = two = false; setVisibility(VISIBLE); bringToFront(); }
    void close() { setVisibility(GONE); }

    /* três ou mais dedos, ou um toque que o sistema tomou: era um gesto de captura de
       tela (arrastar três dedos) ou o de voltar, então desfaz o que ele causou */
    private void undo(MotionEvent e) {
        if (!dead && e.getEventTime() - t0 < 500) undoAll();
        dead = true;
    }
    private void undoAll() {
        if (sumX != 0 || sumY != 0) nativePhotoDrag(-sumX, -sumY);
        if (sumZ != 0) nativePhotoZoom(-sumZ);
        sumX = sumY = sumZ = 0;
    }
    private void one(float px, float py) { x0 = x = px; y0 = y = py; turning = pinching = two = false; }
    private float open(MotionEvent e) { return (float) Math.hypot(e.getX(1) - e.getX(0), e.getY(1) - e.getY(0)); }

    @Override public boolean onTouchEvent(MotionEvent e) {
        float h = Math.max(1, getHeight());
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                one(e.getX(), e.getY()); t0 = e.getEventTime(); sumX = sumY = sumZ = 0; dead = false;
                break;
            case MotionEvent.ACTION_POINTER_DOWN:
                if (e.getPointerCount() > 2) { undo(e); break; }
                if (dead) break;
                /* os dois dedos quase juntos: o primeiro não queria girar */
                if (e.getEventTime() - t0 < 200) undoAll();
                two = true; pinching = false; span0 = span = open(e);
                break;
            case MotionEvent.ACTION_POINTER_UP:
                if (dead || !two) break;
                { int k = e.getActionIndex() == 0 ? 1 : 0; one(e.getX(k), e.getY(k)); }   /* o dedo que ficou volta a girar */
                break;
            case MotionEvent.ACTION_CANCEL:
                undo(e);
                break;
            case MotionEvent.ACTION_MOVE: {
                if (dead) break;
                if (two) {
                    if (e.getPointerCount() < 2) break;
                    float s = Math.max(open(e), 0.03f * h);   /* dedos encostados: sem saltos */
                    if (!pinching) {
                        if (Math.abs(s - span0) < PINCH * h) break;
                        pinching = true; span = s;
                        break;
                    }
                    float k = (float) Math.log(s / Math.max(span, 0.03f * h));
                    span = s; sumZ += k;
                    if (k != 0) nativePhotoZoom(k);
                    break;
                }
                float nx = e.getX(), ny = e.getY();
                if (!turning) {
                    if (Math.hypot(nx - x0, ny - y0) < SLOP * h) break;
                    turning = true; x = nx; y = ny;
                    break;
                }
                float dx = (nx - x) / h, dy = (ny - y) / h;
                x = nx; y = ny; sumX += dx; sumY += dy;
                nativePhotoDrag(dx, dy);
                break; }
        }
        return true;
    }
}
