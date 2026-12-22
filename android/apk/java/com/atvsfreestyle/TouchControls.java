package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

/* Controles de toque por cima do jogo (sistema da 0.47).

   Quatro telas: CHÃO, AR, FIXO (corrida) e MENUS. Na corrida o jogo diz se o
   quadriciclo está no ar (nativeAirMs) e os pedais viram manobras sozinhos; no
   modo fixo (botão 🔄 azul) fica tudo na tela e nada troca.
     chão, AUTO ligado:    acelera sozinho; só nitro e freio na tela
     chão, AUTO desligado: trilho de um dedo só (cima = nitro + acelerador,
                           meio = acelerador, baixo = freio, soltar = para)
     ar:    Y/B/A e a estrela (especial = LB + RB). Arrastar o dedo para fora do
            anel soma o LB (variação); voltar para dentro desfaz sem soltar
     menus: direcional e A/B/X/Y
   Na corrida o analógico nasce onde o polegar encostar, no lado esquerdo.
   Arrastar um espaço vazio do lado direito gira a câmera.

   Medidas em "u": tela de 610 u de altura (2 px por u na de 1220). O que é da
   esquerda guarda a distância da borda esquerda, o resto a da direita.
   O estado vai para o controle virtual do jogo (input_pad.c), somado ao
   controle físico. */
public class TouchControls extends View {
    static native void nativeTouch(int buttons, int lx, int ly, int lt, int rt, int rx, int ry);
    static native void nativeType(String text);
    static native String nativeTextGet();
    static native int nativeRaceState();
    static native int nativeSkipPrompt();
    static native int nativeTextActive();
    static native int nativeAirMs();
    static native int nativeSpecialReady();

    /* botões no formato XInput (como em input_pad.c) */
    static final int B_START = 0x10, B_LB = 0x100, B_RB = 0x200,
        B_A = 0x1000, B_B = 0x2000, B_X = 0x4000, B_Y = 0x8000;

    static final int CHAO = 0, AR = 1, FIXO = 2, MENUS = 3;
    private static final String[] TABS = { "Chão", "Ar", "Fixo", "Menus" };

    private static final int STICK = 0, DPAD = 1, FACE = 2, STAR = 3, NITRO = 4, BRAKE = 5, RAIL = 6, PAUSE = 7, SWAP = 8, AUTO = 9, KB = 10;

    private static final int DARK = Color.rgb(11, 13, 16), CREAM = SideMenu.C_CREAM, AMBER = SideMenu.C_AMBER,
        GOLD = Color.rgb(255, 200, 58), GREEN = Color.rgb(31, 174, 90), SWAP_ON = Color.rgb(47, 143, 232);
    /* A, B, X, Y: cores do Xbox e do PlayStation */
    private static final int[] XBC = { Color.rgb(53, 196, 106), Color.rgb(239, 70, 80), Color.rgb(63, 140, 255), Color.rgb(255, 208, 33) };
    private static final int[] PSC = { Color.rgb(91, 155, 255), Color.rgb(255, 90, 95), Color.rgb(240, 138, 208), Color.rgb(53, 208, 160) };
    static int faceIndex(int mask) { return mask == B_A ? 0 : mask == B_B ? 1 : mask == B_X ? 2 : 3; }
    static int faceColor(int mask, boolean ps) { return (ps ? PSC : XBC)[faceIndex(mask)]; }

    private static final class Btn {
        final String id, name; final int kind, mask;
        final float dx, dy;      /* centro padrão, em u (dx < 0 = distância da borda direita) */
        final float w, h;        /* metade da largura e da altura, em u */
        float bx, by;            /* centro com "Tamanho de todos" em 100%, em px */
        float cx, cy;            /* centro atual, em px */
        float size = 1;          /* tamanho deste botão */
        boolean down;
        Btn(String id, String name, int kind, int mask, float dx, float dy, float w, float h) {
            this.id = id; this.name = name; this.kind = kind; this.mask = mask;
            this.dx = dx; this.dy = dy; this.w = w; this.h = h;
        }
    }
    private static float R(float x) { return x - 1356; }   /* x do desenho de 1356 u, contado da direita */

    /* os do topo e o analógico são os mesmos nas três telas de corrida */
    private final Btn stick = new Btn("analogico", "analógico", STICK, 0, 210, 390, 82, 82);
    private final Btn pause = new Btn("pausa", "pausa", PAUSE, B_START, R(1138), 70, 25, 25);
    private final Btn swap = new Btn("troca", "troca automática ou fixa", SWAP, 0, R(1204), 70, 25, 25);
    private final Btn auto = new Btn("auto", "AUTO (toque alterna)", AUTO, 0, R(1290), 70, 46, 25);
    private static Btn[] diamond(String pre) {
        return new Btn[] {
            new Btn(pre + "a", "A (Fácil)", FACE, B_A, R(1190), 460, 44, 44),
            new Btn(pre + "b", "B (Média)", FACE, B_B, R(1278), 372, 44, 44),
            new Btn(pre + "y", "Y (Difícil)", FACE, B_Y, R(1190), 284, 44, 44),
            new Btn(pre + "especial", "manobra especial", STAR, B_LB | B_RB, R(1102), 372, 44, 44),
        };
    }
    private final Btn[] dAr = diamond("ar_"), dFixo = diamond("fixo_");
    private final Btn railC = new Btn("chao_trilho", "acelerador de um dedo", RAIL, 0, R(1220), 330, 62, 180);
    private final Btn nitC = new Btn("chao_nitro", "nitro", NITRO, B_X, R(1255), 290, 48, 48);
    private final Btn brkC = new Btn("chao_freio", "freio", BRAKE, 0, R(1215), 440, 75, 48);
    private final Btn railF = new Btn("fixo_trilho", "acelerador de um dedo", RAIL, 0, R(975), 330, 62, 180);
    private final Btn nitF = new Btn("fixo_nitro", "nitro", NITRO, B_X, R(975), 330, 42, 42);
    private final Btn brkF = new Btn("fixo_freio", "freio", BRAKE, 0, R(975), 440, 65, 44);
    private final Btn dpad = new Btn("direcional", "direcional", DPAD, 0, 150, 370, 84, 84);
    private final Btn[] mFace = {
        new Btn("menu_a", "A", FACE, B_A, R(1215), 307, 36, 36),
        new Btn("menu_b", "B", FACE, B_B, R(1287), 235, 36, 36),
        new Btn("menu_x", "X", FACE, B_X, R(1143), 235, 36, 36),
        new Btn("menu_y", "Y", FACE, B_Y, R(1215), 163, 36, 36) };
    private final Btn kb = new Btn("teclado", "teclado", KB, 0, R(1050), 160, 30, 30);

    private final Btn[][] screens = {
        { stick, railC, nitC, brkC, pause, swap, auto },
        { stick, dAr[0], dAr[1], dAr[2], dAr[3], pause, swap, auto },
        { stick, railF, nitF, brkF, dFixo[0], dFixo[1], dFixo[2], dFixo[3], pause, swap, auto },
        { dpad, mFace[0], mFace[1], mFace[2], mFace[3], kb } };
    private final List<Btn> all = new ArrayList<>();
    /* conjuntos que mudam de tamanho juntos */
    private final Btn[][] groups = { { pause, swap, auto }, dAr, dFixo, { nitC, brkC }, { nitF, brkF }, mFace, { stick }, { railC }, { railF }, { dpad }, { kb } };

    interface Host {
        void onEditDone();
        void onKeyboard();
        void onFixedChanged(boolean fixed);
    }

    private final SharedPreferences prefs;
    private Host host;
    private int cur = MENUS;
    private int preview = -1;        /* menu lateral aberto: tela mostrada de exemplo */
    private boolean frozen;          /* menu lateral aberto: nada vai para o jogo */
    private boolean editing;
    private boolean autoOn, fixed, haptic, ps, special, textActive;
    private float alpha, sizeAll;
    private int lastW, lastH;
    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path path = new Path();
    private final RectF rf = new RectF();
    private final Handler ui = new Handler(Looper.getMainLooper());

    public TouchControls(Context c, SharedPreferences prefs) {
        super(c);
        this.prefs = prefs;
        for (Btn[] s : screens) for (Btn b : s) if (!all.contains(b)) all.add(b);
        /* 0.47: sistema novo; as posições e os tamanhos antigos não servem mais */
        if (prefs.getInt("tc_ver", 0) < 47) {
            SharedPreferences.Editor ed = prefs.edit();
            for (String k : new ArrayList<>(prefs.getAll().keySet()))
                if (k.startsWith("tc_race_") || k.startsWith("tc_menu_") || k.equals("tc_pos_k") || k.equals("tc_size") || k.equals("tc_layout") || k.equals("tc_alpha")) ed.remove(k);
            ed.putInt("tc_ver", 47).apply();
        }
        alpha = prefs.getFloat("tc_alpha", 0.75f);
        sizeAll = prefs.getFloat("tc2_todos", 1f);
        haptic = prefs.getBoolean("tc_haptic", true);
        autoOn = prefs.getBoolean("tc_auto", false);
        fixed = prefs.getBoolean("tc_fixed", false);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        p.setTextAlign(Paint.Align.CENTER);
        ui.postDelayed(poll, 300);
    }

    void setHost(Host h) { host = h; }
    boolean isEditing() { return editing; }
    void setHaptic(boolean on) { haptic = on; }
    void setStyle(String s) { boolean n = "ps".equals(s); if (n != ps) { ps = n; invalidate(); } }
    void setFixed(boolean on) { if (on != fixed) { fixed = on; update(); invalidate(); } }
    /* menu lateral aberto: solta tudo e não manda mais nada */
    void setFrozen(boolean on) { frozen = on; preview = -1; releaseAll(); }
    /* exemplo ao lado do menu enquanto as opções dos botões mudam */
    void showPreview(String opt) {
        if (opt.equals("tc_fixed")) preview = fixed ? FIXO : AR;
        else preview = cur == MENUS ? MENUS : fixed ? FIXO : AR;   /* estilo: uma tela que tenha as letras */
        invalidate();
    }
    void setTextActive(boolean on) {
        if (on == textActive) return;
        textActive = on;
        if (!on) kb.down = false;
        invalidate();
    }

    /* ---------- qual tela mostrar ---------- */
    private static final int AIR_MIN = 300;      /* saltos mais curtos que isto não trocam os botões */
    private static final int NO_AIR_INFO = 8000; /* corrida sem sinal de chão/ar por este tempo: tudo fixo */
    private long noAirSince;
    private void update() {
        int n = MENUS; boolean sp = false;
        try {
            if (nativeRaceState() == 1) {
                long now = SystemClock.uptimeMillis();
                int air = nativeAirMs();
                if (air >= 0) noAirSince = 0; else if (noAirSince == 0) noAirSince = now;
                if (fixed || noAirSince != 0 && now - noAirSince > NO_AIR_INFO) n = FIXO;
                else if (air >= AIR_MIN) n = AR;
                else n = air > 0 && cur == AR ? AR : CHAO;
                sp = nativeSpecialReady() != 0;
            } else noAirSince = 0;
        } catch (Throwable t) { }
        boolean ch = false;
        if (sp != special) { special = sp; ch = true; }
        if (n != cur) {
            /* corrida <-> menus solta tudo; chão <-> ar não: quem está com o dedo
               num botão continua com ele até levantar o dedo */
            if (n == MENUS || cur == MENUS) dropAll();
            cur = n; ch = true;
        }
        if (ch) invalidate();
        send();
    }
    private final Runnable poll = new Runnable() {
        @Override public void run() {
            if (!editing && !frozen && getVisibility() == VISIBLE) update();
            ui.postDelayed(this, 50);
        }
    };

    private int shownScreen() { return editing ? tab : preview >= 0 ? preview : cur; }
    private boolean shown(Btn b, int scr) {
        switch (b.kind) {
            case RAIL: return !autoOn;
            case NITRO: case BRAKE: return autoOn;
            case KB: return textActive || editing;
            default: return true;
        }
    }
    /* na tela agora: os da tela atual e os que um dedo ainda segura */
    private boolean has(int scr, Btn b) { for (Btn q : screens[scr]) if (q == b) return true; return false; }

    /* ---------- posições ---------- */
    private float u() { return getHeight() / 610f; }
    private float hw(Btn b) { return b.w * b.size * sizeAll * u(); }
    private float hh(Btn b) { return b.h * b.size * sizeAll * u(); }
    private String key(Btn b, String k) { return "tc2_" + b.id + "_" + k; }

    private void placeDefault(Btn b) {
        b.bx = b.dx < 0 ? getWidth() + b.dx * u() : b.dx * u();
        b.by = b.dy * u();
    }
    private void place() {
        int W = getWidth(), H = getHeight();
        if (W == 0 || H == 0) return;
        for (Btn b : all) {
            float fx = prefs.getFloat(key(b, "x"), -1), fy = prefs.getFloat(key(b, "y"), -1);
            b.size = prefs.getFloat(key(b, "s"), 1f);
            if (fx >= 0 && fy >= 0) { b.bx = fx * W; b.by = fy * H; }
            else placeDefault(b);
        }
        arrange();
        lastW = W; lastH = H;
    }
    /* "Tamanho de todos": cada conjunto cresce em volta do próprio centro e, se
       passar da borda da tela, volta para dentro inteiro, sem juntar os botões */
    private void arrange() {
        for (Btn[] g : groups) {
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            for (Btn b : g) { x0 = Math.min(x0, b.bx); x1 = Math.max(x1, b.bx); y0 = Math.min(y0, b.by); y1 = Math.max(y1, b.by); }
            float gx = (x0 + x1) / 2, gy = (y0 + y1) / 2, l = 1e9f, r = -1e9f, t = 1e9f, d = -1e9f;
            for (Btn b : g) {
                b.cx = gx + (b.bx - gx) * sizeAll; b.cy = gy + (b.by - gy) * sizeAll;
                l = Math.min(l, b.cx - hw(b)); r = Math.max(r, b.cx + hw(b)); t = Math.min(t, b.cy - hh(b)); d = Math.max(d, b.cy + hh(b));
            }
            float sx = l < 0 ? -l : r > getWidth() ? Math.max(getWidth() - r, -l) : 0, sy = t < 0 ? -t : d > getHeight() ? Math.max(getHeight() - d, -t) : 0;
            for (Btn b : g) { b.cx += sx; b.cy += sy; clamp(b); }
        }
        invalidate();
    }
    /* depois de arrastar um botão: guarda onde o conjunto ficaria em 100% */
    private void keep(Btn moved) {
        for (Btn[] g : groups) {
            boolean in = false;
            float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
            for (Btn b : g) { in |= b == moved; x0 = Math.min(x0, b.cx); x1 = Math.max(x1, b.cx); y0 = Math.min(y0, b.cy); y1 = Math.max(y1, b.cy); }
            if (!in) continue;
            float gx = (x0 + x1) / 2, gy = (y0 + y1) / 2;
            for (Btn b : g) { b.bx = gx + (b.cx - gx) / sizeAll; b.by = gy + (b.cy - gy) / sizeAll; }
        }
    }
    private void clamp(Btn b) {
        b.cx = Math.max(hw(b), Math.min(getWidth() - hw(b), b.cx));
        b.cy = Math.max(hh(b), Math.min(getHeight() - hh(b), b.cy));
    }

    @Override protected void onSizeChanged(int w, int h, int ow, int oh) { place(); }

    /* ---------- desenho ---------- */
    private static int al(int color, float a) { return Color.argb(Math.round(255 * Math.max(0, Math.min(1, a))), Color.red(color), Color.green(color), Color.blue(color)); }

    @Override protected void onDraw(Canvas c) {
        if (getWidth() != lastW || getHeight() != lastH) place();
        int scr = shownScreen();
        if (editing) {
            for (Btn b : screens[scr]) if (b != chosen && shown(b, scr)) draw(c, b, scr);
            drawEditor(c);
            if (chosen != null && shown(chosen, scr)) {
                draw(c, chosen, scr);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(4 * u()); p.setColor(AMBER);
                p.setPathEffect(new DashPathEffect(new float[] { 8 * u(), 6 * u() }, 0));
                float m = 9 * u();
                if (hw(chosen) == hh(chosen) && chosen.kind != DPAD) c.drawCircle(chosen.cx, chosen.cy, hw(chosen) + m, p);
                else { rf.set(chosen.cx - hw(chosen) - m, chosen.cy - hh(chosen) - m, chosen.cx + hw(chosen) + m, chosen.cy + hh(chosen) + m); c.drawRoundRect(rf, 24 * u(), 24 * u(), p); }
                p.setPathEffect(null);
            }
            return;
        }
        for (Btn b : screens[scr]) if (shown(b, scr)) draw(c, b, scr);
        /* seguros desde antes da troca chão/ar: ficam visíveis até soltar */
        for (Btn b : all) if (b.down && !has(scr, b)) draw(c, b, scr);
    }

    /* círculo escuro com contorno, base de quase todos */
    private void disc(Canvas c, float x, float y, float r, int fill, float fa, int st, float sa, float sw) {
        p.setStyle(Paint.Style.FILL); p.setColor(al(fill, fa)); c.drawCircle(x, y, r, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(sw * u()); p.setColor(al(st, sa)); c.drawCircle(x, y, r, p);
        p.setStyle(Paint.Style.FILL);
    }
    /* a opacidade escolhida vale 1,0 no padrão (75%) e cresce ou some a partir daí */
    private float op(float base) { return Math.min(1, base * alpha / 0.75f); }

    private void draw(Canvas c, Btn b, int scr) {
        float r = hw(b), x = b.cx, y = b.cy;
        switch (b.kind) {
            case STICK: drawStick(c, b); break;
            case DPAD: drawDpad(c, b); break;
            case FACE: drawFace(c, b, scr); break;
            case STAR: drawStar(c, x, y, r * (b.down ? 0.93f : 1), trick != null && trick != b ? 0.35f : 1); break;
            case NITRO:
                disc(c, x, y, r, b.down ? XBC[2] : DARK, op(b.down ? 0.45f : 0.62f), XBC[2], op(0.95f), 3);
                flame(c, x, y, r / 30, b.down ? Color.WHITE : XBC[2]);
                break;
            case BRAKE: pedal(c, x, y, 2 * hw(b), 2 * hh(b), 7, XBC[1], b.down); break;
            case RAIL: drawRail(c, b); break;
            case PAUSE: {
                disc(c, x, y, r, DARK, op(b.down ? 0.9f : 0.62f), Color.WHITE, op(0.75f), 2);
                p.setColor(al(Color.WHITE, op(1)));
                float k = r / 25;
                rf.set(x - 9 * k, y - 11 * k, x - 3 * k, y + 11 * k); c.drawRoundRect(rf, 2 * k, 2 * k, p);
                rf.set(x + 3 * k, y - 11 * k, x + 9 * k, y + 11 * k); c.drawRoundRect(rf, 2 * k, 2 * k, p);
                break; }
            case SWAP: {
                boolean f = fixed;
                disc(c, x, y, r, f ? SWAP_ON : DARK, op(f ? 0.9f : 0.62f), Color.WHITE, op(0.75f), 2);
                float k = r / 25;
                for (int i = 0; i < 2; i++) {
                    c.save(); c.rotate(180 * i, x, y);
                    p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(4 * k); p.setStrokeCap(Paint.Cap.ROUND); p.setColor(al(Color.WHITE, op(1)));
                    rf.set(x - 12.4f * k, y - 12.4f * k, x + 12.4f * k, y + 12.4f * k);
                    c.drawArc(rf, 194, 122, false, p);
                    p.setStrokeCap(Paint.Cap.BUTT); p.setStyle(Paint.Style.FILL);
                    path.reset(); path.moveTo(x + 15 * k, y - 14 * k); path.lineTo(x + 15 * k, y - k); path.lineTo(x + 2 * k, y - k); path.close();
                    c.drawPath(path, p);
                    c.restore();
                }
                break; }
            case AUTO: {
                rf.set(x - hw(b), y - hh(b), x + hw(b), y + hh(b));
                p.setStyle(Paint.Style.FILL); p.setColor(al(autoOn ? GREEN : DARK, op(autoOn ? 0.88f : 0.62f)));
                c.drawRoundRect(rf, hh(b), hh(b), p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * u()); p.setColor(al(Color.WHITE, op(0.8f)));
                c.drawRoundRect(rf, hh(b), hh(b), p);
                p.setStyle(Paint.Style.FILL); p.setColor(al(Color.WHITE, op(1)));
                center(c, "AUTO", x, y, hh(b) * 0.8f);
                break; }
            case KB: {
                disc(c, x, y, r, DARK, op(0.62f), Color.WHITE, op(0.75f), 2);
                float kw = r * 1.1f, kh = r * 0.7f, ks = kw / 7;
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * u()); p.setColor(al(Color.WHITE, op(1)));
                rf.set(x - kw / 2, y - kh / 2, x + kw / 2, y + kh / 2); c.drawRoundRect(rf, kh * .15f, kh * .15f, p);
                p.setStyle(Paint.Style.FILL);
                for (int i = 0; i < 2; i++) for (int j = 0; j < 5; j++) {
                    float kx = x - kw / 2 + ks * (j + 1), ky = y - kh * .25f + i * kh * .25f;
                    c.drawRect(kx - ks * .3f, ky - ks * .25f, kx + ks * .3f, ky + ks * .25f, p);
                }
                c.drawRect(x - kw * .25f, y + kh * .22f - ks * .25f, x + kw * .25f, y + kh * .22f + ks * .25f, p);
                break; }
        }
    }

    private void center(Canvas c, String t, float x, float y, float size) {
        p.setTextAlign(Paint.Align.CENTER); p.setTextSize(size);
        Paint.FontMetrics fm = p.getFontMetrics();
        /* centraliza pela altura das maiúsculas, não pela da linha */
        Rect b = new Rect(); p.getTextBounds(t, 0, t.length(), b);
        c.drawText(t, x, y - b.exactCenterY(), p);
    }

    /* letra do Xbox ou símbolo do PlayStation; o menu lateral usa o mesmo desenho */
    static void glyph(Canvas c, Paint p, Path path, int mask, boolean ps, float x, float y, float r, int color, float a) {
        p.setColor(al(color, a));
        if (!ps) {
            String t = mask == B_A ? "A" : mask == B_B ? "B" : mask == B_X ? "X" : "Y";
            p.setStyle(Paint.Style.FILL); p.setTextAlign(Paint.Align.CENTER); p.setTextSize(r * 1.08f);
            Rect b = new Rect(); p.getTextBounds(t, 0, 1, b);
            c.drawText(t, x, y - b.exactCenterY(), p);
            return;
        }
        float q = r * 0.42f;
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(r * 0.15f); p.setStrokeCap(Paint.Cap.ROUND); p.setStrokeJoin(Paint.Join.ROUND);
        if (mask == B_A) { c.drawLine(x - q, y - q, x + q, y + q, p); c.drawLine(x + q, y - q, x - q, y + q, p); }
        else if (mask == B_B) c.drawCircle(x, y, q * 1.12f, p);
        else if (mask == B_X) c.drawRect(x - q, y - q, x + q, y + q, p);
        else { path.reset(); path.moveTo(x, y - q * 1.25f); path.lineTo(x + q * 1.25f, y + q * .9f); path.lineTo(x - q * 1.25f, y + q * .9f); path.close(); c.drawPath(path, p); }
        p.setStrokeCap(Paint.Cap.BUTT); p.setStrokeJoin(Paint.Join.MITER); p.setStyle(Paint.Style.FILL);
    }

    private void drawFace(Canvas c, Btn b, int scr) {
        float r = hw(b), k = 1;
        int col = faceColor(b.mask, ps);
        if (trick != null && trick != b) k = 0.35f;
        else if (b.mask == B_X && !b.down && !editing) k = 0.4f;     /* nos menus o X quase nunca faz algo */
        if (trick == b) {   /* anel da variação: fora dele = +LB */
            float R = ringR(b);
            p.setStyle(Paint.Style.FILL); p.setColor(al(col, op(variation ? 0.28f : 0.12f))); c.drawCircle(b.cx, b.cy, R, p);
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth((variation ? 5 : 3) * u()); p.setColor(al(col, op(1)));
            p.setPathEffect(variation ? null : new DashPathEffect(new float[] { 8 * u(), 7 * u() }, 0));
            c.drawCircle(b.cx, b.cy, R, p);
            p.setPathEffect(null); p.setStyle(Paint.Style.FILL);
        }
        disc(c, b.cx, b.cy, r, b.down ? col : DARK, op((b.down ? 0.45f : 0.62f) * k), col, op(0.95f * k), b.down ? 6 : 3);
        glyph(c, p, path, b.mask, ps, b.cx, b.cy, r, b.down ? Color.WHITE : col, op(k));
    }

    private void drawStar(Canvas c, float x, float y, float r, float k) {
        boolean g = special && !editing;
        if (!g && !editing) k = Math.min(k, 0.55f);
        if (g) {
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(9 * u()); p.setColor(al(GOLD, op(0.35f * k)));
            c.drawCircle(x, y, r + 9 * u(), p);
        }
        disc(c, x, y, r, DARK, op(0.62f * k), GOLD, op(0.95f * k), 3);
        path.reset();
        for (int i = 0; i < 10; i++) {
            double a = -Math.PI / 2 + i * Math.PI / 5; float q = (i % 2 == 1 ? .45f : 1) * r * .62f;
            float sx = x + q * (float) Math.cos(a), sy = y + q * (float) Math.sin(a);
            if (i == 0) path.moveTo(sx, sy); else path.lineTo(sx, sy);
        }
        path.close();
        p.setColor(al(g ? GOLD : Color.WHITE, op(k))); c.drawPath(path, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * u()); p.setStrokeJoin(Paint.Join.ROUND); p.setColor(al(GOLD, op(k))); c.drawPath(path, p);
        p.setStrokeJoin(Paint.Join.MITER); p.setStyle(Paint.Style.FILL);
    }

    private void flame(Canvas c, float x, float y, float s, int col) {
        y += 2 * s;
        path.reset();
        path.moveTo(x, y - 22 * s);
        path.cubicTo(x + 3 * s, y - 12 * s, x + 14 * s, y - 7 * s, x + 14 * s, y + 6 * s);
        path.arcTo(new RectF(x - 14 * s, y - 8 * s, x + 14 * s, y + 20 * s), 0, 180, false);
        path.cubicTo(x - 14 * s, y - s, x - 9 * s, y - 5 * s, x - 7 * s, y - 11 * s);
        path.cubicTo(x - 4 * s, y - 8 * s, x - 3 * s, y - 6 * s, x - 2 * s, y - 4 * s);
        path.cubicTo(x + s, y - 9 * s, x + s, y - 15 * s, x, y - 22 * s);
        path.close();
        p.setStyle(Paint.Style.FILL); p.setColor(al(col, op(1))); c.drawPath(path, p);
    }

    private void pedal(Canvas c, float x, float y, float w, float h, int n, int st, boolean on) {
        float s = u();
        rf.set(x - w / 2, y - h / 2, x + w / 2, y + h / 2);
        p.setStyle(Paint.Style.FILL); p.setColor(al(on ? st : DARK, op(on ? 0.45f : 0.62f))); c.drawRoundRect(rf, 15 * s, 15 * s, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(3 * s); p.setColor(al(st, op(0.85f))); c.drawRoundRect(rf, 15 * s, 15 * s, p);
        p.setStyle(Paint.Style.FILL); p.setColor(al(Color.WHITE, op(0.8f)));
        float g = (w - w * 0.2f) / n;
        for (int i = 0; i < n; i++) {
            float l = x - w * 0.4f + g * i + g * .28f;
            rf.set(l, y - h / 2 + h * .15f, l + g * .44f, y + h / 2 - h * .15f);
            c.drawRoundRect(rf, g * .2f, g * .2f, p);
        }
    }

    /* trilho: nitro em cima, acelerador no meio, freio embaixo */
    private static final float RAIL_NITRO = -80, RAIL_BRAKE = 84;   /* limites das zonas, em u a partir do centro */
    private void drawRail(Canvas c, Btn b) {
        float k = b.size * sizeAll * u(), s = u();
        rf.set(b.cx - hw(b), b.cy - hh(b), b.cx + hw(b), b.cy + hh(b));
        p.setStyle(Paint.Style.FILL); p.setColor(al(DARK, op(0.4f))); c.drawRoundRect(rf, 34 * k, 34 * k, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * s); p.setColor(al(Color.WHITE, op(0.4f))); c.drawRoundRect(rf, 34 * k, 34 * k, p);
        boolean n = b.down && railZone == 1, g = b.down && railZone != 2, f = b.down && railZone == 2;
        disc(c, b.cx, b.cy - 130 * k, 40 * k, n ? XBC[2] : DARK, op(n ? 0.45f : 0.62f), XBC[2], op(0.95f), 3);
        flame(c, b.cx, b.cy - 130 * k, 40 * k / 30, n ? Color.WHITE : XBC[2]);
        pedal(c, b.cx, b.cy, 96 * k, 140 * k, 5, XBC[0], g);
        pedal(c, b.cx, b.cy + 126 * k, 96 * k, 74 * k, 6, XBC[1], f);
    }

    private void drawStick(Canvas c, Btn b) {
        float R = hw(b), x = b.cx, y = b.cy, k = R / 82;
        boolean on = stickPtr >= 0;
        if (on) { x = stickCx; y = stickCy; }
        disc(c, x, y, R, DARK, op(0.34f), Color.WHITE, op(on ? 0.75f : 0.5f), 2.5f);
        p.setColor(al(Color.WHITE, op(on ? 0.8f : 0.5f)));
        arrows(c, x, y, 72 * k, 60 * k, 8 * k);
        disc(c, x + stickX * 45 * k, y + stickY * 45 * k, 37 * k, Color.rgb(216, 221, 227), op(on ? 0.7f : 0.45f), Color.WHITE, op(0.75f), 2.5f);
    }
    private void arrows(Canvas c, float x, float y, float tip, float base, float half) {
        for (int i = 0; i < 4; i++) {
            c.save(); c.rotate(90 * i, x, y);
            path.reset(); path.moveTo(x, y - tip); path.lineTo(x + half, y - base); path.lineTo(x - half, y - base); path.close();
            c.drawPath(path, p);
            c.restore();
        }
    }
    private void drawDpad(Canvas c, Btn b) {
        float k = hw(b) / 84, x = b.cx, y = b.cy, a = 30 * k, l = 84 * k;
        path.reset();
        path.moveTo(x - a, y - l); path.lineTo(x + a, y - l); path.lineTo(x + a, y - a); path.lineTo(x + l, y - a); path.lineTo(x + l, y + a); path.lineTo(x + a, y + a);
        path.lineTo(x + a, y + l); path.lineTo(x - a, y + l); path.lineTo(x - a, y + a); path.lineTo(x - l, y + a); path.lineTo(x - l, y - a); path.lineTo(x - a, y - a); path.close();
        p.setStyle(Paint.Style.FILL); p.setColor(al(DARK, op(0.62f))); c.drawPath(path, p);
        if (stickX != 0 || stickY != 0) {   /* braço apertado aceso */
            p.setColor(al(CREAM, op(0.4f)));
            float ox = x + stickX * (a + l) / 2, oy = y + stickY * (a + l) / 2, h1 = (l - a) / 2;
            if (stickX != 0) c.drawRect(ox - h1, y - a, ox + h1, y + a, p); else c.drawRect(x - a, oy - h1, x + a, oy + h1, p);
        }
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(3 * u()); p.setStrokeJoin(Paint.Join.ROUND); p.setColor(al(Color.WHITE, op(0.8f))); c.drawPath(path, p);
        p.setStrokeJoin(Paint.Join.MITER); p.setStyle(Paint.Style.FILL); p.setColor(al(Color.WHITE, op(1)));
        arrows(c, x, y, 70 * k, 53 * k, 12 * k);
    }

    /* ---------- toque durante o jogo ---------- */
    private final Btn[] owner = new Btn[10];     /* o botão que cada dedo segura, até levantar */
    private int stickPtr = -1; private float stickCx, stickCy, stickX, stickY;
    private int camPtr = -1; private float camX0, camY0, camX, camY;
    private Btn trick; private boolean variation;   /* manobra segurada e o dedo fora do anel */
    private int railZone;                           /* 0 acelerador, 1 nitro + acelerador, 2 freio */
    private float ringR(Btn b) { return hw(b) * 2.09f; }

    private boolean hit(Btn b, float x, float y) {
        float m = 6 * u(), dx = Math.abs(x - b.cx), dy = Math.abs(y - b.cy);
        if (b.kind == RAIL || b.kind == BRAKE || b.kind == AUTO || b.kind == DPAD || b.kind == STICK && editing) return dx <= hw(b) + m && dy <= hh(b) + m;
        return dx * dx + dy * dy <= (hw(b) + m) * (hw(b) + m);
    }
    private Btn find(int scr, float x, float y) {
        Btn best = null; float bd = 1e9f;
        for (Btn b : screens[scr]) {
            if (b.kind == STICK && !editing || !shown(b, scr) || !hit(b, x, y)) continue;
            float d = (float) Math.hypot(x - b.cx, y - b.cy);
            if (d < bd) { bd = d; best = b; }
        }
        return best;
    }
    private void buzz() { if (haptic) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY, HapticFeedbackConstants.FLAG_IGNORE_GLOBAL_SETTING); }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (editing) return editTouch(e);
        if (frozen) return true;
        int act = e.getActionMasked(), idx = e.getActionIndex();
        switch (act) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int id = e.getPointerId(idx);
                if (id >= owner.length) break;
                float x = e.getX(idx), y = e.getY(idx);
                Btn b = find(cur, x, y);
                if (b != null) { owner[id] = b; press(b, x, y); }
                else if (cur != MENUS && stickPtr < 0 && x < getWidth() * 0.44f && y > getHeight() * 0.19f) {
                    /* o analógico nasce onde o polegar encostou */
                    stickPtr = id; stickX = stickY = 0;
                    float R = hw(stick);
                    stickCx = Math.max(R * 0.6f, x); stickCy = Math.min(getHeight() - R * 0.6f, y);
                    moveStick(x, y);
                    buzz();
                } else if (x > getWidth() / 2f && camPtr < 0) { camPtr = id; camX0 = x; camY0 = y; camX = camY = 0; }
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int id = e.getPointerId(i);
                    float x = e.getX(i), y = e.getY(i);
                    if (id == stickPtr) { moveStick(x, y); continue; }
                    if (id == camPtr) {   /* arrastar 105 u = analógico direito no fim */
                        float r = 105 * u();
                        camX = Math.max(-1, Math.min(1, (x - camX0) / r));
                        camY = Math.max(-1, Math.min(1, (y - camY0) / r));
                        continue;
                    }
                    if (id < owner.length && owner[id] != null) drag(owner[id], x, y);
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int id = e.getPointerId(idx);
                if (id == camPtr) { camPtr = -1; camX = camY = 0; }
                if (id == stickPtr) { stickPtr = -1; stickX = stickY = 0; }
                if (id < owner.length && owner[id] != null) { Btn b = owner[id]; owner[id] = null; release(b); }
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                dropAll();
                break;
        }
        send();
        if (visualChanged()) invalidate();   /* redesenhar custa GPU: só quando algo muda */
        return true;
    }

    private void press(Btn b, float x, float y) {
        buzz();
        b.down = true;
        switch (b.kind) {
            case FACE: if (cur != MENUS) { trick = b; variation = false; } break;
            case RAIL: railZone = -1; drag(b, x, y); break;
            case DPAD: drag(b, x, y); break;
            case AUTO:
                autoOn = !autoOn;
                prefs.edit().putBoolean("tc_auto", autoOn).apply();
                MainActivity.jlog("toque: AUTO " + (autoOn ? "ligado" : "desligado"));
                lastVis = -1;
                break;
            case SWAP:
                fixed = !fixed;
                prefs.edit().putBoolean("tc_fixed", fixed).apply();
                MainActivity.jlog("toque: botões " + (fixed ? "fixos" : "automáticos"));
                if (host != null) host.onFixedChanged(fixed);
                lastVis = -1;
                update();
                break;
            case KB: if (host != null) post(() -> host.onKeyboard()); break;
            default: break;
        }
        latch(b);
    }
    private void drag(Btn b, float x, float y) {
        if (b == trick) {
            boolean v = Math.hypot(x - b.cx, y - b.cy) > ringR(b);
            if (v != variation) { variation = v; buzz(); }
        } else if (b.kind == RAIL) {
            float k = b.size * sizeAll * u(), d = (y - b.cy) / k;
            /* folga de 6 u para não ficar trocando na divisa */
            int z = d < RAIL_NITRO + (railZone == 1 ? 6 : 0) ? 1 : d > RAIL_BRAKE - (railZone == 2 ? 6 : 0) ? 2 : 0;
            if (z != railZone) { if (railZone >= 0) buzz(); railZone = z; }
        } else if (b.kind == DPAD) {
            float dx = x - b.cx, dy = y - b.cy;
            float nx = 0, ny = 0;
            if (Math.hypot(dx, dy) > hw(b) * 0.2f) { if (Math.abs(dx) > Math.abs(dy)) nx = Math.signum(dx); else ny = Math.signum(dy); }
            if ((nx != stickX || ny != stickY) && (nx != 0 || ny != 0) && (stickX != 0 || stickY != 0)) buzz();
            stickX = nx; stickY = ny;
        }
    }
    private void release(Btn b) {
        for (Btn o : owner) if (o == b) return;   /* outro dedo ainda no mesmo botão */
        b.down = false;
        if (b == trick) {
            trick = null; variation = false;
            for (Btn o : owner) if (o != null && o.kind == FACE && cur != MENUS) trick = o;
        }
        if (b.kind == DPAD) stickX = stickY = 0;
    }

    private void moveStick(float x, float y) {
        float R = hw(stick);
        float dx = (x - stickCx) / R, dy = (y - stickCy) / R, m = (float) Math.hypot(dx, dy);
        if (m > 1) { dx /= m; dy /= m; m = 1; }
        if (m < 0.12f) dx = dy = 0;   /* zona morta pequena no centro */
        stickX = dx; stickY = dy;
    }

    /* toque rápido: o botão fica apertado pelo menos 90 ms, senão com o jogo a
       20 FPS um toque curto cabia entre dois quadros e se perdia */
    private int latchMask; private long latchEnd;
    private void latch(Btn b) {
        if (b.mask == 0) return;
        latchMask = b.mask; latchEnd = SystemClock.uptimeMillis() + 90;
        ui.postDelayed(this::send, 95);
    }

    private int lastVis = -1;
    private boolean visualChanged() {
        int h = 17;
        for (Btn b : all) h = h * 31 + (b.down ? 1 : 0);
        h = h * 31 + Math.round(stickX * 40); h = h * 101 + Math.round(stickY * 40);
        h = h * 31 + railZone; h = h * 31 + (variation ? 1 : 0); h = h * 31 + stickPtr;
        if (h == lastVis) return false;
        lastVis = h;
        return true;
    }

    private void dropAll() {
        for (int i = 0; i < owner.length; i++) owner[i] = null;
        stickPtr = -1; stickX = stickY = 0; camPtr = -1; camX = camY = 0;
        trick = null; variation = false; latchMask = 0; lastVis = -1;
        for (Btn b : all) b.down = false;
    }
    void releaseAll() { dropAll(); idle = true; send(); idle = false; invalidate(); }
    private boolean idle;

    private int lastMask, lastLx, lastLy, lastLt, lastRt, lastRx, lastRy;
    private void send() {
        int mask = 0, lt = 0, rt = 0, lx = 0, ly = 0, rx = 0, ry = 0;
        /* menu aberto, edição ou botões escondidos (controle em uso): tudo solto */
        if (!idle && !frozen && !editing && getVisibility() == VISIBLE) {
            for (Btn b : all) {
                if (!b.down) continue;
                mask |= b.mask;
                if (b.kind == BRAKE) lt = 255;
                if (b.kind == RAIL) { if (railZone == 2) lt = 255; else rt = 255; if (railZone == 1) mask |= B_X; }
            }
            if (latchMask != 0 && SystemClock.uptimeMillis() < latchEnd) mask |= latchMask;
            if (trick != null && variation) mask |= B_LB;
            if (autoOn && cur != MENUS && lt == 0) rt = 255;
            lx = Math.round(stickX * 32767); ly = Math.round(stickY * 32767);
            rx = Math.round(camX * 32767); ry = Math.round(camY * 32767);
        }
        if (mask == lastMask && lx == lastLx && ly == lastLy && lt == lastLt && rt == lastRt && rx == lastRx && ry == lastRy) return;
        lastMask = mask; lastLx = lx; lastLy = ly; lastLt = lt; lastRt = rt; lastRx = rx; lastRy = ry;
        try { nativeTouch(mask, lx, ly, lt, rt, rx, ry); } catch (Throwable t) { }
    }

    /* ---------- edição ----------
       Painel de terra no centro (500 x 380 u), bordas livres para arrastar os
       botões. Abas Chão, Ar, Fixo e Menus. */
    private int tab;
    private Btn chosen, dragB; private float dragOx, dragOy, downX, downY; private boolean dragMoved;
    private int slider = -1;
    private Bitmap dirt, strip;
    private static final float S_MIN = 0.5f, S_MAX = 1.5f, A_MIN = 0.1f;

    void startEdit() {
        releaseAll();
        tab = cur;
        frozen = false; preview = -1;
        editing = true;
        chosen = null; dragB = null; slider = -1;
        if (dirt == null) { dirt = bmp("painel_terra"); strip = bmp("menu_strip"); }
        invalidate();
    }
    private Bitmap bmp(String n) {
        int id = getResources().getIdentifier(n, "drawable", getContext().getPackageName());
        if (id == 0) return null;
        BitmapFactory.Options o = new BitmapFactory.Options(); o.inScaled = false;
        return BitmapFactory.decodeResource(getResources(), id, o);
    }

    private void finishEdit() {
        SharedPreferences.Editor ed = prefs.edit();
        int W = getWidth(), H = getHeight();
        if (W > 0 && H > 0) for (Btn b : all)
            ed.putFloat(key(b, "x"), b.bx / W).putFloat(key(b, "y"), b.by / H).putFloat(key(b, "s"), b.size);
        ed.putFloat("tc_alpha", alpha).putFloat("tc2_todos", sizeAll).apply();
        editing = false; chosen = null; dragB = null;
        MainActivity.jlog("toque: posições salvas");
        dropAll();
        invalidate();
        if (host != null) host.onEditDone();
    }
    /* a tela escolhida volta ao desenho original; tamanho geral e opacidade também */
    private void restore() {
        sizeAll = 1; alpha = 0.75f;
        for (Btn b : screens[tab]) { b.size = 1; placeDefault(b); }
        chosen = null;
        arrange();
    }

    /* tudo do painel em u, a partir do canto dele */
    private float px() { return (getWidth() - 500 * u()) / 2; }
    private float py() { return 98 * u(); }
    private static final float[] SY = { 151, 205, 259 };   /* linha de cada barra */
    private float sv(int i) { return i == 0 ? (chosen != null ? (chosen.size - S_MIN) / (S_MAX - S_MIN) : 0.5f) : i == 1 ? (sizeAll - S_MIN) / (S_MAX - S_MIN) : (alpha - A_MIN) / (1 - A_MIN); }

    private String chosenName() {
        if (chosen == null) return "Toque num botão e arraste";
        String n = chosen.name;
        if (ps && chosen.kind == FACE) n = (chosen.mask == B_A ? "✕" : chosen.mask == B_B ? "○" : chosen.mask == B_X ? "□" : "△") + n.substring(1);
        return "Botão escolhido: " + n;
    }

    private void drawEditor(Canvas c) {
        float s = u(), X = px(), Y = py();
        p.setAlpha(255);
        rf.set(X, Y, X + 500 * s, Y + 380 * s);
        if (dirt != null) { p.setFilterBitmap(true); p.setColor(Color.WHITE); c.drawBitmap(dirt, null, rf, p); }
        else { p.setStyle(Paint.Style.FILL); p.setColor(Color.rgb(58, 43, 30)); c.drawRoundRect(rf, 12 * s, 12 * s, p); }
        p.setStyle(Paint.Style.FILL);
        p.setShadowLayer(2 * s, 1.5f * s, 1.5f * s, Color.argb(210, 0, 0, 0));
        for (int i = 0; i < 4; i++) {
            float tx = X + (92 + i * 105) * s, ty = Y + 52 * s;
            if (i == tab && strip != null) {
                p.clearShadowLayer(); p.setColor(Color.WHITE);
                rf.set(tx - 52 * s, ty - 22 * s, tx + 52 * s, ty + 22 * s);
                c.drawBitmap(strip, new Rect(100, 0, Math.min(472, strip.getWidth()), strip.getHeight()), rf, p);
                p.setColor(Color.argb(64, 0, 0, 0)); c.drawRect(rf, p);
                p.setShadowLayer(2 * s, 1.5f * s, 1.5f * s, Color.argb(210, 0, 0, 0));
            }
            p.setColor(i == tab ? CREAM : Color.rgb(185, 169, 143));
            center(c, TABS[i], tx, ty, 20 * s);
        }
        p.setTextAlign(Paint.Align.LEFT); p.setTextSize(17 * s); p.setColor(AMBER);
        c.drawText(chosenName(), X + 44 * s, Y + 106 * s, p);
        String[] n = { "Tamanho deste botão", "Tamanho de todos", "Opacidade" };
        for (int i = 0; i < 3; i++) {
            float y = Y + SY[i] * s, L = X + 44 * s, W = 412 * s, v = sv(i);
            boolean dim = i == 0 && chosen == null;
            p.setTextSize(17 * s); p.setColor(dim ? Color.rgb(150, 138, 122) : CREAM);
            p.setTextAlign(Paint.Align.LEFT); c.drawText(n[i], L, y - 13 * s, p);
            p.setTextAlign(Paint.Align.RIGHT);
            c.drawText(dim ? "--" : Math.round((i == 0 ? chosen.size : i == 1 ? sizeAll : alpha) * 100) + "%", L + W, y - 13 * s, p);
            p.clearShadowLayer();
            p.setColor(Color.argb(217, 29, 21, 16)); rf.set(L, y, L + W, y + 7 * s); c.drawRoundRect(rf, 3.5f * s, 3.5f * s, p);
            if (!dim) {
                p.setColor(AMBER); rf.set(L, y, L + W * v, y + 7 * s); c.drawRoundRect(rf, 3.5f * s, 3.5f * s, p);
                p.setColor(Color.WHITE); c.drawCircle(L + W * v, y + 3.5f * s, 12 * s, p);
            }
            p.setShadowLayer(2 * s, 1.5f * s, 1.5f * s, Color.argb(210, 0, 0, 0));
        }
        p.clearShadowLayer();
        btnRect(0); p.setColor(Color.argb(190, 29, 21, 16)); c.drawRoundRect(rf, 10 * s, 10 * s, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(s); p.setColor(al(CREAM, 0.4f)); c.drawRoundRect(rf, 10 * s, 10 * s, p); p.setStyle(Paint.Style.FILL);
        p.setColor(CREAM); center(c, "Restaurar padrão", rf.centerX(), rf.centerY(), 17 * s);
        btnRect(1); p.setColor(SideMenu.C_ON); c.drawRoundRect(rf, 10 * s, 10 * s, p);
        p.setColor(Color.rgb(20, 33, 13)); center(c, "Salvar", rf.centerX(), rf.centerY(), 18 * s);
    }
    private void btnRect(int i) {
        float s = u(), l = px() + (i == 0 ? 44 : 260) * s, t = py() + 298 * s;
        rf.set(l, t, l + 196 * s, t + 46 * s);
    }
    private void slide(float x) {
        float f = Math.max(0, Math.min(1, (x - px() - 44 * u()) / (412 * u())));
        if (slider == 2) alpha = Math.round((A_MIN + f * (1 - A_MIN)) * 100) / 100f;
        else {
            float v = Math.round((S_MIN + f * (S_MAX - S_MIN)) * 20) / 20f;   /* de 5 em 5% */
            if (slider == 1) sizeAll = v;
            else if (chosen != null) chosen.size = v;
            arrange();
        }
        invalidate();
    }

    private boolean editTouch(MotionEvent e) {
        float x = e.getX(), y = e.getY(), s = u();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: {
                float ix = (x - px()) / s, iy = (y - py()) / s;
                dragMoved = false; downX = x; downY = y;
                /* o botão escolhido fica por cima do painel e pode ser puxado de lá */
                if (chosen != null && shown(chosen, tab) && hit(chosen, x, y)) { dragB = chosen; }
                else if (ix >= 0 && ix <= 500 && iy >= 0 && iy <= 380) {
                    if (iy >= 22 && iy <= 82) for (int i = 0; i < 4; i++) if (Math.abs(ix - 92 - i * 105) <= 52) { tab = i; chosen = null; invalidate(); return true; }
                    btnRect(0); if (rf.contains(x, y)) { restore(); return true; }
                    btnRect(1); if (rf.contains(x, y)) { finishEdit(); return true; }
                    if (ix >= 20 && ix <= 480) for (int i = 0; i < 3; i++) if (iy >= SY[i] - 22 && iy < SY[i] + 32) {
                        if (i == 0 && chosen == null) return true;
                        slider = i; slide(x); return true;
                    }
                    dragB = find(tab, x, y);
                } else dragB = find(tab, x, y);
                if (dragB != null) { chosen = dragB; dragOx = dragB.cx - x; dragOy = dragB.cy - y; }
                else if (ix < 0 || ix > 500 || iy < 0 || iy > 380) chosen = null;
                invalidate();
                return true;
            }
            case MotionEvent.ACTION_MOVE:
                if (slider >= 0) { slide(x); return true; }
                if (dragB != null) {
                    if (!dragMoved && Math.hypot(x - downX, y - downY) < 6 * s) return true;   /* toque sem arrastar não move */
                    dragMoved = true;
                    dragB.cx = x + dragOx; dragB.cy = y + dragOy;
                    clamp(dragB);
                    invalidate();
                }
                return true;
            case MotionEvent.ACTION_UP:
                if (dragB != null && dragMoved) keep(dragB);
                /* tocar no AUTO sem arrastar mostra a outra versão da tela */
                if (dragB == auto && !dragMoved) { autoOn = !autoOn; prefs.edit().putBoolean("tc_auto", autoOn).apply(); }
            case MotionEvent.ACTION_CANCEL:
                slider = -1; dragB = null;
                invalidate();
                return true;
        }
        return true;
    }
}
