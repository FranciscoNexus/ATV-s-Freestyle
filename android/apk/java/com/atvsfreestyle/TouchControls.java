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
import android.view.ViewGroup;
import java.util.ArrayList;
import java.util.List;

/* Controles de toque por cima do jogo (sistema da 0.48).

   Duas telas: CORRIDA e MENUS. Na corrida nada troca de lugar entre o chão e o
   ar; são duas barras fixas do lado direito:
     pedais:   nitro (+ acelerador) em cima, acelerador no meio, freio embaixo.
               Com AUTO ligado acelera sozinho e ficam só nitro e freio, maiores
     manobras: A, B, Y e a estrela (especial = LB + RB), de baixo para cima
   Um dedo só passa de uma barra para a outra sem levantar: do acelerador para a
   manobra (solta o acelerador e começa a manobra), e de volta (solta a manobra e
   acelera). Variação da manobra (soma o LB): tocando direto, um arrasto de ~2 mm
   para qualquer lado; vindo do acelerador, quando o dedo sai de cima do botão.
   Voltar o dedo desfaz.
   Nos menus: direcional e os botões A/B/X/Y que o rodapé do jogo mostra.
   Na corrida o analógico nasce onde o polegar encostar, no lado esquerdo.
   Arrastar um espaço vazio do lado direito gira a câmera.

   Medidas em "u": tela de 610 u de altura (2 px por u na de 1220). O que é da
   esquerda guarda a distância da borda esquerda, o resto a da direita.
   O estado vai para o controle virtual do jogo (input_pad.c), somado ao
   controle físico. */
public class TouchControls extends ViewGroup {
    static native void nativeTouch(int buttons, int lx, int ly, int lt, int rt, int rx, int ry);
    static native void nativeType(String text);
    static native String nativeTextGet();
    static native int nativeRaceState();
    static native int nativeSkipPrompt();
    static native int nativeTextActive();
    /* botões que o rodapé da tela mostra (B_A | B_B | B_X | B_Y) */
    static native int nativeMenuButtons();
    static native int nativeSpecialReady();
    /* vídeo de tela inteira agora: 0 = nenhum */
    static native int nativeVideo();

    /* botões no formato XInput (como em input_pad.c) */
    static final int B_START = 0x10, B_LB = 0x100, B_RB = 0x200,
        B_A = 0x1000, B_B = 0x2000, B_X = 0x4000, B_Y = 0x8000;

    static final int CORRIDA = 0, MENUS = 1;
    private static String[] tabs() { return new String[] { Lang.s("Corrida", "Race"), "Menus" }; }
    static final int XBOX = 0, PS = 1, PC = 2;   /* estilo do desenho */

    private static final int STICK = 0, DPAD = 1, FACE = 2, PEDALS = 3, TRICKS = 4, PAUSE = 5, AUTO = 6, KB = 7, PHOTO = 8;

    private static final int DARK = Color.rgb(11, 13, 16), CREAM = SideMenu.C_CREAM, AMBER = SideMenu.C_AMBER,
        GOLD = Color.rgb(255, 200, 58), GREEN = Color.rgb(31, 174, 90),
        KEY = Color.rgb(34, 211, 230);   /* estilo PC: a cor das teclas no rodapé do jogo */
    /* A, B, X, Y: cores do Xbox e do PlayStation */
    private static final int[] XBC = { Color.rgb(53, 196, 106), Color.rgb(239, 70, 80), Color.rgb(63, 140, 255), Color.rgb(255, 208, 33) };
    private static final int[] PSC = { Color.rgb(91, 155, 255), Color.rgb(255, 90, 95), Color.rgb(240, 138, 208), Color.rgb(53, 208, 160) };
    static int faceIndex(int mask) { return mask == B_A ? 0 : mask == B_B ? 1 : mask == B_X ? 2 : 3; }
    /* estilo PC: teclas padrão do jogo nos menus (as mesmas do rodapé) */
    static final String[] PCK = { "Enter", "ESC", "F12", "F9" };
    private static int faceColor(int mask, boolean ps) { return (ps ? PSC : XBC)[faceIndex(mask)]; }

    private static final class Btn {
        final String id, name; final int kind, mask;
        final float dx, dy;      /* centro padrão, em u (dx < 0 = distância da borda direita) */
        final float w, h;        /* metade da largura e da altura, em u */
        float bx, by;            /* centro com Lang.s("Tamanho de todos", "Size of all") em 100%, em px */
        float cx, cy;            /* centro atual, em px */
        float size = 1;          /* tamanho deste botão */
        boolean down;
        Btn(String id, String name, int kind, int mask, float dx, float dy, float w, float h) {
            this.id = id; this.name = name; this.kind = kind; this.mask = mask;
            this.dx = dx; this.dy = dy; this.w = w; this.h = h;
        }
    }
    private static float R(float x) { return x - 1356; }   /* x do desenho de 1356 u, contado da direita */

    private final Btn stick = new Btn("analogico", "analógico", STICK, 0, 210, 390, 82, 82);
    private final Btn pedals = new Btn("pedais", "nitro, acelerador e freio", PEDALS, 0, R(1220), 337.5f, 62, 172.5f);
    private final Btn tricks = new Btn("manobras", "manobras", TRICKS, 0, R(1092), 337.5f, 48, 172.5f);
    private final Btn pause = new Btn("pausa", "pausa", PAUSE, B_START, R(1333), 36, 21, 21);   /* canto de cima, à direita das voltas e do placar do jogo */
    private final Btn auto = new Btn("auto", "AUTO (toque alterna)", AUTO, 0, R(1285), 36, 25, 21);
    private static final float DPAD_Y = 316;
    private final Btn dpad = new Btn("direcional", "direcional", DPAD, 0, 150, DPAD_Y, 84, 84);   /* acima do título da tela ("Menu principal") */
    private final Btn[] mFace = {
        new Btn("menu_a", "A", FACE, B_A, R(1215), 307, 36, 36),
        new Btn("menu_b", "B", FACE, B_B, R(1287), 235, 36, 36),
        new Btn("menu_x", "X", FACE, B_X, R(1143), 235, 36, 36),
        new Btn("menu_y", "Y", FACE, B_Y, R(1215), 163, 36, 36) };
    private final Btn kb = new Btn("teclado", "teclado", KB, 0, R(1050), 105, 30, 30);

    private final Btn photo = new Btn("foto", "modo foto", PHOTO, 0, 27.5f, 579, 21, 21);   /* canto de baixo, à esquerda do tempo de volta do jogo */

    private final Btn[][] screens = {
        { stick, pedals, tricks, pause, auto, photo },
        { dpad, mFace[0], mFace[1], mFace[2], mFace[3], kb } };
    private final List<Btn> all = new ArrayList<>();
    /* conjuntos que mudam de tamanho juntos */
    private final Btn[][] groups = { { pause, auto }, { photo }, { pedals }, { tricks }, mFace, { stick }, { dpad }, { kb } };

    /* barra de manobras: A, B, Y e estrela, em u a partir do centro da barra */
    private static final int[] T_MASK = { B_A, B_B, B_Y, B_LB | B_RB };
    private static final float[] T_Y = { 128.5f, 44.5f, -39.5f, -125.5f };
    private static final float T_R = 36, T_VAR = 18;   /* raio do botão; arrasto que ativa a variação (~2 mm) */
    private static final int STAR = 3;
    /* barra de pedais: limites entre as zonas, em u a partir do centro */
    private static final float P_NITRO = -76.5f, P_BRAKE = 71.5f, P_AUTO = -29.5f;

    interface Host {
        void onEditDone();
        void onKeyboard();
        void onPhoto();
    }

    private final SharedPreferences prefs;
    private Host host;
    private int cur = MENUS;
    private int preview = -1;        /* menu lateral aberto: tela mostrada de exemplo */
    private boolean frozen;          /* menu lateral aberto: nada vai para o jogo */
    private boolean editing;
    private boolean autoOn, haptic, special, textActive;
    private int style = XBOX;
    private int menuBtns = -1;       /* o que o rodapé do jogo mostra agora; -1 = não se sabe */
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
        /* 0.48: as duas barras substituem os botões de chão, ar e fixo; posições e
           tamanhos salvos não servem mais (a opacidade continua) */
        if (prefs.getInt("tc_ver", 0) < 48) {
            SharedPreferences.Editor ed = prefs.edit();
            for (String k : new ArrayList<>(prefs.getAll().keySet()))
                if (k.startsWith("tc_race_") || k.startsWith("tc_menu_") || k.startsWith("tc2_") || k.equals("tc_pos_k") || k.equals("tc_size") || k.equals("tc_layout") || k.equals("tc_fixed")) ed.remove(k);
            if (prefs.getInt("tc_ver", 0) < 47) ed.remove("tc_alpha");
            ed.putInt("tc_ver", 48).apply();
        }
        /* o botão do teclado subiu para não cobrir o nome: quem tinha salvo o lugar
           antigo (1050, 160) passa para o novo; quem o mudou de lugar fica como está */
        if (prefs.getInt("tc_ver", 0) < 49) {
            SharedPreferences.Editor ed = prefs.edit();
            if (Math.abs(prefs.getFloat("tc2_teclado_x", 0) - 1050 / 1356f) < 0.005f && Math.abs(prefs.getFloat("tc2_teclado_y", 0) - 160 / 610f) < 0.005f)
                ed.remove("tc2_teclado_x").remove("tc2_teclado_y");
            ed.putInt("tc_ver", 49).apply();
        }
        alpha = prefs.getFloat("tc_alpha", 0.75f);
        sizeAll = prefs.getFloat("tc2_todos", 1f);
        haptic = prefs.getBoolean("tc_haptic", true);
        autoOn = prefs.getBoolean("tc_auto", false);
        p.setTypeface(Typeface.create(Typeface.DEFAULT, Typeface.BOLD));
        p.setTextAlign(Paint.Align.CENTER);
        setWillNotDraw(false);
        knob = new Knob(c); knob.setVisibility(GONE); addView(knob);
        ui.postDelayed(poll, 300);
    }

    /* A bolinha do analógico, enquanto o dedo anda, é uma view pequena só dela:
       mover uma view não redesenha os outros botões, e a tela só refaz aquele
       pedacinho. Antes, cada movimento redesenhava a camada inteira. */
    private final Knob knob;
    private final class Knob extends View {
        Knob(Context c) { super(c); }
        @Override protected void onDraw(Canvas c) { knobDisc(c, getWidth() / 2f, getHeight() / 2f, hw(stick) / 82); }
    }
    private void knobDisc(Canvas c, float x, float y, float k) {
        if (style != PC) { ball(c, x, y, 38 * k, false, 0, op(stickPtr >= 0 ? 1 : 0.85f)); return; }
        disc(c, x, y, 37 * k, Color.rgb(216, 221, 227), op(stickPtr >= 0 ? 0.7f : 0.45f), Color.WHITE, op(0.75f), 2.5f);
    }
    private boolean moveKnob() {   /* devolve se a bolinha está na view dela */
        final Btn b = stick;
        boolean on = stickPtr >= 0 && !editing && shownScreen() == CORRIDA;
        if (on) {
            float k = hw(b) / 82; int s = 2 * (int) Math.ceil(37 * k + 1.25f * u() + 1);
            if (knob.getWidth() != s) knob.layout(0, 0, s, s);
            knob.setTranslationX(stickCx + stickX * 45 * k - s / 2f); knob.setTranslationY(stickCy + stickY * 45 * k - s / 2f);
        }
        if (on != (knob.getVisibility() == VISIBLE)) { knob.setVisibility(on ? VISIBLE : GONE); if (on) knob.invalidate(); }
        return on;
    }
    @Override protected void onLayout(boolean ch, int l, int t, int r, int b) { }   /* a bolinha é posicionada em moveKnob */
    @Override public boolean onInterceptTouchEvent(MotionEvent e) { return true; }   /* todo toque é tratado aqui */

    void setHost(Host h) { host = h; }
    boolean isEditing() { return editing; }
    void setHaptic(boolean on) { haptic = on; }
    void setStyle(String s) {
        int n = "ps".equals(s) ? PS : "pc".equals(s) ? PC : XBOX;
        if (n == style) return;
        style = n;
        if (getWidth() > 0) arrange();   /* as teclas do PC são mais largas que os botões */
        invalidate();
    }
    /* menu lateral aberto: solta tudo e não manda mais nada */
    void setFrozen(boolean on) { frozen = on; preview = -1; releaseAll(); }
    /* exemplo ao lado do menu enquanto o estilo dos botões muda */
    void showPreview() { wake(); preview = cur; invalidate(); }
    void setTextActive(boolean on) {
        if (on == textActive) return;
        textActive = on;
        if (!on) kb.down = false;
        invalidate();
    }

    /* ---------- qual tela mostrar ---------- */
    private void update() {
        int n = MENUS, mb = -1; boolean sp = false;
        try {
            video = nativeVideo();
            if (video != 0) mb = B_B;   /* vídeo: só o botão de pular */
            else if (nativeRaceState() == 1) { n = CORRIDA; sp = nativeSpecialReady() != 0; }
            else mb = nativeMenuButtons();
        } catch (Throwable t) { }
        boolean ch = false;
        if (video != wasVideo) {   /* começou um vídeo: tela limpa; acabou: os botões voltam */
            if (video != 0 && wasVideo == 0) { if (!touching) hide(); }
            else if (video == 0) wake();
            wasVideo = video; ch = true;
        }
        if (sp != special) { special = sp; ch = true; }
        if (mb != menuBtns) { if (menuBtns == 0 && !touching) wake(); menuBtns = mb; ch = true; }
        if (n != cur) { dropAll(); cur = n; ch = true; if (video == 0) wake(); }
        swapB();
        if (ch) invalidate();
        send();
        if (!away && !touching && SystemClock.uptimeMillis() - lastTouch > IDLE_MS) hide();
    }

    /* ---------- tela limpa ----------
       Sem toque por 5 s, os botões somem; tocar em qualquer lugar traz de volta.
       Nos menus e vídeos esse primeiro toque só mostra os botões; na corrida ele já
       vale, para não perder uma freada ou um nitro. */
    private static final long IDLE_MS = 5000;
    private int video, wasVideo;
    private boolean away, touching, waking;
    private long lastTouch = SystemClock.uptimeMillis();
    private void hide() {
        if (away || editing || preview >= 0 || frozen) return;
        away = true;
        animate().alpha(0).setDuration(250);
    }
    void wake() {
        lastTouch = SystemClock.uptimeMillis();
        if (!away) return;
        away = false;
        animate().alpha(1).setDuration(100);
    }
    boolean isAway() { return away; }
    @Override protected void onVisibilityChanged(View v, int vis) { super.onVisibilityChanged(v, vis); if (vis == VISIBLE && ui != null) wake(); }
    private final Runnable poll = new Runnable() {
        @Override public void run() {
            if (!editing && !frozen && getVisibility() == VISIBLE) update();
            ui.postDelayed(this, getVisibility() == VISIBLE ? 50 : 200);
        }
    };

    /* tela de menu só com o B no rodapé (Ranking): ele fica no lugar do A, como no rodapé */
    private boolean onlyB;
    private void swapB() {
        boolean on = video == 0 && cur == MENUS && menuBtns == B_B && !editing;
        if (on == onlyB || mFace[0].down || mFace[1].down) return;   /* não troca com o dedo no botão */
        onlyB = on;
        arrange();
    }

    private int shownScreen() { return editing ? tab : preview >= 0 ? preview : cur; }
    private boolean shown(Btn b) { return b.kind != KB || textActive || editing; }
    /* fora do rodapé do jogo o botão não é desenhado, mas o lugar dele continua
       valendo: se o jogo aceitar um botão que o rodapé não mostra, ninguém fica preso */
    private boolean visible(Btn b) {
        if (b.kind == DPAD && !editing) return video == 0 && (b.down || (menuBtns & ~B_A) != 0);   /* só o A na tela, ou nada: não há o que escolher */
        return shown(b) && (b.kind != FACE || editing || b.down || menuBtns < 0 || (menuBtns & b.mask) != 0);
    }

    /* ---------- posições ---------- */
    private float u() { return getHeight() / 610f; }
    private float k(Btn b) { return b.size * sizeAll * u(); }
    private boolean pcKey(Btn b) { return style == PC && b.kind == FACE; }
    private float hw(Btn b) { return (pcKey(b) ? b.mask == B_A ? 52 : 46 : b.w) * k(b); }
    private float hh(Btn b) { return (pcKey(b) ? 31 : b.h) * k(b); }
    private String key(Btn b, String k) { return "tc2_" + b.id + "_" + k; }

    private void placeDefault(Btn b) {
        b.bx = b.dx < 0 ? getWidth() + b.dx * u() : b.dx * u();
        b.by = b.dy * u();
        /* o placar do jogo acaba a 7,2% da borda direita: em tela
           estreita, onde os dois não cabem ali, pausa e AUTO descem para baixo dele */
        if ((b == pause || b == auto) && getWidth() * 0.072f < 95.5f * u()) b.by = 128 * u();
    }
    /* layout guardado com a pausa e o AUTO (antes da 0.57) ou o direcional (antes da 1.0) no lugar antigo de fábrica: vão para o novo */
    private boolean oldSpot(Btn b, float x, float y) {
        if (b == dpad) return Math.abs(x - b.dx * u()) < 3 * u() && Math.abs(y - 370 * u()) < 3 * u();
        if (b != pause && b != auto) return false;
        return Math.abs(x - (getWidth() + R(b == pause ? 1226 : 1300) * u())) < 3 * u() && Math.abs(y - 124 * u()) < 3 * u();
    }
    private void place() {
        int W = getWidth(), H = getHeight();
        if (W == 0 || H == 0) return;
        for (Btn b : all) {
            float fx = prefs.getFloat(key(b, "x"), -1), fy = prefs.getFloat(key(b, "y"), -1);
            b.size = prefs.getFloat(key(b, "s"), 1f);
            if (fx >= 0 && fy >= 0 && !oldSpot(b, fx * W, fy * H)) { b.bx = fx * W; b.by = fy * H; }
            else placeDefault(b);
        }
        arrange();
        lastW = W; lastH = H;
    }
    /* Lang.s("Tamanho de todos", "Size of all"): cada conjunto cresce em volta do próprio centro e, se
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
        if (onlyB && !editing) {
            Btn a = mFace[0], b = mFace[1];
            float x = a.cx, y = a.cy; a.cx = b.cx; a.cy = b.cy; b.cx = x; b.cy = y;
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
            for (Btn b : screens[scr]) if (b != chosen && visible(b)) draw(c, b);
            drawEditor(c);
            if (chosen != null && shown(chosen)) {
                draw(c, chosen);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(4 * u()); p.setColor(AMBER);
                p.setPathEffect(new DashPathEffect(new float[] { 8 * u(), 6 * u() }, 0));
                float m = 9 * u();
                if (hw(chosen) == hh(chosen) && chosen.kind != DPAD) c.drawCircle(chosen.cx, chosen.cy, hw(chosen) + m, p);
                else { rf.set(chosen.cx - hw(chosen) - m, chosen.cy - hh(chosen) - m, chosen.cx + hw(chosen) + m, chosen.cy + hh(chosen) + m); c.drawRoundRect(rf, 24 * u(), 24 * u(), p); }
                p.setPathEffect(null);
            }
            return;
        }
        for (Btn b : screens[scr]) if (visible(b)) draw(c, b);
    }

    /* círculo escuro com contorno, base de quase todos */
    private void disc(Canvas c, float x, float y, float r, int fill, float fa, int st, float sa, float sw) {
        p.setStyle(Paint.Style.FILL); p.setColor(al(fill, fa)); c.drawCircle(x, y, r, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(sw * u()); p.setColor(al(st, sa)); c.drawCircle(x, y, r, p);
        p.setStyle(Paint.Style.FILL);
    }
    /* a opacidade escolhida vale 1,0 no padrão (75%) e cresce ou some a partir daí */
    private float op(float base) { return Math.min(1, base * alpha / 0.75f); }

    /* câmera do modo foto; r = raio do botão. O menu lateral usa o mesmo desenho */
    static void photoButton(Canvas c, float x, float y, float r, boolean on) {
        ball(c, x, y, r, on, GRAY, 1);
        camera(c, x, y, r, Color.WHITE);
    }
    private static final Path CAM = new Path();
    private static void camera(Canvas c, float x, float y, float r, int col) {
        if (CAM.isEmpty()) {
            CAM.setFillType(Path.FillType.EVEN_ODD);
            Path q = new Path();
            q.addRoundRect(-0.54f, -0.30f, 0.54f, 0.42f, 0.11f, 0.11f, Path.Direction.CW);
            Path h = new Path();
            h.moveTo(-0.27f, -0.24f); h.lineTo(-0.16f, -0.46f); h.lineTo(0.16f, -0.46f); h.lineTo(0.27f, -0.24f); h.close();
            q.op(h, Path.Op.UNION);
            CAM.addPath(q);
            CAM.addCircle(0, 0.06f, 0.26f, Path.Direction.CW);
            CAM.addCircle(0, 0.06f, 0.16f, Path.Direction.CW);
        }
        Paint q = GP;
        q.setStyle(Paint.Style.FILL); q.setColor(col);
        c.save(); c.translate(x, y); c.scale(r, r); c.drawPath(CAM, q); c.restore();
    }
    /* o ponto está no botão de câmera? A faixa da borda esquerda, que abre o menu, deixa passar */
    boolean photoAt(float x, float y) { return getVisibility() == VISIBLE && !editing && cur == CORRIDA && hit(photo, x, y); }

    private void draw(Canvas c, Btn b) {
        float r = hw(b), x = b.cx, y = b.cy;
        switch (b.kind) {
            case STICK: drawStick(c, b); break;
            case DPAD: drawDpad(c, b); break;
            case FACE: drawFace(c, b); break;
            case PEDALS: drawPedals(c, b); break;
            case TRICKS: drawTricks(c, b); break;
            case PAUSE: {
                if (style != PC) ball(c, x, y, r, b.down, GRAY, op(1));
                else disc(c, x, y, r, DARK, op(b.down ? 0.9f : 0.62f), Color.WHITE, op(0.75f), 2);
                p.setColor(al(Color.WHITE, op(1)));
                float k = r / 25;
                rf.set(x - 9 * k, y - 11 * k, x - 3 * k, y + 11 * k); c.drawRoundRect(rf, 2 * k, 2 * k, p);
                rf.set(x + 3 * k, y - 11 * k, x + 9 * k, y + 11 * k); c.drawRoundRect(rf, 2 * k, 2 * k, p);
                break; }
            case PHOTO:
                if (style != PC) ball(c, x, y, r, b.down, GRAY, op(1));
                else disc(c, x, y, r, DARK, op(b.down ? 0.9f : 0.62f), Color.WHITE, op(0.75f), 2);
                camera(c, x, y, r, al(Color.WHITE, op(1)));
                break;
            case AUTO: {
                if (style != PC) {   /* ligado: aro e letras verdes */
                    plate(c, x, y, 2 * hw(b), 2 * hh(b), hh(b), autoOn, GXB[0]);
                    p.setColor(al(autoOn ? GXB[0] : GRAY, op(1)));
                    p.setTextSkewX(-0.24f); center(c, "AUTO", x, y, Math.min(hh(b) * 0.8f, hw(b) * 0.5f)); p.setTextSkewX(0);
                    break;
                }
                rf.set(x - hw(b), y - hh(b), x + hw(b), y + hh(b));
                p.setStyle(Paint.Style.FILL); p.setColor(al(autoOn ? GREEN : DARK, op(autoOn ? 0.88f : 0.62f)));
                c.drawRoundRect(rf, hh(b), hh(b), p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * u()); p.setColor(al(Color.WHITE, op(0.8f)));
                c.drawRoundRect(rf, hh(b), hh(b), p);
                p.setStyle(Paint.Style.FILL); p.setColor(al(Color.WHITE, op(1)));
                center(c, "AUTO", x, y, Math.min(hh(b) * 0.8f, hw(b) * 0.62f));
                break; }
            case KB: {
                if (style != PC) ball(c, x, y, r, false, GRAY, op(1));
                else disc(c, x, y, r, DARK, op(0.62f), Color.WHITE, op(0.75f), 2);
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

    private void center(Canvas c, String t, float x, float y, float size) { center(c, p, t, x, y, size); }
    private static void center(Canvas c, Paint p, String t, float x, float y, float size) {
        p.setTextAlign(Paint.Align.CENTER); p.setTextSize(size);
        /* centraliza pela altura das maiúsculas, não pela da linha */
        Rect b = new Rect(); p.getTextBounds(t, 0, t.length(), b);
        c.drawText(t, x, y - b.exactCenterY(), p);
    }

    /* tecla do estilo PC; o menu lateral usa o mesmo desenho. s = largura dos traços, a = opacidade */
    private void key(Canvas c, String t, float x, float y, float w, float h, float size, int col, boolean on, float a) {
        keyCap(c, p, t, x, y, w, h, size, u(), col, on, a * alpha / 0.75f);
    }
    /* contorno sempre azul; letra e traço com a cor do botão do Xbox que a tecla substitui */
    static void keyCap(Canvas c, Paint p, String t, float x, float y, float w, float h, float size, float s, int col, boolean on, float a) {
        float l = x - w, r = x + w, o = y - h, b = y + h, q = h * 0.38f;
        p.setStyle(Paint.Style.FILL); p.setColor(al(on ? col : DARK, (on ? 0.45f : 0.7f) * a)); c.drawRoundRect(l, o, r, b, q, q, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth((on ? 6 : 3) * s); p.setColor(al(KEY, 0.95f * a)); c.drawRoundRect(l, o, r, b, q, q, p);
        p.setStrokeWidth(3 * s); p.setStrokeCap(Paint.Cap.ROUND); p.setColor(al(col, 0.7f * a));
        c.drawLine(l + h * 0.27f, y + h * 0.77f, r - h * 0.27f, y + h * 0.77f, p);
        p.setStrokeCap(Paint.Cap.BUTT); p.setStyle(Paint.Style.FILL);
        p.setColor(al(on ? Color.WHITE : col, a)); center(c, p, t, x, y - h * 0.05f, size);
    }
    static int keyColor(int mask) { return GXB[faceIndex(mask)]; }
    /* etiqueta pequena com a tecla, no canto dos botões que mantêm o símbolo */
    private void tag(Canvas c, String t, float x, float y, float w, float h, float size, float a) {
        rf.set(x - w, y - h, x + w, y + h);
        p.setStyle(Paint.Style.FILL); p.setColor(al(DARK, op(0.92f * a))); c.drawRoundRect(rf, h / 2, h / 2, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * u()); p.setColor(al(KEY, op(a))); c.drawRoundRect(rf, h / 2, h / 2, p);
        p.setStyle(Paint.Style.FILL); p.setColor(al(KEY, op(a))); center(c, t, x, y, size);
    }

    private void drawFace(Canvas c, Btn b) {
        if (style == PC) { key(c, PCK[faceIndex(b.mask)], b.cx, b.cy, hw(b), hh(b), 26 * k(b), keyColor(b.mask), b.down, 1); return; }
        face(c, b.mask, b.cx, b.cy, hw(b), b.down, 1);
    }
    private void face(Canvas c, int mask, float x, float y, float r, boolean on, float a) {
        gameButton(c, mask, style == PS, x, y, r, on, op(a));
    }

    /* Botão igual ao do próprio jogo (imagem circle_buttons, 32 px no original),
       redesenhado para ficar nítido grande: aro preto, bola escura com brilho em
       cima e letra larga e inclinada ou símbolo. Tudo na escala raio = 1. */
    private static final int[] GXB = { Color.rgb(200, 238, 74), Color.rgb(216, 62, 62), Color.rgb(98, 176, 228), Color.rgb(255, 202, 62) },
                               GPS = { Color.rgb(166, 188, 240), Color.rgb(222, 108, 118), Color.rgb(222, 164, 216), Color.rgb(112, 214, 204) };
    private static final Paint GP = new Paint(Paint.ANTI_ALIAS_FLAG);
    private static final Path GLOSS = new Path(), GSYM = new Path();
    private static final android.graphics.Shader BALL = new android.graphics.LinearGradient(0, -0.9f, 0, 0.9f, new int[] { 0xff4a4a4c, 0xff29292b, 0xff141415 }, new float[] { 0, 0.5f, 1 }, android.graphics.Shader.TileMode.CLAMP),
                                SHINE = new android.graphics.LinearGradient(0, -0.86f, 0, 0.12f, 0x6cffffff, 0x0effffff, android.graphics.Shader.TileMode.CLAMP);
    static {
        Path in = new Path(), cut = new Path();
        in.addCircle(0, 0, 0.86f, Path.Direction.CW);
        cut.moveTo(-1, -1); cut.lineTo(1, -1); cut.lineTo(1, -0.42f); cut.cubicTo(0.35f, -0.34f, -0.1f, 0.12f, -1, 0.2f); cut.close();
        GLOSS.op(in, cut, Path.Op.INTERSECT);
        GP.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        GP.setTextAlign(Paint.Align.CENTER); GP.setStrokeJoin(Paint.Join.MITER);
    }
    /* bola do botão no centro, raio 1 */
    private static void ball(Canvas c, boolean on, int col, float a) {
        Paint q = GP;
        q.setStyle(Paint.Style.FILL);
        q.setColor(al(on ? col : Color.rgb(6, 6, 7), a)); c.drawCircle(0, 0, 1, q);
        q.setColor(al(Color.BLACK, a)); q.setShader(BALL); c.drawCircle(0, 0, 0.88f, q);
        q.setShader(SHINE); c.drawPath(GLOSS, q); q.setShader(null);
        if (on) { q.setColor(al(col, 0.35f * a)); c.drawCircle(0, 0, 0.88f, q); }
    }
    private static void ball(Canvas c, float x, float y, float r, boolean on, int col, float a) {
        c.save(); c.translate(x, y); c.scale(r, r); ball(c, on, col, a); c.restore();
    }
    /* placa no mesmo material, para pedais, AUTO e direcional: aro preto, corpo escuro e brilho no alto */
    private static final android.graphics.Shader BODY = new android.graphics.LinearGradient(0, -1, 0, 1, new int[] { 0xff4a4a4c, 0xff29292b, 0xff141415 }, new float[] { 0, 0.5f, 1 }, android.graphics.Shader.TileMode.CLAMP),
                                                 GLEAM = new android.graphics.LinearGradient(0, -1, 0, 1, 0x78ffffff, 0x04ffffff, android.graphics.Shader.TileMode.CLAMP);
    private static final Path GCUT = new Path();
    private static final RectF GB = new RectF();
    private static final android.graphics.Matrix GM = new android.graphics.Matrix();
    private static void plate(Canvas c, Path shape, float y, float half, float rim, boolean on, int col, float a) {
        Paint q = GP;
        q.setStyle(Paint.Style.STROKE); q.setStrokeJoin(Paint.Join.ROUND); q.setStrokeWidth(2 * rim);
        q.setColor(al(on ? col : Color.rgb(6, 6, 7), a)); c.drawPath(shape, q);
        q.setStrokeJoin(Paint.Join.MITER); q.setStyle(Paint.Style.FILL);
        GM.setScale(1, half); GM.postTranslate(0, y); BODY.setLocalMatrix(GM);
        q.setColor(al(Color.BLACK, a)); q.setShader(BODY); c.drawPath(shape, q);
        GLEAM.setLocalMatrix(GM);
        shape.computeBounds(GB, true);
        float l = GB.left, w = GB.width();
        GCUT.reset(); GCUT.moveTo(l, y - half); GCUT.lineTo(l + w, y - half); GCUT.lineTo(l + w, y - half * 0.42f);
        GCUT.cubicTo(l + w * 0.65f, y - half * 0.34f, l + w * 0.4f, y + half * 0.02f, l, y + half * 0.1f); GCUT.close();
        c.save(); c.clipPath(shape); q.setShader(GLEAM); c.drawPath(GCUT, q); q.setShader(null); c.restore();
        if (on) { q.setColor(al(col, 0.35f * a)); c.drawPath(shape, q); }
    }
    private final Path shape = new Path();
    private void plate(Canvas c, float x, float y, float w, float h, float round, boolean on, int col) {
        float rim = 5 * u();
        rf.set(x - w / 2 + rim, y - h / 2 + rim, x + w / 2 - rim, y + h / 2 - rim);
        shape.reset(); shape.addRoundRect(rf, round, round, Path.Direction.CW);
        plate(c, shape, y, h / 2 - rim, rim, on, col, op(1));
    }
    private static final int GRAY = Color.rgb(214, 218, 224), FIRE = Color.rgb(74, 160, 244);
    /* o menu lateral usa o mesmo desenho */
    static void gameButton(Canvas c, int mask, boolean ps, float x, float y, float r, boolean on, float a) {
        int i = faceIndex(mask), col = (ps ? GPS : GXB)[i];
        Paint q = GP;
        c.save(); c.translate(x, y); c.scale(r, r);
        ball(c, on, col, a);
        q.setColor(al(on ? Color.WHITE : col, a));
        if (!ps) {
            /* letra desenhada em 100 px e reduzida: tamanhos menores que 1 px não têm contorno */
            c.scale(0.01f, 0.01f); c.skew(-0.24f, 0); c.scale(1.18f, 1);
            q.setTextSize(128);
            c.drawText(mask == B_A ? "A" : mask == B_B ? "B" : mask == B_X ? "X" : "Y", 0, 46, q);
        } else {
            q.setStyle(Paint.Style.STROKE); q.setStrokeWidth(0.13f);
            GSYM.reset();
            if (mask == B_B) c.drawCircle(0, 0, 0.51f, q);
            else {
                if (mask == B_A) { GSYM.moveTo(-0.45f, -0.45f); GSYM.lineTo(0.45f, 0.45f); GSYM.moveTo(0.45f, -0.45f); GSYM.lineTo(-0.45f, 0.45f); }
                else if (mask == B_X) {
                    /* dois cantos em L com ponta quadrada, que se fecham num quadrado: no Mi 9 Lite
                       (Android 11, Adreno 616) o contorno de um retângulo (addRect) não aparecia */
                    q.setStrokeCap(Paint.Cap.SQUARE);
                    GSYM.moveTo(-0.44f, -0.44f); GSYM.lineTo(0.44f, -0.44f); GSYM.lineTo(0.44f, 0.44f);
                    GSYM.moveTo(0.44f, 0.44f); GSYM.lineTo(-0.44f, 0.44f); GSYM.lineTo(-0.44f, -0.44f);
                }
                else { GSYM.moveTo(0, -0.5f); GSYM.lineTo(0.49f, 0.34f); GSYM.lineTo(-0.49f, 0.34f); GSYM.close(); }
                c.drawPath(GSYM, q);
                q.setStrokeCap(Paint.Cap.BUTT);
            }
        }
        c.restore();
    }

    /* fundo comum às duas barras */
    private void bar(Canvas c, Btn b) {
        float r = 34 * k(b);
        rf.set(b.cx - hw(b), b.cy - hh(b), b.cx + hw(b), b.cy + hh(b));
        p.setStyle(Paint.Style.FILL); p.setColor(al(DARK, op(0.4f))); c.drawRoundRect(rf, r, r, p);
        p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(2 * u()); p.setColor(al(Color.WHITE, op(0.4f))); c.drawRoundRect(rf, r, r, p);
        p.setStyle(Paint.Style.FILL);
    }
    /* A, B, Y e a estrela, de baixo para cima */
    private void drawTricks(Canvas c, Btn b) {
        float k = k(b), r = T_R * k, x = b.cx;
        bar(c, b);
        boolean any = false;
        for (int i = 0; i < 4; i++) any |= trickOn(i);
        for (int i = 0; i < 4; i++) {
            float y = b.cy + T_Y[i] * k, a = any && !trickOn(i) ? 0.35f : 1;
            boolean on = trickOn(i);
            if (i == STAR) {
                drawStar(c, x, y, r * (on ? 0.93f : 1), a);
                if (style == PC) tag(c, "Q", x + 30 * k, y + 28 * k, 15 * k, 14 * k, 18 * k, special || editing ? a : Math.min(a, 0.55f));
                continue;
            }
            if (on && variationOn(i)) {   /* variação ativa: botão cheio e com brilho em volta */
                int col = style == PC ? keyColor(T_MASK[i]) : faceColor(T_MASK[i], style == PS);
                float w = 8 * k, g = r + w / 2, q = style == PC ? r * 0.38f : g;
                rf.set(x - g, y - g, x + g, y + g);
                p.setStyle(Paint.Style.FILL); p.setColor(al(col, op(0.6f))); c.drawRoundRect(rf, q, q, p);
                p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(w); p.setColor(al(col, op(0.45f))); c.drawRoundRect(rf, q, q, p);
                p.setStyle(Paint.Style.FILL);
            }
            if (style == PC) key(c, String.valueOf(i + 1), x, y, 35 * k, 35 * k, 36 * k, keyColor(T_MASK[i]), on, a);
            else face(c, T_MASK[i], x, y, r, on, a);
        }
    }

    private void drawStar(Canvas c, float x, float y, float r, float k) {
        boolean g = special && !editing;
        if (!g && !editing) k = Math.min(k, 0.55f);
        if (g) {
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(9 * u()); p.setColor(al(GOLD, op(0.35f * k)));
            c.drawCircle(x, y, r + 9 * u(), p);
            p.setStyle(Paint.Style.FILL);
        }
        if (style != PC) ball(c, x, y, r, false, GOLD, op(k));
        else disc(c, x, y, r, DARK, op(0.62f * k), GOLD, op(0.95f * k), 3);
        path.reset();
        for (int i = 0; i < 10; i++) {
            double a = -Math.PI / 2 + i * Math.PI / 5; float q = (i % 2 == 1 ? .45f : 1) * r * .62f;
            float sx = x + q * (float) Math.cos(a), sy = y + q * (float) Math.sin(a);
            if (i == 0) path.moveTo(sx, sy); else path.lineTo(sx, sy);
        }
        path.close();
        p.setColor(al(g || style != PC ? GOLD : Color.WHITE, op(k))); c.drawPath(path, p);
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
        if (style != PC) {   /* as ranhuras levam a cor: verde acelera, vermelho freia */
            plate(c, x, y, w, h, 15 * s, on, st);
            p.setStyle(Paint.Style.FILL); p.setColor(al(on ? Color.WHITE : st, op(1)));
        } else {
            rf.set(x - w / 2, y - h / 2, x + w / 2, y + h / 2);
            p.setStyle(Paint.Style.FILL); p.setColor(al(on ? st : DARK, op(on ? 0.45f : 0.62f))); c.drawRoundRect(rf, 15 * s, 15 * s, p);
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(3 * s); p.setColor(al(st, op(0.85f))); c.drawRoundRect(rf, 15 * s, 15 * s, p);
            p.setStyle(Paint.Style.FILL); p.setColor(al(Color.WHITE, op(0.8f)));
        }
        float g = (w - w * 0.2f) / n;
        for (int i = 0; i < n; i++) {
            float l = x - w * 0.4f + g * i + g * .28f;
            rf.set(l, y - h / 2 + h * .15f, l + g * .44f, y + h / 2 - h * .15f);
            c.drawRoundRect(rf, g * .2f, g * .2f, p);
        }
    }

    /* nitro em cima, acelerador no meio, freio embaixo; com AUTO só nitro e freio */
    private void drawPedals(Canvas c, Btn b) {
        float k = k(b), x = b.cx;
        bar(c, b);
        boolean n = zoneOn(Z_NITRO), g = n || zoneOn(Z_GAS), f = zoneOn(Z_BRAKE), pc = style == PC;
        float ny = b.cy + (autoOn ? -102.5f : -123.5f) * k, nr = (autoOn ? 46 : 38) * k;
        if (!pc) ball(c, x, ny, nr, n, FIRE, op(1));
        else disc(c, x, ny, nr, n ? XBC[2] : DARK, op(n ? 0.45f : 0.62f), XBC[2], op(0.95f), 3);
        /* a chama divide o espaço com o botão do nitro no controle, o que os tutoriais mandam apertar */
        if (pc) flame(c, x, ny - nr * 0.18f, nr / 38, n ? Color.WHITE : XBC[2]);
        else {
            flame(c, x, ny - nr * 0.02f, nr / 25.5f, n ? Color.WHITE : FIRE);
            gameButton(c, B_X, style == PS, x, ny + nr * 0.33f, nr * 0.42f, false, op(1));
        }
        if (pc) tag(c, Lang.s("Espaço", "Space"), x, ny + nr * 0.95f, 33 * k, 12 * k, 15.5f * k, 1);
        float by = b.cy + (autoOn ? 72.5f : 117.5f) * k, bw = (autoOn ? 100 : 96) * k, bh = (autoOn ? 150 : 74) * k;
        if (!autoOn) {
            float gy = b.cy - 2.5f * k;
            pedal(c, x, gy, 96 * k, 130 * k, 5, pc ? XBC[0] : GXB[0], g);
            if (pc) tag(c, "W", x + 46 * k, gy + 61 * k, 15 * k, 14 * k, 18 * k, 1);
        }
        pedal(c, x, by, bw, bh, 6, pc ? XBC[1] : GXB[1], f);
        if (pc) tag(c, "S", x + 46 * k, by + bh / 2 - 4 * k, 15 * k, 14 * k, 18 * k, 1);
    }

    private void drawStick(Canvas c, Btn b) {
        float R = hw(b), x = b.cx, y = b.cy, k = R / 82;
        boolean on = stickPtr >= 0;
        if (on) { x = stickCx; y = stickCy; }
        if (style == PC) disc(c, x, y, R, DARK, op(0.34f), Color.WHITE, op(on ? 0.75f : 0.5f), 2.5f);
        else disc(c, x, y, R - 3 * u(), DARK, op(0.42f), Color.rgb(6, 6, 7), op(on ? 1 : 0.85f), 7);
        p.setColor(al(style == PC ? Color.WHITE : GRAY, op(on || style != PC ? 0.8f : 0.5f)));
        arrows(c, x, y, 72 * k, 60 * k, 8 * k);
        if (knob.getVisibility() != VISIBLE) knobDisc(c, x + stickX * 45 * k, y + stickY * 45 * k, k);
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
        if (style != PC) plate(c, path, y, l, 5 * u(), false, 0, op(1));
        else { p.setStyle(Paint.Style.FILL); p.setColor(al(DARK, op(0.62f))); c.drawPath(path, p); }
        if (stickX != 0 || stickY != 0) {   /* braço apertado aceso */
            p.setColor(al(CREAM, op(0.4f)));
            float ox = x + stickX * (a + l) / 2, oy = y + stickY * (a + l) / 2, h1 = (l - a) / 2;
            if (stickX != 0) c.drawRect(ox - h1, y - a, ox + h1, y + a, p); else c.drawRect(x - a, oy - h1, x + a, oy + h1, p);
        }
        if (style == PC) {
            p.setStyle(Paint.Style.STROKE); p.setStrokeWidth(3 * u()); p.setStrokeJoin(Paint.Join.ROUND); p.setColor(al(Color.WHITE, op(0.8f))); c.drawPath(path, p);
            p.setStrokeJoin(Paint.Join.MITER);
        }
        p.setStyle(Paint.Style.FILL); p.setColor(al(style == PC ? Color.WHITE : GRAY, op(1)));
        arrows(c, x, y, 70 * k, 53 * k, 12 * k);
    }

    /* ---------- toque durante o jogo ---------- */
    private final Btn[] owner = new Btn[10];     /* o botão que cada dedo segura, até levantar */
    private int stickPtr = -1; private float stickCx, stickCy, stickX, stickY;
    private int camPtr = -1; private float camX0, camY0, camX, camY;
    /* o que cada dedo faz nas barras: um pedal ou uma manobra (Z_TRICK + índice) */
    private static final int Z_NONE = 0, Z_GAS = 1, Z_NITRO = 2, Z_BRAKE = 3, Z_TRICK = 4;
    private final int[] zone = new int[10];
    private final boolean[] variation = new boolean[10];   /* manobra com o dedo arrastado */
    private final boolean[] slid = new boolean[10];        /* chegou à manobra deslizando do pedal */
    private final float[] tx0 = new float[10], ty0 = new float[10];   /* de onde se mede o arrasto da variação */
    private final boolean[] back = new boolean[10];        /* voltou da manobra: acelera até passar pelo acelerador */
    private final float[] px0 = new float[10], py0 = new float[10];   /* última posição do dedo */
    private boolean zoneOn(int z) { for (int q : zone) if (q == z) return true; return false; }
    private boolean trickOn(int i) { return zoneOn(Z_TRICK + i); }
    private boolean variationOn(int i) { for (int d = 0; d < zone.length; d++) if (zone[d] == Z_TRICK + i && variation[d]) return true; return false; }

    private boolean hit(Btn b, float x, float y) {
        float m = 6 * u(), dx = Math.abs(x - b.cx), dy = Math.abs(y - b.cy);
        if (b.kind == PEDALS || b.kind == TRICKS || b.kind == AUTO || b.kind == DPAD || pcKey(b) || b.kind == STICK && editing) return dx <= hw(b) + m && dy <= hh(b) + m;
        return dx * dx + dy * dy <= (hw(b) + m) * (hw(b) + m);
    }
    private Btn find(int scr, float x, float y) {
        Btn best = null; float bd = 1e9f;
        for (Btn b : screens[scr]) {
            if (b.kind == STICK && !editing || !shown(b) || !editing && video != 0 && b.mask != B_B || !hit(b, x, y)) continue;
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
        touching = act != MotionEvent.ACTION_UP && act != MotionEvent.ACTION_CANCEL;
        /* câmera escondida: o toque no canto só traz os botões, para não congelar a corrida sem querer */
        if (act == MotionEvent.ACTION_DOWN) { waking = away && (cur == MENUS || find(cur, e.getX(), e.getY()) == photo); if (waking) buzz(); }
        wake();
        if (waking) { if (!touching) waking = false; return true; }
        switch (act) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int id = e.getPointerId(idx);
                if (id >= owner.length) break;
                float x = e.getX(idx), y = e.getY(idx);
                Btn b = find(cur, x, y);
                if (b != null) { owner[id] = b; press(b, id, x, y); }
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
                    if (id >= owner.length || owner[id] == null) continue;
                    /* deslize rápido: as posições no meio do caminho também contam */
                    for (int h = 0; h < e.getHistorySize(); h++) drag(owner[id], id, e.getHistoricalX(i, h), e.getHistoricalY(i, h));
                    drag(owner[id], id, x, y);
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int id = e.getPointerId(idx);
                if (id == camPtr) { camPtr = -1; camX = camY = 0; }
                if (id == stickPtr) { stickPtr = -1; stickX = stickY = 0; }
                if (id < owner.length && owner[id] != null) { Btn b = owner[id]; owner[id] = null; zone[id] = Z_NONE; variation[id] = back[id] = false; release(b); }
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                dropAll();
                break;
        }
        send();
        /* redesenhar custa: só quando algo muda, e a bolinha do analógico andando
           (o caso de todo quadro da corrida) no máximo 30 vezes por segundo */
        boolean stickMoved = visualStick();
        if (visualChanged()) { removeCallbacks(redraw); redrawSet = false; redrawAt = SystemClock.uptimeMillis(); moveKnob(); invalidate(); }
        else if (stickMoved && !redrawSet) { redrawSet = true; postDelayed(redraw, Math.max(0, redrawAt + 33 - SystemClock.uptimeMillis())); }
        return true;
    }

    private void press(Btn b, int id, float x, float y) {
        buzz();
        b.down = true;
        switch (b.kind) {
            case PEDALS: back[id] = false; zone[id] = pedalAt(y, Z_NONE); latch(maskOf(zone[id])); break;
            case TRICKS: {   /* a manobra mais perto do dedo */
                int best = 0;
                for (int i = 1; i < 4; i++) if (Math.abs(y - trickY(i)) < Math.abs(y - trickY(best))) best = i;
                startTrick(id, best); slid[id] = false; tx0[id] = x; ty0[id] = y;
                break; }
            case DPAD: drag(b, id, x, y); break;
            case AUTO:
                autoOn = !autoOn;
                prefs.edit().putBoolean("tc_auto", autoOn).apply();
                MainActivity.jlog("toque: AUTO " + (autoOn ? "ligado" : "desligado"));
                lastVis = -1;
                break;
            case KB: if (host != null) post(() -> host.onKeyboard()); break;
            case PHOTO: if (host != null) post(() -> host.onPhoto()); break;
            default: break;
        }
        if (b.kind == PEDALS || b.kind == TRICKS) { px0[id] = x; py0[id] = y; } else latch(b.mask);
    }
    private int maskOf(int z) { return z == Z_NITRO ? B_X : z >= Z_TRICK ? T_MASK[z - Z_TRICK] : 0; }
    private float trickY(int i) { return tricks.cy + T_Y[i] * k(tricks); }
    private void startTrick(int id, int i) { zone[id] = Z_TRICK + i; variation[id] = back[id] = false; latch(T_MASK[i]); }
    /* zona do pedal na altura y; folga de 6 u para não ficar trocando na divisa */
    private int pedalAt(float y, int old) {
        float d = (y - pedals.cy) / k(pedals);
        if (autoOn) return d < P_AUTO + (old == Z_NITRO ? 6 : old == Z_BRAKE ? -6 : 0) ? Z_NITRO : Z_BRAKE;
        return d < P_NITRO + (old == Z_NITRO ? 6 : 0) ? Z_NITRO : d > P_BRAKE - (old == Z_BRAKE ? 6 : 0) ? Z_BRAKE : Z_GAS;
    }
    /* distância do ponto (cx, cy) ao caminho do dedo desde a última posição */
    private static float pathDist(float x0, float y0, float x1, float y1, float cx, float cy) {
        float dx = x1 - x0, dy = y1 - y0, l = dx * dx + dy * dy;
        float t = l > 0 ? Math.max(0, Math.min(1, ((cx - x0) * dx + (cy - y0) * dy) / l)) : 0;
        return (float) Math.hypot(x0 + t * dx - cx, y0 + t * dy - cy);
    }
    /* dedo que começou numa das barras: muda de pedal, passa para a manobra e volta */
    private void slideBars(int id, float x, float y) {
        int z = zone[id], n = z;
        if (z < Z_TRICK) {
            /* entrou no desenho de uma manobra? O caminho em diagonal até o A passa
               perto do B, por isso vale o círculo e não a barra inteira. Se o deslize
               cruzou dois, fica o mais perto de onde o dedo está */
            int hit = -1; float bd = 1e9f;
            for (int i = 0; i < 4; i++) {
                if (pathDist(px0[id], py0[id], x, y, tricks.cx, trickY(i)) > T_R * k(tricks)) continue;
                float d = (float) Math.hypot(x - tricks.cx, y - trickY(i));
                if (d < bd) { bd = d; hit = i; }
            }
            if (hit >= 0) { startTrick(id, hit); slid[id] = true; tx0[id] = tricks.cx; ty0[id] = trickY(hit); n = zone[id]; }
            else {
                n = pedalAt(y, z);
                /* quem volta do A chega na altura do freio: acelera até o dedo passar pelo acelerador */
                if (back[id]) { if (n == Z_GAS) back[id] = false; else n = Z_GAS; }
                if (n != z) { zone[id] = n; latch(maskOf(n)); }
            }
        }
        if (n >= Z_TRICK) {
            /* com AUTO não há acelerador para onde voltar: o arrasto é sempre variação */
            if (z >= Z_TRICK && !autoOn && Math.abs(x - pedals.cx) <= hw(pedals) && Math.abs(y - pedals.cy) <= hh(pedals)) {
                zone[id] = n = Z_GAS; variation[id] = false; back[id] = true;
            } else if (n != Z_TRICK + STAR) {
                /* a volta tem folga, para não ficar trocando na divisa */
                float dx = x - tx0[id], dy = y - ty0[id], r = slid[id] ? T_R * k(tricks) : T_VAR * u();
                boolean v = Math.hypot(dx, dy) > r * (variation[id] ? 0.7f : 1);
                /* quem veio do acelerador e está voltando para ele não quer a variação */
                if (v && slid[id] && !autoOn && !variation[id] && dx * (pedals.cx - tricks.cx) > 0 && Math.abs(dx) > Math.abs(dy)) v = false;
                if (v != variation[id]) { variation[id] = v; if (n == z) buzz(); }
            }
        }
        if (n != z) buzz();
        px0[id] = x; py0[id] = y;
    }
    private void drag(Btn b, int id, float x, float y) {
        if (b.kind == PEDALS || b.kind == TRICKS) {
            slideBars(id, x, y);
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
    private void latch(int mask) {
        if (mask == 0) return;
        latchMask = mask; latchEnd = SystemClock.uptimeMillis() + 90;
        ui.postDelayed(this::send, 95);
    }

    private int lastVis = -1, lastStick;
    private long redrawAt; private boolean redrawSet;
    private final Runnable redraw = () -> { redrawSet = false; redrawAt = SystemClock.uptimeMillis(); if (!moveKnob()) invalidate(); };
    private boolean visualStick() {
        int h = Math.round(stickX * 40) * 101 + Math.round(stickY * 40);
        if (h == lastStick) return false;
        lastStick = h;
        return true;
    }
    private boolean visualChanged() {
        int h = 17;
        for (Btn b : all) h = h * 31 + (b.down ? 1 : 0);
        for (int i = 0; i < zone.length; i++) h = h * 31 + zone[i] * 2 + (variation[i] ? 1 : 0);
        h = h * 31 + stickPtr;
        if (h == lastVis) return false;
        lastVis = h;
        return true;
    }

    private void dropAll() {
        for (int i = 0; i < owner.length; i++) { owner[i] = null; zone[i] = Z_NONE; variation[i] = back[i] = false; }
        stickPtr = -1; stickX = stickY = 0; camPtr = -1; camX = camY = 0;
        knob.setVisibility(GONE);
        latchMask = 0; lastVis = -1;
        for (Btn b : all) b.down = false;
    }
    void releaseAll() { dropAll(); idle = true; send(); idle = false; invalidate(); }
    private boolean idle;

    private int lastMask, lastLx, lastLy, lastLt, lastRt, lastRx, lastRy;
    private void send() {
        int mask = 0, lt = 0, rt = 0, lx = 0, ly = 0, rx = 0, ry = 0;
        /* menu aberto, edição ou botões escondidos (controle em uso): tudo solto */
        if (!idle && !frozen && !editing && getVisibility() == VISIBLE) {
            for (Btn b : all) if (b.down) mask |= b.mask;
            for (int i = 0; i < zone.length; i++) {
                mask |= maskOf(zone[i]);
                if (variation[i]) mask |= B_LB;
                if (zone[i] == Z_BRAKE) lt = 255;
                if (!autoOn && (zone[i] == Z_GAS || zone[i] == Z_NITRO)) rt = 255;
                if (zone[i] == Z_GAS || zone[i] == Z_NITRO) mask |= 0x10000;   /* o dedo está no acelerador (B_GAS, input_pad.c) */
            }
            if (latchMask != 0 && SystemClock.uptimeMillis() < latchEnd) mask |= latchMask;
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
       botões. Abas Corrida e Menus. */
    private int tab;
    private Btn chosen, dragB; private float dragOx, dragOy, downX, downY; private boolean dragMoved;
    private int slider = -1;
    private Bitmap dirt, strip;
    private static final float S_MIN = 0.5f, S_MAX = 1.5f, A_MIN = 0.1f;

    void startEdit() {
        wake();
        releaseAll();
        tab = cur;
        frozen = false; preview = -1;
        editing = true;
        if (onlyB) { onlyB = false; arrange(); }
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

    private static String english(String id) {
        switch (id) {
            case "analogico": return "analog stick";
            case "pedais": return "nitro, gas and brake";
            case "manobras": return "tricks";
            case "pausa": return "pause";
            case "auto": return "AUTO (tap to toggle)";
            case "direcional": return "D-pad";
            case "teclado": return "keyboard";
            case "foto": return "photo mode";
            default: return id.substring(id.length() - 1).toUpperCase(java.util.Locale.ROOT);   /* menu_a = A */
        }
    }
    private String chosenName() {
        if (chosen == null) return Lang.s("Toque num botão e arraste", "Touch a button and drag it");
        String n = Lang.en ? english(chosen.id) : chosen.name;
        if (chosen.kind == FACE && style == PC) n = PCK[faceIndex(chosen.mask)];
        else if (chosen.kind == FACE && style == PS) n = chosen.mask == B_A ? "✕" : chosen.mask == B_B ? "○" : chosen.mask == B_X ? "□" : "△";
        return Lang.s("Botão escolhido: ", "Selected button: ") + n;
    }

    private void drawEditor(Canvas c) {
        float s = u(), X = px(), Y = py();
        p.setAlpha(255);
        rf.set(X, Y, X + 500 * s, Y + 380 * s);
        if (dirt != null) { p.setFilterBitmap(true); p.setColor(Color.WHITE); c.drawBitmap(dirt, null, rf, p); }
        else { p.setStyle(Paint.Style.FILL); p.setColor(Color.rgb(58, 43, 30)); c.drawRoundRect(rf, 12 * s, 12 * s, p); }
        p.setStyle(Paint.Style.FILL);
        p.setShadowLayer(2 * s, 1.5f * s, 1.5f * s, Color.argb(210, 0, 0, 0));
        for (int i = 0; i < tabs().length; i++) {
            float tx = X + (185 + i * 130) * s, ty = Y + 52 * s;
            if (i == tab && strip != null) {
                p.clearShadowLayer(); p.setColor(Color.WHITE);
                rf.set(tx - 62 * s, ty - 22 * s, tx + 62 * s, ty + 22 * s);
                c.drawBitmap(strip, new Rect(100, 0, Math.min(472, strip.getWidth()), strip.getHeight()), rf, p);
                p.setColor(Color.argb(64, 0, 0, 0)); c.drawRect(rf, p);
                p.setShadowLayer(2 * s, 1.5f * s, 1.5f * s, Color.argb(210, 0, 0, 0));
            }
            p.setColor(i == tab ? CREAM : Color.rgb(185, 169, 143));
            center(c, tabs()[i], tx, ty, 20 * s);
        }
        p.setTextAlign(Paint.Align.LEFT); p.setTextSize(17 * s); p.setColor(AMBER);
        c.drawText(chosenName(), X + 44 * s, Y + 106 * s, p);
        String[] n = { Lang.s("Tamanho deste botão", "Size of this button"), Lang.s("Tamanho de todos", "Size of all"), Lang.s("Opacidade", "Opacity") };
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
        p.setColor(CREAM); center(c, Lang.s("Restaurar padrão", "Restore default"), rf.centerX(), rf.centerY(), 17 * s);
        btnRect(1); p.setColor(SideMenu.C_ON); c.drawRoundRect(rf, 10 * s, 10 * s, p);
        p.setColor(Color.rgb(20, 33, 13)); center(c, Lang.s("Salvar", "Save"), rf.centerX(), rf.centerY(), 18 * s);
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
                if (chosen != null && shown(chosen) && hit(chosen, x, y)) { dragB = chosen; }
                else if (ix >= 0 && ix <= 500 && iy >= 0 && iy <= 380) {
                    if (iy >= 22 && iy <= 82) for (int i = 0; i < tabs().length; i++) if (Math.abs(ix - 185 - i * 130) <= 62) { tab = i; chosen = null; invalidate(); return true; }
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
