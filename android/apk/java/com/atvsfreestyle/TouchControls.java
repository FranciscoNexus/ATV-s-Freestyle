package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/* Controle de toque desenhado por cima do jogo. Dois layouts, nas posições das
   imagens de referência (1280x720):
     corrida: analógico, acelerador, freio, A/B/Y (manobras), A/B/Y coloridos
              (a mesma manobra com variação = + LB), X (boost), estrela (manobra
              especial = LB + RB) e pausa (Esc);
     menus:   analógico, voltar (B) e confirmar (A).
   Cada botão aceita toque em toda a sua área; vários dedos ao mesmo tempo, e o
   dedo pode deslizar de um botão para outro. O estado vai para o controle
   virtual do jogo (input_pad.c), somado ao controle físico.

   Edição: arrastar os botões, barra de transparência embaixo, Salvar. As
   posições ficam salvas como fração da tela (valem em qualquer resolução). */
public class TouchControls extends View {
    static native void nativeTouch(int buttons, int lx, int ly, int lt, int rt, int rx, int ry);
    static native void nativeType(String text);
    static native int nativeRaceState();
    static native int nativeSkipPrompt();
    static native int nativeTextActive();

    /* botões no formato XInput (como em input_pad.c) */
    static final int B_START = 0x10, B_LB = 0x100, B_RB = 0x200,
        B_A = 0x1000, B_B = 0x2000, B_X = 0x4000, B_Y = 0x8000;

    static final int K_STICK = 0, K_ROUND = 1, K_PEDAL = 2, K_STAR = 3;
    /* aparência dos botões redondos */
    static final int S_GHOST = 0, S_COLOR = 1, S_PAUSE = 2, S_BACK = 3, S_OK = 4, S_SWAP = 5, S_KB = 6;
    /* botão que não vai para o jogo: troca o layout */
    static final int M_SWAP = 0x40000000, M_KB = 0x20000000;

    static final class Btn {
        final String id; final int kind, style, mask, trig; final String label; final int color;
        final float dx, dy;      /* posição padrão na imagem 1280x720 */
        final float w, h;        /* raio (redondos e analógico) ou largura/altura (pedal), em px da imagem */
        float cx, cy;            /* centro atual na tela (px) */
        boolean down;
        Btn(String id, int kind, int style, int mask, int trig, String label, int color, float dx, float dy, float w, float h) {
            this.id = id; this.kind = kind; this.style = style; this.mask = mask; this.trig = trig;
            this.label = label; this.color = color; this.dx = dx; this.dy = dy; this.w = w; this.h = h;
        }
    }

    static final int YEL = Color.rgb(250, 205, 20), RED = Color.rgb(230, 30, 40), GRN = Color.rgb(20, 170, 70), BLU = Color.rgb(25, 110, 230);
    /* trig: 1 = acelerador (RT), 2 = freio (LT) */
    static Btn[] race() {
        return new Btn[] {
            new Btn("stick", K_STICK, 0, 0, 0, null, 0, 303, 433, 105, 0),
            new Btn("gas", K_PEDAL, 0, 0, 1, null, 0, 1191, 430, 97, 184),
            new Btn("brake", K_PEDAL, 0, 0, 2, null, 0, 1060, 475, 125, 90),
            new Btn("a", K_ROUND, S_GHOST, B_A, 0, "A", 0, 1093, 385, 27, 0),
            new Btn("b", K_ROUND, S_GHOST, B_B, 0, "B", 0, 1093, 318, 27, 0),
            new Btn("y", K_ROUND, S_GHOST, B_Y, 0, "Y", 0, 1091, 245, 27, 0),
            new Btn("a2", K_ROUND, S_COLOR, B_A | B_LB, 0, "A", GRN, 1022, 385, 27, 0),
            new Btn("b2", K_ROUND, S_COLOR, B_B | B_LB, 0, "B", RED, 1022, 318, 27, 0),
            new Btn("y2", K_ROUND, S_COLOR, B_Y | B_LB, 0, "Y", YEL, 1022, 245, 27, 0),
            new Btn("x", K_ROUND, S_COLOR, B_X, 0, "X", BLU, 1182, 285, 26, 0),
            /* estrela: como o X fica acima do acelerador, ela fica abaixo dele (mesma distância) */
            new Btn("star2", K_STAR, 0, B_LB | B_RB, 0, null, 0, 1182, 575, 36, 0),
            new Btn("pause2", K_ROUND, S_PAUSE, B_START, 0, null, 0, 608, 38, 27, 0),
            new Btn("swap", K_ROUND, S_SWAP, M_SWAP, 0, null, 0, 678, 38, 27, 0),
        };
    }
    static Btn[] menus() {
        return new Btn[] {
            new Btn("stick", K_STICK, 0, 0, 0, null, 0, 304, 425, 100, 0),
            new Btn("back", K_ROUND, S_BACK, B_B, 0, null, 0, 1077, 256, 45, 0),
            new Btn("ok", K_ROUND, S_OK, B_A, 0, null, 0, 1195, 256, 45, 0),
            new Btn("swap", K_ROUND, S_SWAP, M_SWAP, 0, null, 0, 678, 38, 27, 0),
            /* teclado do celular (nome do ATV) */
            new Btn("kb", K_ROUND, S_KB, M_KB, 0, null, 0, 1136, 168, 30, 0),
        };
    }

    public interface Host { void onEditDone(); }

    private final SharedPreferences prefs;
    private final Btn[][] layouts = { race(), menus() };
    private int cur;                 /* 0 corrida, 1 menus */
    private boolean editing;
    private Host host;
    private float alpha;
    private boolean haptic;
    private int lastW, lastH;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final android.graphics.PorterDuffXfermode CLEAR = new android.graphics.PorterDuffXfermode(android.graphics.PorterDuff.Mode.CLEAR);
    /* toque no 🔄: troca o layout na hora; o automático volta na próxima mudança da corrida */
    public interface SwapListener { void onSwap(int layout); }
    private SwapListener swapL;
    void setSwapListener(SwapListener l) { swapL = l; }
    public interface KbListener { void onKeyboard(); }
    private KbListener kbL;
    void setKbListener(KbListener l) { kbL = l; }
    /* tamanho dos botões: barra de 10% a 60%; 20% = tamanho das imagens, padrão 25% */
    private float sizePct;
    private float k() { return sizePct / 20f; }
    /* câmera: dedo arrastado na metade direita, fora dos botões = analógico direito */
    private int camPtr = -1; private float camX0, camY0, camX, camY;
    private final Path path = new Path();
    private final RectF rf = new RectF();
    private final float dp;

    /* dedos: qual botão cada ponteiro segura (até 10) */
    private final Btn[] owner = new Btn[10];
    private float stickX, stickY;    /* -1..1 */
    private int stickPtr = -1;
    /* edição */
    private Btn drag; private float dragOx, dragOy;
    private final RectF rSave = new RectF(), rSwap = new RectF(), rReset = new RectF(), rBar = new RectF(), rBar2 = new RectF();
    private boolean barDrag, bar2Drag;

    public TouchControls(Context c, SharedPreferences prefs) {
        super(c);
        this.prefs = prefs;
        dp = c.getResources().getDisplayMetrics().density;
        alpha = prefs.getFloat("tc_alpha", 0.75f);
        sizePct = prefs.getFloat("tc_size", 25f);
        /* 0.28: o padrão passou de 30% para 25%; quem estava no padrão antigo vai para o novo */
        if (prefs.getInt("tc_ver", 0) < 28) {
            if (Math.abs(sizePct - 30f) < 0.01f) sizePct = 25f;
            SharedPreferences.Editor ed = prefs.edit().putInt("tc_ver", 28).putFloat("tc_size", sizePct);
            for (int l = 0; l < layouts.length; l++) for (Btn b : layouts[l])
                if (b.mask == M_KB) { ed.remove(key(l, b, "x")); ed.remove(key(l, b, "y")); }   /* teclado foi para cima de voltar/avançar */
            ed.apply();
        }
        haptic = prefs.getBoolean("tc_haptic", true);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        p.setTextAlign(Paint.Align.CENTER);
    }

    void setHost(Host h) { host = h; }
    int layout() { return cur; }
    boolean isEditing() { return editing; }
    void setHaptic(boolean on) { haptic = on; }

    void setLayout(int l) {
        if (l == cur) return;
        releaseAll();
        cur = l;
        invalidate();
    }

    private String key(int l, Btn b, String k) { return "tc_" + (l == 0 ? "race_" : "menu_") + b.id + "_" + k; }

    private float scale() { return getHeight() / 720f * k(); }
    /* grupo do botão: 0 analógico, 1 lado direito, 2 topo (pausa/troca) */
    private static int grp(Btn b) { return b.kind == K_STICK ? 0 : b.dy < 80 ? 2 : 1; }
    /* aumenta/diminui cada grupo em volta do próprio centro (os botões não se encostam) */
    private void rescale(Btn[] L, float f) {
        for (int g = 0; g < 3; g++) {
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f; int n = 0;
            for (Btn b : L) if (grp(b) == g) { x0 = Math.min(x0, b.cx); x1 = Math.max(x1, b.cx); y0 = Math.min(y0, b.cy); y1 = Math.max(y1, b.cy); n++; }
            if (n == 0) continue;
            float gx = (x0 + x1) / 2, gy = (y0 + y1) / 2;
            for (Btn b : L) if (grp(b) == g) { b.cx = gx + (b.cx - gx) * f; b.cy = gy + (b.cy - gy) * f; }
        }
        clampAll(L);
    }
    private void clampAll(Btn[] L) {
        float s = scale(), W = getWidth(), H = getHeight();
        for (Btn b : L) {
            float hw = (b.kind == K_PEDAL ? b.w / 2 : b.w) * s, hh = (b.kind == K_PEDAL ? b.h / 2 : b.w) * s;
            b.cx = Math.max(hw, Math.min(W - hw, b.cx));
            b.cy = Math.max(hh, Math.min(H - hh, b.cy));
        }
    }

    /* posição padrão: o que está na metade esquerda da imagem fica à mesma
       distância da borda esquerda, o da direita à mesma distância da direita
       (na proporção da altura), como nas imagens; o do meio fica no meio */
    private void place() {
        int W = getWidth(), H = getHeight();
        if (W == 0 || H == 0) return;
        float s = H / 720f;
        for (int l = 0; l < 2; l++) {
            boolean saved = false;
            for (Btn b : layouts[l]) {
                float fx = prefs.getFloat(key(l, b, "x"), -1), fy = prefs.getFloat(key(l, b, "y"), -1);
                if (fx >= 0 && fy >= 0) { b.cx = fx * W; b.cy = fy * H; saved = true; continue; }
                if (Math.abs(b.dx - 640) < 80) b.cx = W / 2f + (b.dx - 640) * s;
                else if (b.dx < 640) b.cx = b.dx * s;
                else b.cx = W - (1280 - b.dx) * s;
                b.cy = b.dy * s;
            }
            /* posições salvas guardam o tamanho em que foram salvas (antes da 0.27: 1) */
            float ks = saved ? prefs.getFloat("tc_pos_k", 1f) : 1f;
            rescale(layouts[l], k() / ks);
        }
        lastW = W; lastH = H;
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { place(); }

    /* ---------- desenho ---------- */
    @Override protected void onDraw(Canvas c) {
        if (getWidth() != lastW || getHeight() != lastH) place();
        float s = scale();
        int a = Math.round(255 * alpha);
        for (Btn b : layouts[cur]) {
            if (!shown(b)) continue;
            switch (b.kind) {
                case K_STICK: drawStick(c, b, s, a); break;
                case K_PEDAL: drawPedal(c, b, s, a); break;
                case K_STAR: drawStar(c, b, s, a); break;
                default: drawRound(c, b, s, a); break;
            }
            if (editing && drag == b) {
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(3 * dp); p.setColor(Color.argb(255, 120, 200, 255));
                float r = radius(b, s) + 6 * dp;
                c.drawCircle(b.cx, b.cy, r, p);
            }
        }
        if (editing) drawEditor(c);
    }

    private static int wa(int color, int a) { return Color.argb(a * Color.alpha(color) / 255, Color.red(color), Color.green(color), Color.blue(color)); }

    private void drawStick(Canvas c, Btn b, float s, int a) {
        float R = b.w * s;
        a = Math.round(a * (0.35f + 0.65f * alpha));   /* o branco do analógico aparece mais: no mínimo fica bem mais fraco */
        /* base: círculo cinza translúcido com borda branca, setas e pontos */
        p.setStyle(Paint.Style.FILL); p.setColor(wa(Color.argb(110, 40, 40, 40), a)); c.drawCircle(b.cx, b.cy, R, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 3 * s)); p.setColor(wa(Color.WHITE, a)); c.drawCircle(b.cx, b.cy, R, p);
        p.setStyle(Paint.Style.FILL); p.setColor(wa(Color.WHITE, a));
        float t = 9 * s, d = R * 0.72f;
        for (int i = 0; i < 4; i++) {
            double ang = Math.PI / 2 * i;
            float ux = (float) Math.cos(ang), uy = (float) Math.sin(ang);
            float tx = b.cx + ux * (d + t), ty = b.cy + uy * (d + t);
            path.reset();
            path.moveTo(tx, ty);
            path.lineTo(b.cx + ux * (d - t * 0.4f) - uy * t, b.cy + uy * (d - t * 0.4f) + ux * t);
            path.lineTo(b.cx + ux * (d - t * 0.4f) + uy * t, b.cy + uy * (d - t * 0.4f) - ux * t);
            path.close();
            c.drawPath(path, p);
            double ang2 = ang + Math.PI / 4;
            c.drawCircle(b.cx + (float) Math.cos(ang2) * R * 0.75f, b.cy + (float) Math.sin(ang2) * R * 0.75f, 3.5f * s, p);
        }
        /* pino */
        float kr = R * 0.45f;
        float kx = b.cx + (b == stickBtn() ? stickX : 0) * (R - kr * 0.5f);
        float ky = b.cy + (b == stickBtn() ? stickY : 0) * (R - kr * 0.5f);
        p.setShader(new LinearGradient(kx, ky - kr, kx, ky + kr, wa(Color.rgb(200, 200, 200), a), wa(Color.rgb(120, 120, 120), a), Shader.TileMode.CLAMP));
        c.drawCircle(kx, ky, kr, p);
        p.setShader(null);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 3 * s)); p.setColor(wa(Color.WHITE, a));
        c.drawCircle(kx, ky, kr, p);
    }

    private void drawPedal(Canvas c, Btn b, float s, int a) {
        float w = b.w * s, h = b.h * s, l = b.cx - w / 2, t = b.cy - h / 2;
        float press = b.down ? 0.94f : 1f;
        float cw = w * press, ch = h * press;
        l = b.cx - cw / 2; t = b.cy - ch / 2;
        rf.set(l, t, l + cw, t + ch);
        float rr = Math.min(cw, ch) * 0.18f;
        p.setStyle(Paint.Style.FILL);
        p.setShader(new LinearGradient(l, t, l + cw, t + ch,
            new int[] { wa(Color.rgb(235, 235, 235), a), wa(Color.rgb(150, 150, 150), a), wa(Color.rgb(225, 225, 225), a) },
            null, Shader.TileMode.CLAMP));
        c.drawRoundRect(rf, rr, rr, p);
        p.setShader(null);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(1.5f, 2 * s)); p.setColor(wa(Color.rgb(90, 90, 90), a));
        c.drawRoundRect(rf, rr, rr, p);
        /* frisos pretos verticais */
        p.setStyle(Paint.Style.FILL); p.setColor(wa(Color.rgb(15, 15, 15), a));
        int n = b.w > b.h ? 7 : 5;
        float mx = cw * 0.12f, my = ch * 0.12f, gap = (cw - 2 * mx) / n, sw = gap * 0.42f;
        for (int i = 0; i < n; i++) {
            float x = l + mx + gap * i + (gap - sw) / 2;
            rf.set(x, t + my, x + sw, t + ch - my);
            c.drawRoundRect(rf, sw / 2, sw / 2, p);
        }
    }

    private void drawStar(Canvas c, Btn b, float s, int a) {
        float R = b.w * s * (b.down ? 0.92f : 1f), r = R * 0.45f;
        path.reset();
        for (int i = 0; i < 10; i++) {
            double ang = -Math.PI / 2 + Math.PI / 5 * i;
            float rad = i % 2 == 0 ? R : r;
            float x = b.cx + (float) Math.cos(ang) * rad, y = b.cy + (float) Math.sin(ang) * rad;
            if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
        }
        path.close();
        p.setStyle(Paint.Style.FILL);
        p.setShader(new LinearGradient(b.cx, b.cy - R, b.cx, b.cy + R, wa(Color.WHITE, a), wa(Color.rgb(170, 200, 230), a), Shader.TileMode.CLAMP));
        c.drawPath(path, p);
        p.setShader(null);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 3 * s)); p.setColor(wa(Color.rgb(230, 190, 60), a));
        c.drawPath(path, p);
    }

    private void drawRound(Canvas c, Btn b, float s, int a) {
        float R = b.w * s * (b.down ? 0.92f : 1f);
        p.setStyle(Paint.Style.FILL);
        switch (b.style) {
            case S_GHOST:     /* preto como os coloridos, letra branca */
                p.setColor(wa(Color.argb(235, 0, 0, 0), a)); c.drawCircle(b.cx, b.cy, R, p);
                p.setColor(wa(Color.WHITE, a)); label(c, b, R);
                break;
            case S_KB: {      /* teclado: retângulo com teclas */
                p.setColor(wa(Color.argb(90, 255, 255, 255), a)); c.drawCircle(b.cx, b.cy, R, p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 3.5f * s)); p.setColor(wa(Color.BLACK, a));
                c.drawCircle(b.cx, b.cy, R, p);
                float kw = R * 1.1f, kh = R * 0.7f;
                rf.set(b.cx - kw / 2, b.cy - kh / 2, b.cx + kw / 2, b.cy + kh / 2);
                p.setStrokeWidth(Math.max(1.5f, 2.5f * s)); c.drawRoundRect(rf, kh * 0.15f, kh * 0.15f, p);
                p.setStyle(Paint.Style.FILL);
                float ks = kw / 7f;
                for (int row = 0; row < 2; row++) for (int col = 0; col < 5; col++)
                    c.drawRect(b.cx - kw / 2 + ks * (col + 1) - ks * 0.3f, b.cy - kh * 0.25f + row * kh * 0.25f - ks * 0.25f,
                               b.cx - kw / 2 + ks * (col + 1) + ks * 0.3f, b.cy - kh * 0.25f + row * kh * 0.25f + ks * 0.25f, p);
                c.drawRect(b.cx - kw * 0.25f, b.cy + kh * 0.22f - ks * 0.25f, b.cx + kw * 0.25f, b.cy + kh * 0.22f + ks * 0.25f, p);
                break; }
            case S_COLOR:
                p.setColor(wa(Color.argb(235, 0, 0, 0), a)); c.drawCircle(b.cx, b.cy, R, p);
                p.setColor(wa(b.color, a)); label(c, b, R);
                break;
            case S_SWAP: {   /* 🔄: duas setas em círculo */
                p.setColor(wa(Color.argb(40, 255, 255, 255), a)); c.drawCircle(b.cx, b.cy, R, p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 3.5f * s)); p.setColor(wa(Color.BLACK, a));
                c.drawCircle(b.cx, b.cy, R, p);
                float rr = R * 0.5f;
                rf.set(b.cx - rr, b.cy - rr, b.cx + rr, b.cy + rr);
                p.setStrokeWidth(Math.max(2, 3f * s)); p.setStrokeCap(Paint.Cap.ROUND);
                c.drawArc(rf, 200, 130, false, p);
                c.drawArc(rf, 20, 130, false, p);
                p.setStrokeCap(Paint.Cap.BUTT);
                p.setStyle(Paint.Style.FILL);
                for (int k = 0; k < 2; k++) {   /* pontas das setas no fim de cada arco */
                    double ang = Math.toRadians(k == 0 ? 330 : 150);
                    float ex = b.cx + (float) Math.cos(ang) * rr, ey = b.cy + (float) Math.sin(ang) * rr;
                    float tx = (float) -Math.sin(ang), ty = (float) Math.cos(ang);   /* tangente (sentido horário) */
                    float hs = R * 0.24f;
                    path.reset();
                    path.moveTo(ex + tx * hs, ey + ty * hs);
                    path.lineTo(ex - ty * hs * 0.8f, ey + tx * hs * 0.8f);
                    path.lineTo(ex + ty * hs * 0.8f, ey - tx * hs * 0.8f);
                    path.close();
                    c.drawPath(path, p);
                }
                break; }
            case S_PAUSE: {
                p.setColor(wa(Color.argb(40, 255, 255, 255), a)); c.drawCircle(b.cx, b.cy, R, p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 3.5f * s)); p.setColor(wa(Color.BLACK, a));
                c.drawCircle(b.cx, b.cy, R, p);
                p.setStyle(Paint.Style.FILL);
                float bw = R * 0.16f, bh = R * 0.62f, g = R * 0.16f;
                rf.set(b.cx - g - bw, b.cy - bh / 2, b.cx - g, b.cy + bh / 2); c.drawRoundRect(rf, bw / 2, bw / 2, p);
                rf.set(b.cx + g, b.cy - bh / 2, b.cx + g + bw, b.cy + bh / 2); c.drawRoundRect(rf, bw / 2, bw / 2, p);
                break; }
            default: {   /* voltar e confirmar: círculo claro com contorno e símbolo pretos */
                p.setColor(wa(Color.argb(90, 255, 255, 255), a)); c.drawCircle(b.cx, b.cy, R, p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(Math.max(2, 5 * s)); p.setColor(wa(Color.BLACK, a));
                c.drawCircle(b.cx, b.cy, R, p);
                p.setStrokeCap(Paint.Cap.ROUND); p.setStrokeJoin(Paint.Join.ROUND);
                path.reset();
                if (b.style == S_BACK) {
                    p.setStrokeWidth(Math.max(3, 9 * s));
                    path.moveTo(b.cx + R * 0.12f, b.cy - R * 0.42f);
                    path.lineTo(b.cx - R * 0.28f, b.cy);
                    path.lineTo(b.cx + R * 0.12f, b.cy + R * 0.42f);
                } else {
                    p.setStrokeWidth(Math.max(2, 5 * s));
                    path.moveTo(b.cx - R * 0.42f, b.cy + R * 0.02f);
                    path.lineTo(b.cx - R * 0.12f, b.cy + R * 0.30f);
                    path.lineTo(b.cx + R * 0.42f, b.cy - R * 0.25f);
                }
                c.drawPath(path, p);
                p.setStrokeCap(Paint.Cap.BUTT);
                break; }
        }
    }

    private void label(Canvas c, Btn b, float R) {
        p.setTextSize(R * 1.25f);
        Paint.FontMetrics fm = p.getFontMetrics();
        c.drawText(b.label, b.cx, b.cy - (fm.ascent + fm.descent) / 2, p);
    }

    private float radius(Btn b, float s) {
        if (b.kind == K_PEDAL) return (float) Math.hypot(b.w, b.h) * s / 2;
        return b.w * s;
    }

    /* ---------- área de toque: a figura inteira, com uma folga pequena ---------- */
    private boolean hit(Btn b, float x, float y, float s) {
        float m = 6 * s;
        if (b.kind == K_PEDAL)
            return Math.abs(x - b.cx) <= b.w * s / 2 + m && Math.abs(y - b.cy) <= b.h * s / 2 + m;
        float r = b.w * s + m;
        float dx = x - b.cx, dy = y - b.cy;
        return dx * dx + dy * dy <= r * r;
    }

    /* o botão de teclado só existe quando o jogo tem uma caixa de texto aberta */
    private boolean textActive;
    void setTextActive(boolean on) {
        if (on == textActive) return;
        textActive = on;
        if (!on) for (Btn[] L : layouts) for (Btn b : L) if (b.mask == M_KB) b.down = false;
        invalidate();
    }
    private boolean shown(Btn b) { return b.mask != M_KB || textActive || editing; }

    private Btn find(float x, float y, boolean withStick) {
        float s = scale();
        Btn[] L = layouts[cur];
        for (int i = L.length - 1; i >= 0; i--) {
            Btn b = L[i];
            if (b.kind == K_STICK && !withStick) continue;
            if (!shown(b)) continue;
            if (hit(b, x, y, s)) return b;
        }
        return null;
    }

    private Btn stickBtn() { for (Btn b : layouts[cur]) if (b.kind == K_STICK) return b; return null; }

    /* ---------- toque durante o jogo ---------- */
    @Override public boolean onTouchEvent(MotionEvent e) {
        if (editing) return editTouch(e);
        int act = e.getActionMasked(), idx = e.getActionIndex();
        switch (act) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int id = e.getPointerId(idx);
                Btn b = find(e.getX(idx), e.getY(idx), true);
                if (b == null) {
                    /* metade direita, fora dos botões: câmera (só um dedo por vez) */
                    if (e.getX(idx) > getWidth() / 2f && camPtr < 0) { camPtr = id; camX0 = e.getX(idx); camY0 = e.getY(idx); camX = camY = 0; }
                    return true;   /* senão o dedo fica livre e pode deslizar até um botão */
                }
                if (id < owner.length) owner[id] = b;
                if (b.kind == K_STICK) { stickPtr = id; moveStick(b, e.getX(idx), e.getY(idx)); }
                else press(b);
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int id = e.getPointerId(i);
                    if (id >= owner.length) continue;
                    float x = e.getX(i), y = e.getY(i);
                    if (id == stickPtr) { Btn sb = owner[id]; if (sb != null) moveStick(sb, x, y); continue; }
                    if (id == camPtr) {   /* arrastar 70 dp = analógico direito no fim */
                        float r = 70 * dp;
                        camX = Math.max(-1, Math.min(1, (x - camX0) / r));
                        camY = Math.max(-1, Math.min(1, (y - camY0) / r));
                        continue;
                    }
                    /* o dedo pode deslizar de um botão para outro */
                    Btn now = find(x, y, false), was = owner[id];
                    if (now != was) {
                        owner[id] = now;
                        if (was != null && !held(was)) was.down = false;
                        if (now != null) press(now);
                    }
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_CANCEL: {
                if (act == MotionEvent.ACTION_CANCEL) { releaseAll(); break; }
                int id = e.getPointerId(idx);
                if (id == camPtr) { camPtr = -1; camX = camY = 0; }
                if (id >= owner.length) break;
                Btn b = owner[id];
                owner[id] = null;
                if (id == stickPtr) { stickPtr = -1; stickX = stickY = 0; }
                else if (b != null && !held(b)) b.down = false;
                break;
            }
        }
        send();
        if (visualChanged()) invalidate();   /* redesenha só quando algo muda na tela */
        return true;
    }

    /* o desenho por cima do jogo custa GPU: nada de redesenhar a cada amostra do toque */
    private int lastDownMask = -1; private int lastKx = Integer.MIN_VALUE, lastKy;
    private boolean visualChanged() {
        int m = 0, i = 0;
        for (Btn b : layouts[cur]) { if (b.down) m |= 1 << i; i++; }
        int kx = Math.round(stickX * 40), ky = Math.round(stickY * 40);
        if (m == lastDownMask && kx == lastKx && ky == lastKy) return false;
        lastDownMask = m; lastKx = kx; lastKy = ky;
        return true;
    }

    private boolean anyDown() { for (Btn b : owner) if (b != null) return true; return false; }
    private boolean held(Btn b) { for (Btn o : owner) if (o == b) return true; return false; }

    private void press(Btn b) {
        if (b.mask == M_KB) {
            if (!b.down && kbL != null) post(() -> kbL.onKeyboard());
            b.down = true;
            return;
        }
        if (b.mask == M_SWAP) {
            if (!b.down) {
                if (haptic) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY, HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING);
                int nl = cur ^ 1;
                post(() -> { setLayout(nl); if (swapL != null) swapL.onSwap(nl); });
            }
            b.down = true;
            return;
        }
        if (!b.down && haptic) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY, HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING);
        b.down = true;
    }

    private void moveStick(Btn b, float x, float y) {
        float R = b.w * scale();
        float dx = (x - b.cx) / R, dy = (y - b.cy) / R;
        float m = (float) Math.hypot(dx, dy);
        if (m > 1) { dx /= m; dy /= m; m = 1; }
        /* zona morta pequena no centro */
        if (m < 0.12f) { dx = dy = 0; }
        stickX = dx; stickY = dy;
    }

    void releaseAll() {
        for (int i = 0; i < owner.length; i++) owner[i] = null;
        stickPtr = -1; stickX = stickY = 0;
        camPtr = -1; camX = camY = 0;
        lastDownMask = -1;
        for (Btn[] L : layouts) for (Btn b : L) b.down = false;
        send();
        invalidate();
    }

    private int lastMask = -1, lastLx, lastLy, lastLt, lastRt, lastRx, lastRy;
    private void send() {
        int mask = 0, lt = 0, rt = 0;
        for (Btn b : layouts[cur]) {
            if (!b.down) continue;
            if (b.mask != M_SWAP && b.mask != M_KB) mask |= b.mask;
            if (b.trig == 1) rt = 255;
            if (b.trig == 2) lt = 255;
        }
        int lx = Math.round(stickX * 32767), ly = Math.round(stickY * 32767);
        int rx = Math.round(camX * 32767), ry = Math.round(camY * 32767);
        if (mask == lastMask && lx == lastLx && ly == lastLy && lt == lastLt && rt == lastRt && rx == lastRx && ry == lastRy) return;
        lastMask = mask; lastLx = lx; lastLy = ly; lastLt = lt; lastRt = rt; lastRx = rx; lastRy = ry;
        try { nativeTouch(mask, lx, ly, lt, rt, rx, ry); } catch (Throwable t) { }
    }

    /* ---------- edição ---------- */
    void startEdit() {
        releaseAll();
        editing = true;
        drag = null;
        invalidate();
    }

    private void finishEdit() {
        SharedPreferences.Editor ed = prefs.edit();
        int W = getWidth(), H = getHeight();
        if (W > 0 && H > 0)
            for (int l = 0; l < 2; l++)
                for (Btn b : layouts[l]) {
                    ed.putFloat(key(l, b, "x"), b.cx / W);
                    ed.putFloat(key(l, b, "y"), b.cy / H);
                }
        ed.putFloat("tc_alpha", alpha);
        ed.putFloat("tc_size", sizePct);
        ed.putFloat("tc_pos_k", k());
        ed.apply();
        editing = false;
        drag = null;
        invalidate();
        if (host != null) host.onEditDone();
    }

    private void resetLayout() {
        SharedPreferences.Editor ed = prefs.edit();
        for (Btn b : layouts[cur]) { ed.remove(key(cur, b, "x")); ed.remove(key(cur, b, "y")); }
        ed.commit();
        sizePct = 25f;
        place();
        invalidate();
    }

    private void drawEditor(Canvas c) {
        int W = getWidth(), H = getHeight();
        float u = dp;
        /* faixa de cima: trocar layout, restaurar, salvar */
        p.setStyle(Paint.Style.FILL);
        p.setTextSize(15 * u);
        float bh = 40 * u, top = 10 * u;
        float wSwap = 230 * u, wReset = 170 * u, wSave = 120 * u, gap = 10 * u;
        float total = wSwap + wReset + wSave + 2 * gap, x0 = (W - total) / 2;
        rSwap.set(x0, top, x0 + wSwap, top + bh);
        rReset.set(rSwap.right + gap, top, rSwap.right + gap + wReset, top + bh);
        rSave.set(rReset.right + gap, top, rReset.right + gap + wSave, top + bh);
        pill(c, rSwap, Color.argb(220, 30, 34, 40), "Editando: " + (cur == 0 ? "corrida" : "menus") + "  ⇄");
        pill(c, rReset, Color.argb(220, 30, 34, 40), "Restaurar padrão");
        pill(c, rSave, Color.argb(240, 30, 140, 230), "Salvar");
        p.setColor(Color.argb(230, 255, 255, 255));
        p.setTextSize(13 * u);
        c.drawText("Toque, segure e arraste os botões. Embaixo: tamanho e transparência.", W / 2f, top + bh + 22 * u, p);
        /* barra de tamanho (acima da de transparência): 20% = tamanho das imagens */
        {
            float bm2 = 60 * u, by2 = H - 28 * u - 64 * u;
            rBar2.set(bm2, by2 - 18 * u, W - bm2, by2 + 18 * u);
            p.setStyle(Paint.Style.FILL); p.setColor(Color.argb(200, 20, 22, 26));
            rf.set(rBar2.left - 14 * u, rBar2.top - 4 * u, rBar2.right + 14 * u, rBar2.bottom + 4 * u);
            c.drawRoundRect(rf, 20 * u, 20 * u, p);
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(6 * u); p.setStrokeCap(Paint.Cap.ROUND);
            p.setColor(Color.argb(120, 255, 255, 255)); c.drawLine(rBar2.left, by2, rBar2.right, by2, p);
            float kx2 = rBar2.left + (sizePct - 10f) / 50f * rBar2.width();
            p.setColor(Color.argb(255, 255, 190, 80)); c.drawLine(rBar2.left, by2, kx2, by2, p);
            p.setStrokeCap(Paint.Cap.BUTT);
            p.setStyle(Paint.Style.FILL); p.setColor(Color.WHITE); c.drawCircle(kx2, by2, 12 * u, p);
            p.setTextSize(12 * u); p.setColor(Color.argb(230, 255, 255, 255));
            p.setTextAlign(Paint.Align.LEFT); c.drawText("menor", rBar2.left - 4 * u, rBar2.top - 8 * u, p);
            p.setTextAlign(Paint.Align.RIGHT); c.drawText("tamanho " + Math.round(sizePct) + "%  maior", rBar2.right + 4 * u, rBar2.top - 8 * u, p);
            p.setTextAlign(Paint.Align.CENTER);
        }
        /* barra de transparência na parte de baixo (direita = mais forte) */
        float bm = 60 * u, by = H - 28 * u;
        rBar.set(bm, by - 18 * u, W - bm, by + 18 * u);
        p.setColor(Color.argb(200, 20, 22, 26));
        rf.set(rBar.left - 14 * u, rBar.top - 4 * u, rBar.right + 14 * u, rBar.bottom + 4 * u);
        c.drawRoundRect(rf, 20 * u, 20 * u, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(6 * u); p.setStrokeCap(Paint.Cap.ROUND);
        p.setColor(Color.argb(120, 255, 255, 255));
        c.drawLine(rBar.left, by, rBar.right, by, p);
        float kx = rBar.left + (alpha - 0.1f) / 0.9f * rBar.width();
        p.setColor(Color.argb(255, 120, 200, 255));
        c.drawLine(rBar.left, by, kx, by, p);
        p.setStrokeCap(Paint.Cap.BUTT);
        p.setStyle(Paint.Style.FILL); p.setColor(Color.WHITE);
        c.drawCircle(kx, by, 12 * u, p);
        p.setTextSize(12 * u); p.setColor(Color.argb(230, 255, 255, 255));
        p.setTextAlign(Paint.Align.LEFT); c.drawText("transparente", rBar.left - 4 * u, rBar.top - 8 * u, p);
        p.setTextAlign(Paint.Align.RIGHT); c.drawText(Math.round(alpha * 100) + "%  colorido", rBar.right + 4 * u, rBar.top - 8 * u, p);
        p.setTextAlign(Paint.Align.CENTER);
    }

    private void pill(Canvas c, RectF r, int color, String text) {
        p.setStyle(Paint.Style.FILL); p.setColor(color);
        c.drawRoundRect(r, r.height() / 2, r.height() / 2, p);
        p.setColor(Color.WHITE); p.setTextSize(15 * dp);
        Paint.FontMetrics fm = p.getFontMetrics();
        c.drawText(text, r.centerX(), r.centerY() - (fm.ascent + fm.descent) / 2, p);
    }

    private void setSizeFromX(float x) {
        float f = (x - rBar2.left) / rBar2.width();
        if (f < 0) f = 0; if (f > 1) f = 1;
        float np = Math.round(10f + 50f * f);
        if (np == sizePct) return;
        float ratio = np / sizePct;
        sizePct = np;
        for (Btn[] L : layouts) rescale(L, ratio);
        invalidate();
    }
    private void setAlphaFromX(float x) {
        float f = (x - rBar.left) / rBar.width();
        if (f < 0) f = 0; if (f > 1) f = 1;
        alpha = 0.1f + 0.9f * f;
        invalidate();
    }

    private boolean editTouch(MotionEvent e) {
        float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                if (rSave.contains(x, y)) { finishEdit(); return true; }
                if (rSwap.contains(x, y)) { cur ^= 1; invalidate(); return true; }
                if (rReset.contains(x, y)) { resetLayout(); return true; }
                RectF big = new RectF(rBar.left - 20 * dp, rBar.top - 14 * dp, rBar.right + 20 * dp, rBar.bottom + 14 * dp);
                if (big.contains(x, y)) { barDrag = true; setAlphaFromX(x); return true; }
                RectF big2 = new RectF(rBar2.left - 20 * dp, rBar2.top - 14 * dp, rBar2.right + 20 * dp, rBar2.bottom + 14 * dp);
                if (big2.contains(x, y)) { bar2Drag = true; setSizeFromX(x); return true; }
                drag = find(x, y, true);
                if (drag != null) { dragOx = drag.cx - x; dragOy = drag.cy - y; invalidate(); }
                return true;
            }
            case MotionEvent.ACTION_MOVE:
                if (barDrag) { setAlphaFromX(x); return true; }
                if (bar2Drag) { setSizeFromX(x); return true; }
                if (drag != null) {
                    float nx = x + dragOx, ny = y + dragOy;
                    nx = Math.max(0, Math.min(getWidth(), nx));
                    ny = Math.max(0, Math.min(getHeight(), ny));
                    drag.cx = nx; drag.cy = ny;
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                barDrag = false; bar2Drag = false;
                drag = null;
                invalidate();
                return true;
        }
        return true;
    }
}
