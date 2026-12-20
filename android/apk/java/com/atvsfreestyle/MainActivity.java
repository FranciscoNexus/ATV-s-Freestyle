package com.atvsfreestyle;

import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Environment;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;

import org.libsdl.app.SDLActivity;

/* Atividade do jogo: o SDL cria a superfície, lê toque e controles e chama
   SDL_main (o main do runtime) na libmain.so. A pasta do jogo vem da
   LauncherActivity (ATV_GAME_DIR); save e logs nas pastas escolhidas no passo a passo.

   Menu lateral do app: Select no controle, botão voltar do Android ou arrastar
   o dedo a partir da borda esquerda congelam o jogo e abrem o menu (painel de
   desempenho, medição, sair; atalho e troca de pasta ficam
   no toque longo do ícone). Start fica com o jogo (Esc). */
public class MainActivity extends SDLActivity {
    static native void nativeSetMenu(boolean open);

    private HudOverlay hud;
    private TouchControls touch;
    private final android.os.Handler ui = new android.os.Handler(android.os.Looper.getMainLooper());
    private LinearLayout menu;
    private TextView hudItem;
    private boolean menuOpen;
    private float dp;
    private SharedPreferences prefs;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        prefs = getSharedPreferences(LauncherActivity.PREFS, MODE_PRIVATE);
        String dir = prefs.getString(LauncherActivity.KEY_DIR, "");
        File logs = LauncherActivity.logsDir(this);
        logs.mkdirs();
        File save = LauncherActivity.saveDir(this);
        save.mkdirs();
        try {
            android.system.Os.setenv("ATV_GAME_DIR", dir, true);
            if (logs.isDirectory() && logs.canWrite()) { android.system.Os.setenv("ATV_LOG_DIR", logs.getAbsolutePath(), true); HudOverlay.logDir = logs.getAbsolutePath(); }
            if (save.isDirectory() && save.canWrite()) android.system.Os.setenv("ATV_SAVE_DIR", save.getAbsolutePath(), true);
            if (prefs.getBoolean("prof", false)) android.system.Os.setenv("ATV_PROF", "2000", true);
            /* 0.29 deixou "Ritmo estável" salvo como ligado; a partir da 0.31 começa desligado */
            if (prefs.getInt("pacing_ver", 0) < 31) prefs.edit().putBoolean("pacing", false).putInt("pacing_ver", 31).apply();
            android.system.Os.setenv("ATV_PACING", prefs.getBoolean("pacing", false) ? "1" : "0", true);
            android.system.Os.setenv("ATV_PAD_STYLE", padStyleEffective(), true);
            int tier = Hardware.tier(this, prefs);
            android.system.Os.setenv("ATV_DEF_TIER", Integer.toString(tier), true);
            if (Recomp.available(this)) {   /* versão final: código traduzido no aparelho */
                String xd = Recomp.dir(this).getAbsolutePath();
                android.system.Os.setenv("ATV_XL_ANALYSIS", xd, true);
                android.system.Os.setenv("ATV_XL_CACHE", xd, true);
            }
            try {   /* tamanho real da tela (o SDL ainda não sabe quando o jogo pede a lista de resoluções) */
                android.graphics.Point sz = new android.graphics.Point();
                getWindowManager().getDefaultDisplay().getRealSize(sz);
                if (sz.x > 0 && sz.y > 0) android.system.Os.setenv("ATV_SCREEN", sz.x + "x" + sz.y, true);
            } catch (Throwable e) { }
            android.system.Os.setenv("ATV_GPU_NAME", prefs.getString("gpu", "") + " | RAM " + prefs.getLong("ram_gb", 0) + " GB", true);
        } catch (Throwable e) { }
        super.onCreate(savedInstanceState);
        dp = getResources().getDisplayMetrics().density;
        /* usa também a área do furo da câmera: imagem na tela inteira */
        try {
            android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        } catch (Throwable e) { }
        try {
            touch = new TouchControls(this, prefs);
            touch.setHost(this::onTouchEditDone);
            touch.setSwapListener(l -> { manualLayout = l; manualAtState = lastRaceState; });
            touch.setKbListener(this::showTextEntry);
            addContentView(touch, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            touch.setVisibility(touchWanted() && !controllerConnected() ? View.VISIBLE : View.GONE);
            ui.postDelayed(layoutPoll, 500);
        } catch (Throwable e) { touch = null; }
        try {
            hud = new HudOverlay(this);
            hud.setVisibility(prefs.getBoolean("hud", true) ? View.VISIBLE : View.GONE);
            addContentView(hud, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.START));
            hud.setColumn(prefs.getBoolean("hud_col", false));
            hud.setListener((col, x, y) -> prefs.edit().putBoolean("hud_col", col)
                .putFloat("hud_x", x).putFloat("hud_y", y).apply());
            /* posição salva; na primeira vez, centralizado no topo */
            hud.post(() -> {
                View p = (View) hud.getParent();
                float dx = p != null ? (p.getWidth() - hud.getWidth()) / 2f : 0;
                hud.clampTo(prefs.getFloat("hud_x", dx), prefs.getFloat("hud_y", 0));
            });
            addContentView(edgeStrip(), new FrameLayout.LayoutParams((int) (18 * dp), ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
            skipIcon = new SkipView(this);
            skipIcon.setVisibility(View.GONE);
            addContentView(skipIcon, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            ui.postDelayed(skipPoll, 1000);
            buildMenu();
        } catch (Exception e) { }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "dxvk_d3d9", "main" };
    }

    /* faixa invisível na borda esquerda: arrastar para a direita abre o menu */
    private View edgeStrip() {
        View v = new View(this);
        v.setOnTouchListener(new View.OnTouchListener() {
            float x0;
            @Override public boolean onTouch(View view, MotionEvent e) {
                if (e.getActionMasked() == MotionEvent.ACTION_DOWN) { x0 = e.getRawX(); return true; }
                if (e.getActionMasked() == MotionEvent.ACTION_MOVE && !menuOpen && e.getRawX() - x0 > 40 * dp) { openMenu(); return true; }
                return true;
            }
        });
        return v;
    }

    private TextView item(String text, View.OnClickListener l) {
        TextView t = new TextView(this);
        t.setText(text);
        t.setTextColor(Color.WHITE);
        t.setTextSize(17);
        int p = (int) (14 * dp);
        t.setPadding(p, p, p, p);
        t.setFocusable(true);
        t.setClickable(true);
        GradientDrawable sel = new GradientDrawable();
        sel.setCornerRadius(8 * dp);
        sel.setColor(Color.TRANSPARENT);
        t.setBackground(sel);
        t.setOnClickListener(l);
        menu.addView(t, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        return t;
    }

    private void buildMenu() {
        menu = new LinearLayout(this);
        menu.setOrientation(LinearLayout.VERTICAL);
        int p = (int) (16 * dp);
        menu.setPadding(p, p, p, p);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.argb(235, 20, 22, 26));
        menu.setBackground(bg);
        TextView title = new TextView(this);
        title.setText("ATV's Freestyle");
        title.setTextColor(Color.rgb(120, 200, 255));
        title.setTextSize(20);
        title.setPadding((int) (14 * dp), 0, 0, (int) (10 * dp));
        menu.addView(title);
        item("Continuar", v -> closeMenu());
        hudItem = item(hudLabel(), v -> {
            boolean on = !prefs.getBoolean("hud", true);
            prefs.edit().putBoolean("hud", on).apply();
            hudItem.setText(hudLabel());   /* aparece/some ao fechar o menu */
        });
        profItem = item(profLabel(), v -> {
            prefs.edit().putBoolean("prof", !prefs.getBoolean("prof", false)).apply();
            profItem.setText(profLabel());
        });
        pacingItem = item(pacingLabel(), v -> {
            prefs.edit().putBoolean("pacing", !prefs.getBoolean("pacing", false)).apply();
            pacingItem.setText(pacingLabel());
        });
        padItem = item(padLabel(), v -> {
            /* automático -> PC -> Xbox -> PlayStation -> automático */
            String[] order = { "auto", "pc", "xbox", "ps" };
            String cur = prefs.getString("pad_style", "auto");
            int i = 0; while (i < order.length && !order[i].equals(cur)) i++;
            String next = order[(i + 1) % order.length];
            prefs.edit().putString("pad_style", next).apply();
            try { android.system.Os.setenv("ATV_PAD_STYLE", padStyleEffective(), true); } catch (Exception e) { }
            padItem.setText(padLabel());
        });
        /* filtro de cor: fora do menu por enquanto, imagem sempre original */
        prefs.edit().putInt("grade", 0).apply();
        applyGrade();
        shadowItem = item(shadowLabel(), v -> {
            int k = (prefs.getInt("sombra", 0) + 1) % 3;
            prefs.edit().putInt("sombra", k).apply();
            applyShadow();
            shadowItem.setText(shadowLabel());
        });
        applyShadow();
        fpsItem = item(fpsLabel(), v -> {
            int cur = prefs.getInt("fps_lim", 120), i = 0;
            while (i < FPS_OPTS.length && FPS_OPTS[i] != cur) i++;
            prefs.edit().putInt("fps_lim", FPS_OPTS[(i + 1) % FPS_OPTS.length]).apply();
            applyFps();
            fpsItem.setText(fpsLabel());
        });
        applyFps();
        touchItem = item(touchLabel(), v -> {
            boolean on = !prefs.getBoolean("tc_on", true);
            prefs.edit().putBoolean("tc_on", on).apply();
            touchItem.setText(touchLabel());
            if (touch != null) { touch.releaseAll(); touch.setVisibility(on ? View.VISIBLE : View.GONE); }
        });
        layoutItem = item(layoutLabel(), v -> {
            /* automático -> corrida -> menus -> automático */
            int m = (prefs.getInt("tc_layout", 0) + 1) % 3;
            prefs.edit().putInt("tc_layout", m).apply();
            if (touch != null && m > 0) touch.setLayout(m - 1);
            layoutItem.setText(layoutLabel());
        });
        item("Editar controles de toque", v -> editTouch());
        hapticItem = item(hapticLabel(), v -> {
            boolean on = !prefs.getBoolean("tc_haptic", true);
            prefs.edit().putBoolean("tc_haptic", on).apply();
            if (touch != null) touch.setHaptic(on);
            hapticItem.setText(hapticLabel());
        });
        item("Sair do jogo", v -> quit());
        /* rolagem por toque quando as opções não cabem na altura da tela */
        panel = new ScrollView(this);
        panel.setBackground(bg);
        panel.setFillViewport(true);
        panel.setVerticalScrollBarEnabled(true);
        menu.setBackground(null);
        panel.addView(menu, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        panel.setVisibility(View.GONE);
        addContentView(panel, new FrameLayout.LayoutParams((int) (300 * dp), ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
    }

    private TextView fpsItem;
    private TextView profItem, pacingItem, padItem, gradeItem, shadowItem, touchItem, layoutItem, hapticItem;

    /* ---------- controles de toque ---------- */
    private boolean touchWanted() { return prefs.getBoolean("tc_on", true); }
    private String touchLabel() { return "Controles de toque: " + (touchWanted() ? "ligados (somem ao usar um controle)" : "desligados"); }
    private String layoutLabel() {
        int m = prefs.getInt("tc_layout", 0);
        return "Layout dos botões: " + (m == 0 ? "automático (corrida/menus)" : m == 1 ? "sempre o de corrida" : "sempre o de menus");
    }
    private String hapticLabel() { return "Vibrar ao tocar nos botões: " + (prefs.getBoolean("tc_haptic", true) ? "ligado" : "desligado"); }

    /* layout automático: corrida desde o começo da corrida até o "Finished";
       menus no resto. Parado enquanto o jogo está congelado. */
    /* caixa de texto acima do teclado do celular; OK ou Enter manda o texto
       para o jogo como teclas (apaga o que havia, digita e confirma com Enter) */
    private LinearLayout textBox;
    private void showTextEntry() {
        if (textBox != null) return;
        final android.widget.EditText et = new android.widget.EditText(this);
        et.setSingleLine(true);
        et.setTextColor(Color.BLACK);
        et.setTextSize(18);
        et.setHint("Digite e toque em OK");
        et.setImeOptions(android.view.inputmethod.EditorInfo.IME_ACTION_DONE | android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        et.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        et.setFilters(new android.text.InputFilter[] { new android.text.InputFilter.LengthFilter(24) });
        GradientDrawable eb = new GradientDrawable(); eb.setColor(Color.WHITE); eb.setCornerRadius(8 * dp);
        et.setBackground(eb);
        int pp = (int) (10 * dp); et.setPadding(pp, pp, pp, pp);
        textBox = new LinearLayout(this);
        textBox.setOrientation(LinearLayout.HORIZONTAL);
        textBox.setPadding(pp, pp, pp, pp);
        GradientDrawable bb = new GradientDrawable(); bb.setColor(Color.argb(235, 20, 22, 26));
        textBox.setBackground(bb);
        textBox.addView(et, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        TextView ok = new TextView(this); ok.setText("OK"); ok.setTextColor(Color.WHITE); ok.setTextSize(18);
        ok.setPadding(2 * pp, pp, 2 * pp, pp);
        TextView cancel = new TextView(this); cancel.setText("Cancelar"); cancel.setTextColor(Color.rgb(180, 180, 190)); cancel.setTextSize(16);
        cancel.setPadding(pp, pp, pp, pp);
        textBox.addView(ok); textBox.addView(cancel);
        addContentView(textBox, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP));
        final Runnable done = () -> {
            String t = et.getText().toString();
            closeTextEntry(et);
            if (t.length() > 0) try { TouchControls.nativeType(t); } catch (Throwable e) { }
        };
        ok.setOnClickListener(v -> done.run());
        cancel.setOnClickListener(v -> closeTextEntry(et));
        et.setOnEditorActionListener((v, id, ev) -> { done.run(); return true; });
        et.requestFocus();
        et.postDelayed(() -> {
            android.view.inputmethod.InputMethodManager im = (android.view.inputmethod.InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
            et.requestFocus();
            boolean shown = false;
            if (android.os.Build.VERSION.SDK_INT >= 30) try {
                android.view.WindowInsetsController wc = et.getWindowInsetsController();
                if (wc != null) { wc.show(android.view.WindowInsets.Type.ime()); shown = true; }
            } catch (Throwable e) { }
            if (im != null) shown |= im.showSoftInput(et, 0);
            jlog("teclado pedido: " + (shown ? "ok" : "falhou"));
        }, 150);
    }
    private void closeTextEntry(View et) {
        android.view.inputmethod.InputMethodManager im = (android.view.inputmethod.InputMethodManager) getSystemService(INPUT_METHOD_SERVICE);
        if (im != null) im.hideSoftInputFromWindow(et.getWindowToken(), 0);
        if (textBox != null) { ((ViewGroup) textBox.getParent()).removeView(textBox); textBox = null; }
        if (mSurface != null) mSurface.requestFocus();
    }

    /* Aviso "Press ESC to skip" dos vídeos antes da corrida: o runtime tira o
       texto do dicionário inglês e diz quando há vídeo na apresentação da
       corrida; aqui desenhamos "Press (A) to skip" inteiro, texto e botão
       juntos, com o botão do controle (A verde ou ✕) recortado da imagem
       circle_buttons do próprio jogo (Common.textures, 128x64, 32 bits). */
    private SkipView skipIcon;
    private String skipStyle;
    private boolean skipShown;
    static final float SKIP_X0 = 0.106f, SKIP_W = 0.1105f, SKIP_Y = 0.873f, SKIP_D = 0.0135f;
    static final class SkipView extends View {
        android.graphics.Bitmap btn;
        final android.graphics.Paint tp = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG),
                                     bp = new android.graphics.Paint(android.graphics.Paint.FILTER_BITMAP_FLAG);
        SkipView(android.content.Context c) {
            super(c);
            tp.setColor(Color.WHITE);
            tp.setTypeface(android.graphics.Typeface.create(android.graphics.Typeface.SANS_SERIF, android.graphics.Typeface.BOLD_ITALIC));
        }
        @Override protected void onDraw(android.graphics.Canvas cv) {
            int w = getWidth(), h = getHeight();
            if (btn == null || w <= 0) return;
            float d = w * SKIP_D, gapW = d * 0.35f;
            /* tamanho do texto para o conjunto ocupar a mesma largura do aviso original */
            tp.setTextSize(100f);
            float a = tp.measureText("Press"), b = tp.measureText("to skip");
            float ts = 100f * (w * SKIP_W - d - 2 * gapW) / (a + b);
            tp.setTextSize(ts);
            tp.setShadowLayer(ts * 0.12f, ts * 0.05f, ts * 0.07f, Color.argb(220, 0, 0, 0));
            float cy = h * SKIP_Y, base = cy - (tp.ascent() + tp.descent()) / 2f;
            float x = w * SKIP_X0;
            cv.drawText("Press", x, base, tp);
            x += tp.measureText("Press") + gapW;
            cv.drawBitmap(btn, null, new android.graphics.RectF(x, cy - d / 2f, x + d, cy + d / 2f), bp);
            x += d + gapW;
            cv.drawText("to skip", x, base, tp);
        }
    }
    private android.graphics.Bitmap loadButton(String style) {
        String dir = prefs.getString(LauncherActivity.KEY_DIR, "");
        File f = new File(dir, "Data/UI/Common/Textures/Common.textures");
        if (!f.isFile()) {   /* nomes de pasta com outra caixa */
            File cur = new File(dir);
            for (String part : new String[] {"Data", "UI", "Common", "Textures", "Common.textures"}) {
                File nx = null; String[] ls = cur.list();
                if (ls != null) for (String n : ls) if (n.equalsIgnoreCase(part)) { nx = new File(cur, n); break; }
                if (nx == null) return null;
                cur = nx;
            }
            f = cur;
        }
        try (java.io.RandomAccessFile r = new java.io.RandomAccessFile(f, "r")) {
            int n = (int) Math.min(r.length(), 4 << 20);
            byte[] b = new byte[n]; r.readFully(b);
            for (int i = 0; i + 128 + 128 * 64 * 4 <= n; i++) {
                if (b[i] != 'D' || b[i + 1] != 'D' || b[i + 2] != 'S' || b[i + 3] != ' ') continue;
                java.nio.ByteBuffer h = java.nio.ByteBuffer.wrap(b, i, 128).order(java.nio.ByteOrder.LITTLE_ENDIAN);
                int hh = h.getInt(i + 12), ww = h.getInt(i + 16), pf = h.getInt(i + 80), bits = h.getInt(i + 88);
                if (ww != 128 || hh != 64 || (pf & 0x40) == 0 || bits != 32) continue;
                /* linha 0: Y B A X; linha 1: ○ □ △ ✕ (células de 32 px) */
                int cx = style.equals("ps") ? 3 : 2, cy = style.equals("ps") ? 1 : 0;
                int[] px = new int[32 * 32];
                for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) {
                    int o = i + 128 + ((cy * 32 + y) * 128 + cx * 32 + x) * 4;
                    px[y * 32 + x] = (b[o] & 255) | (b[o + 1] & 255) << 8 | (b[o + 2] & 255) << 16 | (b[o + 3] & 255) << 24;
                }
                jlog("aviso de pular vídeo: botão " + style + " tirado de " + f.getName());
                return android.graphics.Bitmap.createBitmap(px, 32, 32, android.graphics.Bitmap.Config.ARGB_8888);
            }
        } catch (Throwable e) { jlog("aviso de pular vídeo: falha lendo Common.textures: " + e); }
        return null;
    }
    private final Runnable skipPoll = new Runnable() {
        @Override public void run() {
            try {
                String st = padStyleEffective();
                boolean want = !st.equals("pc") && !menuOpen && TouchControls.nativeSkipPrompt() != 0;
                if (want && !st.equals(skipStyle)) {
                    skipIcon.btn = loadButton(st);
                    skipStyle = st;
                    skipIcon.invalidate();
                }
                if (want && skipIcon.btn == null) want = false;
                if (want != skipShown) {
                    skipIcon.setVisibility(want ? View.VISIBLE : View.GONE);
                    skipShown = want;
                    jlog("aviso de pular vídeo: " + (want ? "mostrado" : "escondido"));
                }
            } catch (Throwable e) { }
            ui.postDelayed(this, 100);
        }
    };

    private int manualLayout = -1, manualAtState, lastRaceState;
    private boolean lastTextActive;
    private final Runnable layoutPoll = new Runnable() {
        @Override public void run() {
            try {
                if (touch != null && !menuOpen && !touch.isEditing()) {
                    int m = prefs.getInt("tc_layout", 0);
                    int rs = TouchControls.nativeRaceState();
                    lastRaceState = rs;
                    /* troca manual (🔄) vale até a corrida começar ou terminar */
                    if (manualLayout >= 0 && rs != manualAtState) manualLayout = -1;
                    if (manualLayout >= 0) touch.setLayout(manualLayout);
                    else if (m == 0) touch.setLayout(rs == 1 ? 0 : 1);
                    else touch.setLayout(m - 1);
                }
                boolean ta = TouchControls.nativeTextActive() != 0;
                if (touch != null) touch.setTextActive(ta);
                /* caixa de texto do jogo abriu (nome do quadriciclo etc.): abre o
                   teclado sozinho, também com controle conectado */
                if (ta && !lastTextActive && !menuOpen && (touch == null || !touch.isEditing())) {
                    jlog("caixa de texto do jogo aberta: abrindo o teclado");
                    showTextEntry();
                }
                if (!ta && lastTextActive && textBox != null) { jlog("caixa de texto do jogo fechada: fechando o teclado"); closeTextEntry(textBox); }
                lastTextActive = ta;
            } catch (Throwable e) { }
            ui.postDelayed(this, 250);
        }
    };

    /* edição: fecha o painel mas mantém o jogo congelado até Salvar */
    private void editTouch() {
        if (touch == null) return;
        menuOpen = false;
        panel.animate().translationX(-300 * dp).setDuration(150).withEndAction(() -> panel.setVisibility(View.GONE)).start();
        touch.setVisibility(View.VISIBLE);
        touch.startEdit();
    }
    private void onTouchEditDone() {
        try { nativeSetMenu(false); } catch (Throwable e) { }
        if (hud != null) hud.setVisibility(prefs.getBoolean("hud", true) ? View.VISIBLE : View.GONE);
        if (touch != null) touch.setVisibility(touchWanted() ? View.VISIBLE : View.GONE);
    }

    /* controle físico em uso: os botões de toque somem; voltam ao tocar na tela */
    private static boolean fromPad(android.view.InputEvent e) {
        android.view.InputDevice d = e.getDevice();
        if (d == null || d.isVirtual()) return false;
        int s = e.getSource();
        return (s & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
            || (s & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK
            || (s & android.view.InputDevice.SOURCE_DPAD) == android.view.InputDevice.SOURCE_DPAD && e instanceof KeyEvent
               && KeyEvent.isGamepadButton(((KeyEvent) e).getKeyCode());
    }
    private void padUsed(android.view.InputEvent e) {
        if (touch != null && touch.getVisibility() == View.VISIBLE && !touch.isEditing() && fromPad(e)) {
            touch.releaseAll();
            touch.setVisibility(View.GONE);
        }
    }
    @Override
    public boolean dispatchTouchEvent(MotionEvent e) {
        if (touch != null && touchWanted() && touch.getVisibility() != View.VISIBLE
            && e.getActionMasked() == MotionEvent.ACTION_DOWN && !menuOpen) touch.setVisibility(View.VISIBLE);
        return super.dispatchTouchEvent(e);
    }
    static native void nativeSetShadowBoost(float k);
    /* clareia o lado na sombra de pilotos e quadriciclos: 0 desligado, 1 leve, 2 forte */
    private void applyShadow() {
        int k = prefs.getInt("sombra", 0);
        try { nativeSetShadowBoost(k == 0 ? 0f : k == 1 ? 0.5f : 1.2f); } catch (Throwable e) { }
    }
    private String shadowLabel() {
        int k = prefs.getInt("sombra", 0);
        return "Realce na sombra: " + (k == 0 ? "desligado" : k == 1 ? "leve" : "forte");
    }
    static native void nativeSetPresentMode(int mode);

    /* ---------- limite de FPS ----------
       O jogo espera até a hora certa de cada quadro (frametime fixo) e a tela
       do celular é pedida na taxa que combina: 24, 30, 60 e 120 numa tela de
       120 Hz; 45 numa de 90 Hz. Quando a tela fica exatamente na taxa do
       limite, quem segura o ritmo é a própria tela (vsync), sem espera extra. */
    private static final int[] FPS_OPTS = { 120, 60, 45, 30, 24, 0 };
    static native void nativeSetFpsLimit(int fps);
    static native void nativeSetPanelHz(float hz);
    private String fpsLabel() {
        int f = prefs.getInt("fps_lim", 120);
        return "Limite de FPS: " + (f == 0 ? "sem limite" : f + " FPS" + (f == 24 ? " (cinema)" : ""));
    }
    private void applyFps() {
        final int f = prefs.getInt("fps_lim", 120);
        try { nativeSetFpsLimit(f); } catch (Throwable e) { }
        try {
            if (android.os.Build.VERSION.SDK_INT >= 30 && mSurface != null) {
                android.view.Surface sf = mSurface.getHolder().getSurface();
                float rate = f == 0 ? 0f : f == 45 ? 90f : (float) f;
                if (sf != null && sf.isValid())
                    sf.setFrameRate(rate, android.view.Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
            }
        } catch (Throwable e) { }
        /* a tela leva um tempo para trocar de taxa: confere depois */
        if (ui != null) {
            ui.postDelayed(this::reportPanelHz, 700);
            ui.postDelayed(this::reportPanelHz, 2500);
        }
    }
    @Override
    protected void onResume() {
        super.onResume();
        /* a superfície é recriada ao voltar ao app: pede a taxa da tela de novo */
        ui.postDelayed(() -> { if (prefs != null) applyFps(); }, 1500);
    }
    private void reportPanelHz() {
        try {
            android.view.Display d = getWindowManager().getDefaultDisplay();
            nativeSetPanelHz(d.getRefreshRate());
        } catch (Throwable e) { }
    }

    /* chamado pelo nativo: a superfície do jogo passa a ter o tamanho da
       resolução escolhida e o compositor do Android amplia para a tela.
       0x0 volta ao tamanho da tela. */
    public void setGameSurfaceSize(final int w, final int h) {
        runOnUiThread(() -> {
            try {
                if (mSurface == null) return;
                if (w > 0 && h > 0) mSurface.getHolder().setFixedSize(w, h);
                else mSurface.getHolder().setSizeFromLayout();
                ui.postDelayed(this::applyFps, 600);
            } catch (Throwable e) { }
        });
    }
    /* 0 = original, 1 = vivo (cor), 2 = vivo + nitidez */
    private void applyGrade() {
        int g = prefs.getInt("grade", 0);
        try { nativeSetPresentMode(g == 0 ? 0 : g == 1 ? 1 : 3); } catch (Throwable e) { }
    }
    private String gradeLabel() {
        int g = prefs.getInt("grade", 0);
        return "Filtro de imagem: " + (g == 0 ? "original" : g == 1 ? "vivo" : "vivo + nitidez");
    }
    /* desenho dos botões nas telas do jogo: PC (teclas), Xbox ou PlayStation.
       Automático: Xbox se houver um controle conectado ao abrir, senão PC. */
    private boolean controllerConnected() {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & android.view.InputDevice.SOURCE_GAMEPAD) == android.view.InputDevice.SOURCE_GAMEPAD
                || (s & android.view.InputDevice.SOURCE_JOYSTICK) == android.view.InputDevice.SOURCE_JOYSTICK) return true;
        }
        return false;
    }
    private Boolean padAtStart;
    private String padStyleEffective() {
        String p = prefs.getString("pad_style", "auto");
        if (!p.equals("auto")) return p;
        if (padAtStart == null) padAtStart = controllerConnected();
        /* com os controles de toque (A, B, X, Y na tela) os desenhos de Xbox combinam */
        return padAtStart || touchWanted() ? "xbox" : "pc";
    }
    private String padLabel() {
        String p = prefs.getString("pad_style", "auto");
        String e = padStyleEffective();
        String n = e.equals("xbox") ? "Xbox" : e.equals("ps") ? "PlayStation" : "PC";
        return "Botões na tela: " + (p.equals("auto") ? "automático (" + n + ")" : n) + " (vale nas próximas telas)";
    }
    private ScrollView panel;
    /* grava logs/prof.bin (onde o processador gasta tempo); vale a partir da próxima abertura */
    private String pacingLabel() { return "Ritmo estável dos quadros: " + (prefs.getBoolean("pacing", false) ? "ligado" : "desligado") + " (vale ao reabrir)"; }
    private String profLabel() { return "Medir uso do processador: " + (prefs.getBoolean("prof", false) ? "ligado" : "desligado") + " (vale ao reabrir)"; }
    private String hudLabel() { return "Painel de desempenho: " + (prefs.getBoolean("hud", true) ? "ligado" : "desligado"); }

    private void openMenu() {
        if (menu == null || menuOpen || (touch != null && touch.isEditing())) return;
        menuOpen = true;
        if (touch != null) touch.releaseAll();
        try { nativeSetMenu(true); } catch (Throwable e) { }
        /* o painel de desempenho some enquanto o menu está aberto (por cima
           dele o menu aparecia cortado) */
        if (hud != null) hud.setVisibility(View.GONE);
        /* sem animação: aberto pelo controle (fora do modo de toque), a animação
           de entrada parava no primeiro quadro no HyperOS e o menu ficava
           escondido na borda (vídeos da 0.38 e 0.39). Agora aparece direto. */
        panel.animate().cancel();
        panel.bringToFront();
        panel.setTranslationX(0);
        panel.setVisibility(View.VISIBLE);
        panel.scrollTo(0, 0);
        panel.requestLayout();
        panel.invalidate();
        jlog("menu aberto");
        if (menu.getChildCount() > 1) focusItem(1);
    }

    private void closeMenu() {
        if (menu == null || !menuOpen) return;
        menuOpen = false;
        jlog("menu fechado");
        panel.animate().cancel();
        panel.setVisibility(View.GONE);
        if (hud != null) hud.setVisibility(prefs.getBoolean("hud", true) ? View.VISIBLE : View.GONE);
        try { nativeSetMenu(false); } catch (Throwable e) { }
        View s = getWindow().getDecorView().findFocus();
        if (s != null) s.clearFocus();
        if (mSurface != null) mSurface.requestFocus();
    }

    /* sai e tira o app da lista de recentes: o pedido de remover a tarefa vai
       ao sistema antes de o processo morrer (antes o card branco ficava) */
    private void quit() {
        jlog("saindo: removendo da lista de recentes");
        try { finishAndRemoveTask(); } catch (Throwable e) { }
        ui.postDelayed(() -> android.os.Process.killProcess(android.os.Process.myPid()), 400);
    }
    /* chamado pelo jogo (Quit do menu do jogo), de outra thread */
    public void quitFromNative() { runOnUiThread(this::quit); }

    /* registro do lado Java (logs/java.log): teclas do menu, teclado, saída */
    private static java.io.Writer jl;
    static synchronized void jlog(String m) {
        try {
            if (jl == null) {
                if (HudOverlay.logDir == null) return;
                jl = new java.io.FileWriter(new java.io.File(HudOverlay.logDir, "java.log"), false);
            }
            jl.write(String.format(java.util.Locale.ROOT, "%9.2f %s%n", android.os.SystemClock.uptimeMillis() / 1000.0, m));
            jl.flush();
        } catch (Throwable e) { }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int k = e.getKeyCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        padUsed(e);
        if (touch != null && touch.isEditing() && (k == KeyEvent.KEYCODE_BACK || k == KeyEvent.KEYCODE_BUTTON_SELECT)) return true;
        if (k == KeyEvent.KEYCODE_BUTTON_SELECT || k == KeyEvent.KEYCODE_BACK) {
            android.view.InputDevice d = e.getDevice();
            boolean pad = k == KeyEvent.KEYCODE_BUTTON_SELECT;
            jlog("tecla " + KeyEvent.keyCodeToString(k) + (down ? " desce" : " sobe") + " rep " + e.getRepeatCount()
                + " scan " + e.getScanCode() + " de " + (d != null ? d.getName() : "?") + " (" + e.getDeviceId() + ")"
                + " t " + e.getEventTime() + " aperto " + e.getDownTime());
            if (down && e.getRepeatCount() == 0) {
                /* 0.38: o GameSir G8 mandou um segundo "Select desce" ao soltar o
                   botão (~0,5 s depois), e o menu abria e fechava. No controle o
                   Select agora só abre; fecha com B ou "Continuar". O voltar do
                   Android continua abrindo e fechando. */
                if (!menuOpen) openMenu();
                else if (!pad) closeMenu();
            }
            return true;
        }
        if (menuOpen) {
            /* com o menu aberto, o controle navega nele: direcional move, A confirma, B fecha */
            if (k == KeyEvent.KEYCODE_BUTTON_B) { if (down) closeMenu(); return true; }
            if (k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_BUTTON_START || k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER) {
                if (down && e.getRepeatCount() == 0) { View f = menu.getChildAt(sel); if (f != null) f.performClick(); }
                return true;
            }
            if (k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_DOWN) {
                if (down) {
                    int i = sel + (k == KeyEvent.KEYCODE_DPAD_DOWN ? 1 : -1);
                    if (i < 1) i = menu.getChildCount() - 1;
                    if (i >= menu.getChildCount()) i = 1;
                    focusItem(i);
                }
                return true;
            }
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    /* direcional "hat" e analógico também navegam no menu */
    private long lastNav;
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (Math.abs(e.getAxisValue(MotionEvent.AXIS_X)) > 0.3f || Math.abs(e.getAxisValue(MotionEvent.AXIS_Y)) > 0.3f
            || Math.abs(e.getAxisValue(MotionEvent.AXIS_HAT_X)) > 0.5f || Math.abs(e.getAxisValue(MotionEvent.AXIS_HAT_Y)) > 0.5f
            || e.getAxisValue(MotionEvent.AXIS_RTRIGGER) > 0.3f || e.getAxisValue(MotionEvent.AXIS_LTRIGGER) > 0.3f) padUsed(e);
        if (!menuOpen) return super.dispatchGenericMotionEvent(e);
        float y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (Math.abs(y) < 0.5f) y = e.getAxisValue(MotionEvent.AXIS_Y);
        long now = android.os.SystemClock.uptimeMillis();
        if (Math.abs(y) > 0.6f && now - lastNav > 220) {
            lastNav = now;
            int i = sel + (y > 0 ? 1 : -1);
            if (i < 1) i = menu.getChildCount() - 1;
            if (i >= menu.getChildCount()) i = 1;
            focusItem(i);
        }
        return true;
    }

    /* foca a opção e rola o painel até ela ficar visível */
    /* item marcado pelo controle; guardado aqui porque, depois de abrir o
       menu pelo toque, o Android não dá foco a nenhuma linha (modo de toque) */
    private int sel = 1;
    private void focusItem(int i) {
        View v = menu.getChildAt(i);
        if (v == null) return;
        sel = i;
        for (int j = 0; j < menu.getChildCount(); j++) {
            View c = menu.getChildAt(j);
            if (c.getBackground() instanceof GradientDrawable)
                ((GradientDrawable) c.getBackground()).setColor(j == i ? Color.argb(90, 120, 200, 255) : Color.TRANSPARENT);
        }
        if (v.isInTouchMode()) v.requestFocus();
        int top = v.getTop(), bot = v.getBottom(), sy = panel.getScrollY(), h = panel.getHeight();
        if (top < sy) panel.smoothScrollTo(0, top);
        else if (bot > sy + h) panel.smoothScrollTo(0, bot - h);
    }

    @Override
    public void onBackPressed() {
        if (touch != null && touch.isEditing()) return;
        if (menuOpen) closeMenu(); else openMenu();
    }
}
