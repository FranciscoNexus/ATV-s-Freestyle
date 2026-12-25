package com.atvsfreestyle;

import android.content.Context;
import android.view.MotionEvent;
import android.view.View;

/* Modo foto: camada invisível por cima de tudo. Um dedo arrastando gira a câmera em
   volta do piloto; soltar deixa a câmera onde está. Nada é desenhado aqui, para a
   captura de tela sair limpa. O congelamento, o HUD do jogo e a câmera ficam no
   runtime (overrides.c, "modo foto"). */
final class PhotoMode extends View {
    static native void nativePhoto(boolean on);
    static native void nativePhotoDrag(float dx, float dy);   /* em alturas de tela */
    static native int nativePhotoState();                     /* 0 = fora, 1 = entrando, 2 = na tela */

    private static final float SLOP = 0.008f;   /* folga até começar a girar */
    private float x0, y0, x, y, sumX, sumY;
    private long t0;
    private boolean turning, dead;

    PhotoMode(Context c) { super(c); setVisibility(GONE); }

    void open() { dead = false; turning = false; setVisibility(VISIBLE); bringToFront(); }
    void close() { setVisibility(GONE); }

    /* dois ou mais dedos, ou um toque que o sistema tomou: era um gesto de captura
       de tela (arrastar três dedos) ou o de voltar, então desfaz o giro que ele causou */
    private void undo(MotionEvent e) {
        if (!dead && turning && e.getEventTime() - t0 < 500) nativePhotoDrag(-sumX, -sumY);
        dead = true;
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        float h = Math.max(1, getHeight());
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                x0 = x = e.getX(); y0 = y = e.getY(); t0 = e.getEventTime(); sumX = sumY = 0; turning = dead = false;
                break;
            case MotionEvent.ACTION_POINTER_DOWN:
            case MotionEvent.ACTION_CANCEL:
                undo(e);
                break;
            case MotionEvent.ACTION_MOVE: {
                if (dead) break;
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
