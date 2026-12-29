package com.atvsfreestyle;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/* Tela de entrada. Na primeira abertura, a escolha do idioma e um passo a passo:
     1. permissão de acesso aos arquivos
     2. pasta onde será criada a pasta "Logs" (ou a padrão do app)
     3. pasta onde será criada a pasta "Save" (ou a padrão do app); o save que
        já existir é copiado para a pasta nova
     3. Performance e Estabilidade: driver de vídeo importado e pasta de efeitos (opcionais)
     4. pasta do jogo (a que tem o Pure.exe)
     5. preparação, com dicas na tela
   Depois disso abre o jogo direto. Os atalhos do ícone (tocar e segurar)
   refazem um passo só: trocar pasta do jogo, do save ou dos logs, e a tela Drivers e Efeitos. */
public class LauncherActivity extends Activity {
    static final String PREFS = "atv", KEY_DIR = "pasta_jogo", KEY_SAVE = "pasta_save", KEY_LOGS = "pasta_logs",
                        KEY_SETUP = "passo_a_passo_feito";
    static final int REQ_GAME = 1, REQ_SAVE = 2, REQ_LOGS = 3, REQ_FX = 4, REQ_DRV = 5;
    static final int ST_PERM = 0, ST_LOGS = 1, ST_SAVE = 2, ST_PERF = 3, ST_GAME = 4, ST_PREP = 5, ST_TRAD = 6, ST_DUB = 7, N_STEPS = 7,
                     ST_FX = 8,   /* Drivers e Efeitos, pelo atalho do ícone */
                     ST_LANG = 9, /* idioma do app, antes de tudo, só numa instalação nova */
                     ST_OLD = 10,   /* o driver do sistema só tem Vulkan antigo */
                     ST_CRASH = 11; /* o jogo fechou logo ao abrir na última vez */

    private SharedPreferences prefs;
    private int step = -1;
    private boolean single;      /* só um passo (atalho do ícone) */
    private static boolean changed;   /* trocou de pasta neste processo */
    private static boolean moving;    /* levando os arquivos para a pasta nova */
    private boolean waiting;     /* esperando o seletor de pastas / a tela de permissão */
    private LinearLayout box;
    private float dp;

    /* Versão conhecida do jogo (SHA-256). O tradutor e a análise foram feitos
       para estes arquivos; outra versão tem código em outros endereços. */
    static final String[][] KNOWN = {
        { "Pure.exe",       "32a186879efa1bbe45704cf274e8fadfeef20f78ccc27b3b36bf587c38a2e45a" },
        { "fmodex.dll",     "37cad9b096de4ab38004260ae0fd1dde2b9a2b536a0810645a4992b1b1001175" },
        { "fmod_event.dll", "6caf675ef6a753a3c0685884243e7ccbfc8d22fac46b38efc1c01126e516ec0e" },
        { "binkw32.dll",    "088cd328b6fad2514500714c777fa7dc8e30a9f61ea7dc96549a7835459c4ef6" },
    };
    /* null se todos batem; senão a lista dos que faltam ou são diferentes */
    static String checkFiles(File dir) {
        StringBuilder sb = new StringBuilder();
        String[] names = dir.list();
        for (String[] k : KNOWN) {
            File f = null;
            if (names != null) for (String n : names) if (n.equalsIgnoreCase(k[0])) f = new File(dir, n);
            if (f == null) { sb.append("• ").append(k[0]).append(Lang.s(": não encontrado\n", ": not found\n")); continue; }
            String h = sha256(f);
            if (!k[1].equals(h)) sb.append("• ").append(k[0]).append(h == null ? Lang.s(": não consegui ler\n", ": could not be read\n") : Lang.s(": versão diferente\n", ": different version\n"));
        }
        return sb.length() == 0 ? null : sb.toString();
    }
    static String sha256(File f) {
        try (java.io.InputStream in = new java.io.FileInputStream(f)) {
            java.security.MessageDigest md = java.security.MessageDigest.getInstance("SHA-256");
            byte[] buf = new byte[1 << 16]; int n;
            while ((n = in.read(buf)) > 0) md.update(buf, 0, n);
            StringBuilder sb = new StringBuilder();
            for (byte b : md.digest()) sb.append(String.format("%02x", b));
            return sb.toString();
        } catch (Exception e) { return null; }
    }
    static boolean hasExe(File dir) {
        if (dir == null || !dir.isDirectory()) return false;
        String[] names = dir.list();
        if (names == null) return false;
        for (String n : names) if (n.equalsIgnoreCase("Pure.exe")) return true;
        return false;
    }

    /* pastas efetivas (as escolhidas ou as padrão, dentro de Android/data) */
    static File saveDir(android.content.Context c) {
        String s = c.getSharedPreferences(PREFS, MODE_PRIVATE).getString(KEY_SAVE, null);
        return s != null ? new File(s) : new File(c.getExternalFilesDir(null), "userdata");
    }
    static File logsDir(android.content.Context c) {
        String s = c.getSharedPreferences(PREFS, MODE_PRIVATE).getString(KEY_LOGS, null);
        return s != null ? new File(s) : new File(c.getExternalFilesDir(null), "Logs");
    }

    private boolean hasPermission() {
        return Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager();
    }

    private android.widget.FrameLayout root;
    private android.widget.ImageView art;
    private ScrollView col;
    private int scrW, scrH;
    /* cabeçalho e rodapé ficam no mesmo lugar em todos os passos; medidas em
       pontos do desenho de 2712x1220, sem depender do tamanho de letra do celular */
    private LinearLayout head;
    private android.widget.FrameLayout foot;
    private float u = 1, fs = 1;
    private static final int BODY_Y = 262, BODY_H = 784, FOOT_Y = 1084, FOOT_H = 124, FOOT_W = 684;
    private float tpx(float size) { return (14 + 2.8f * size) * u; }

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        /* 0.43: a tela nunca apaga com o app aberto (lendo as dicas, a tela
           apagou e o passo a passo pulou os passos 5 e 6) */
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        Lang.load(this, prefs);
        dp = getResources().getDisplayMetrics().density;
        root = new android.widget.FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        art = new android.widget.ImageView(this);
        art.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
        root.addView(art, new android.widget.FrameLayout.LayoutParams(1, 1));
        col = new ScrollView(this);
        col.setFillViewport(true);
        col.setVerticalScrollBarEnabled(false);
        box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        col.addView(box, new ScrollView.LayoutParams(ScrollView.LayoutParams.MATCH_PARENT, ScrollView.LayoutParams.WRAP_CONTENT));
        root.addView(col, new android.widget.FrameLayout.LayoutParams(1, android.widget.FrameLayout.LayoutParams.MATCH_PARENT));
        head = new LinearLayout(this);
        head.setOrientation(LinearLayout.VERTICAL);
        root.addView(head, new android.widget.FrameLayout.LayoutParams(1, 1));
        foot = new android.widget.FrameLayout(this);
        root.addView(foot, new android.widget.FrameLayout.LayoutParams(1, 1));
        setContentView(root);
        fullScreen();
        Updater.start(this);   /* procura a versão mais nova em segundo plano */
    }

    /* Silhueta do passo (fotos de paisagem CC0 dentro; nada do jogo) de um lado
       e os textos na parte preta do outro. As imagens foram feitas para uma
       tela de 2712x1220 e são escaladas juntas para manter o mesmo tamanho
       relativo em todos os passos. */
    private void layoutFor(int s) {
        android.graphics.Point sz = new android.graphics.Point();
        getWindowManager().getDefaultDisplay().getRealSize(sz);
        scrW = Math.max(sz.x, sz.y); scrH = Math.min(sz.x, sz.y);
        /* idioma e armazenamento usam as imagens dos passos 4 e 7, longe delas, para não repetir em sequência */
        int k = Math.max(1, Math.min(N_STEPS, s == ST_LANG ? ST_GAME : s == ST_PERM ? ST_DUB : s == ST_FX ? ST_PERF : s > ST_LANG ? ST_SAVE : s));
        boolean artRight = (k % 2) == 1;
        android.graphics.drawable.Drawable d = getResources().getDrawable(getResources().getIdentifier("wz" + k, "drawable", getPackageName()), null);
        float sc = Math.min(scrW / 2712f, scrH / 1220f);
        android.widget.FrameLayout.LayoutParams ap = new android.widget.FrameLayout.LayoutParams(
            Math.round(d.getIntrinsicWidth() * sc), Math.round(d.getIntrinsicHeight() * sc),
            Gravity.CENTER_VERTICAL | (artRight ? Gravity.END : Gravity.START));
        ap.leftMargin = ap.rightMargin = Math.round(scrW * 0.05f);
        art.setLayoutParams(ap);
        art.setImageDrawable(d);
        u = sc;
        place(head, artRight, 0, BODY_Y);
        place(col, artRight, BODY_Y, BODY_H);
        place(foot, artRight, FOOT_Y, FOOT_H);
    }

    private void place(View v, boolean left, int y, int h) {
        android.widget.FrameLayout.LayoutParams p = new android.widget.FrameLayout.LayoutParams(
            Math.round(scrW * 0.42f), Math.round(h * u), Gravity.TOP | (left ? Gravity.START : Gravity.END));
        p.leftMargin = p.rightMargin = Math.round(scrW * 0.055f);
        p.topMargin = Math.round(y * u);
        v.setLayoutParams(p);
    }
    /* título colorido do app, passo e nome do passo */
    private void header(String title) {
        head.removeAllViews();
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER);
        android.graphics.drawable.Drawable d = getResources().getDrawable(getResources().getIdentifier("menu_title", "drawable", getPackageName()), null);
        android.widget.ImageView im = new android.widget.ImageView(this);
        im.setScaleType(android.widget.ImageView.ScaleType.FIT_XY);
        im.setImageDrawable(d);
        int ih = Math.round(72 * u);
        row.addView(im, new LinearLayout.LayoutParams(ih * d.getIntrinsicWidth() / d.getIntrinsicHeight(), ih));
        String st = stepLabel(step);
        if (!st.isEmpty()) {
            TextView s = text(row, "·  " + st, 0, C_BLUE, true);
            s.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 56 * u);
            s.setPadding(Math.round(26 * u), 0, 0, 0);
            s.setLayoutParams(new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        }
        LinearLayout.LayoutParams rp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.round(80 * u));
        rp.topMargin = Math.round(46 * u);
        head.addView(row, rp);
        TextView t = text(head, title, 0, Color.WHITE, true);
        t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 80 * u);
        t.setPadding(0, 0, 0, 0); t.setMaxLines(1);
        LinearLayout.LayoutParams tp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.round(104 * u));
        tp.topMargin = Math.round(24 * u);
        t.setLayoutParams(tp);
        float w = t.getPaint().measureText(title), max = scrW * 0.42f;
        if (w > max) t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 80 * u * max / w);
    }
    /* botão principal, sempre no mesmo lugar */
    private Button footer(String s, boolean enabled, View.OnClickListener l) {
        foot.removeAllViews();
        Button b = pill(s, true, enabled, l);
        b.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 56 * u);
        ((GradientDrawable) b.getBackground()).setCornerRadius(FOOT_H * u / 2);
        foot.addView(b, new android.widget.FrameLayout.LayoutParams(Math.round(FOOT_W * u), Math.round(FOOT_H * u), Gravity.CENTER));
        if (enabled) b.requestFocus();
        return b;
    }

    /* tela cheia também na preparação: sem barra de status em cima nem barra
       de navegação embaixo (voltam por um instante deslizando da borda) */
    private void fullScreen() {
        android.view.Window w = getWindow();
        w.getDecorView().setBackgroundColor(Color.rgb(16, 18, 22));
        if (Build.VERSION.SDK_INT >= 28) {
            android.view.WindowManager.LayoutParams lp = w.getAttributes();
            lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            w.setAttributes(lp);
        }
        if (Build.VERSION.SDK_INT >= 30) {
            w.setDecorFitsSystemWindows(false);
            android.view.WindowInsetsController c = w.getInsetsController();
            if (c != null) {
                c.hide(android.view.WindowInsets.Type.systemBars());
                c.setSystemBarsBehavior(android.view.WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        } else {
            w.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) fullScreen();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (isFinishing()) return;
        if (step == ST_LANG) { show(step); return; }
        if (waiting) { waiting = false; if (step == ST_PERM) decide(); else show(step); return; }
        decide();
    }

    /* escolhe o passo a mostrar */
    private void decide() {
        String act = getIntent() != null ? getIntent().getAction() : null;
        if (!Lang.chosen(prefs)) { show(ST_LANG); return; }
        if (!hasPermission()) { show(ST_PERM); return; }
        if (act != null && act.endsWith("TROCAR_PASTA")) { single = true; show(ST_GAME); return; }
        if (act != null && act.endsWith("TROCAR_SAVE")) { single = true; show(ST_SAVE); return; }
        if (act != null && act.endsWith("TROCAR_LOGS")) { single = true; show(ST_LOGS); return; }
        if (act != null && act.endsWith("TROCAR_EFEITOS")) { single = true; show(ST_FX); return; }
        if (walking && step >= ST_LOGS) { show(step); return; }   /* saiu e voltou no meio do passo a passo: continua onde estava */
        String dir = prefs.getString(KEY_DIR, null);
        boolean gameOk = dir != null && hasExe(new File(dir));
        if (!prefs.getBoolean(KEY_SETUP, false)) {
            /* quem já usava o app (pasta do jogo salva) pula direto para a pasta de logs */
            show(step < ST_LOGS ? ST_LOGS : step);
            return;
        }
        if (!gameOk) { show(ST_GAME); return; }
        /* 0.45: passo novo (Performance e Estabilidade); quem já tinha feito o
           passo a passo vê só ele, uma vez */
        if (!prefs.getBoolean("passo_perf_visto", false)) { single = true; show(ST_PERF); return; }
        /* versão final: falta traduzir (app novo, atualizado ou jogo trocado) */
        if (Recomp.available(this) && !Recomp.ready(this, prefs, dir)) { single = true; show(ST_PREP); return; }   /* só a tela de recompilação, sem os passos de tradução e dublagem */
        startGame();
    }

    private void next() {
        if (single) {
            single = false;
            setIntent(new Intent(Intent.ACTION_MAIN));
            if (step == ST_PERF) prefs.edit().putBoolean("passo_perf_visto", true).apply();
            if (step == ST_FX) { step = -1; decide(); return; }   /* fora da ordem do passo a passo */
            if (step == ST_GAME || prefs.getBoolean(KEY_SETUP, false)) { decide(); return; }
        }
        if (step == ST_PERF) prefs.edit().putBoolean("passo_perf_visto", true).apply();
        if (step < lastStep()) show(step + 1);
    }

    /* 0.58: o voltar do Android (gesto ou botão) volta um passo, com tudo o que já
       foi escolhido; no primeiro passo e nas telas abertas pelo ícone, fecha o app */
    private boolean walking;
    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (!single && step > ST_LOGS && step <= ST_DUB) show(step - 1);
        else if (!single && (step == ST_LOGS || step == ST_PERM) && !prefs.getBoolean(KEY_SETUP, false)) show(ST_LANG);
        else super.onBackPressed();
    }

    /* ---------- telas ---------- */
    private static final int C_BLUE = Color.rgb(122, 200, 255), C_GRAY = Color.rgb(205, 208, 214),
                             C_TIP = Color.rgb(236, 232, 190), C_DARK = Color.rgb(48, 53, 64);
    private TextView text(String s, float size, int color, boolean bold) { return text(box, s, size, color, bold); }
    private TextView text(LinearLayout into, String s, float size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, tpx(size) * fs); t.setTextColor(color);
        if (bold) t.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, (int) (3 * dp), 0, (int) (3 * dp));
        into.addView(t, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return t;
    }
    private void gap(int h) { View v = new View(this); box.addView(v, new LinearLayout.LayoutParams(1, (int) (h * 3 * u * fs))); }
    private Button pill(String s, boolean primary, boolean enabled, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(s); b.setAllCaps(false); b.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 52 * u * fs);
        b.setTypeface(android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL));
        b.setMinHeight(0); b.setMinimumHeight(0); b.setMinWidth(0); b.setMinimumWidth(0);
        b.setStateListAnimator(null);
        b.setPadding((int) (14 * dp), 0, (int) (14 * dp), 0);
        b.setTextColor(!enabled ? Color.rgb(110, 114, 122) : primary ? Color.rgb(10, 12, 16) : Color.rgb(240, 240, 245));
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(20 * dp);
        g.setColor(!enabled ? Color.rgb(38, 41, 48) : primary ? C_BLUE : C_DARK);
        b.setBackground(g);
        b.setEnabled(enabled);
        if (l != null) b.setOnClickListener(l);
        b.setFocusable(enabled);
        return b;
    }
    /* um botão na coluna */
    private Button button(String s, boolean primary, View.OnClickListener l) {
        Button b = pill(s, primary, true, l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(Math.round(FOOT_W * u), Math.round(104 * u * fs));
        lp.topMargin = (int) (8 * dp);
        lp.gravity = Gravity.CENTER_HORIZONTAL;
        box.addView(b, lp);
        return b;
    }
    /* dois botões lado a lado */
    private Button[] buttons2(String a, boolean pa, boolean ea, View.OnClickListener la, String b, boolean pb, boolean eb, View.OnClickListener lb, int hdp) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER);
        Button x = pill(a, pa, ea, la), y = pill(b, pb, eb, lb);
        int w = (int) (scrW * 0.42f * 0.45f), hp = Math.round(hdp * 2.8f * u * fs);
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(w, hp); l1.rightMargin = (int) (6 * dp);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(w, hp); l2.leftMargin = (int) (6 * dp);
        row.addView(x, l1); row.addView(y, l2);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = (int) (8 * dp);
        box.addView(row, lp);
        return new Button[] { x, y };
    }
    /* caminho escolhido, com 🔄 para trocar */
    private void pathRow(String path, int req) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(9 * dp); g.setColor(Color.rgb(24, 27, 34)); g.setStroke((int) Math.max(1, dp), Color.rgb(60, 66, 80));
        row.setBackground(g);
        row.setPadding((int) (12 * dp), (int) (4 * dp), (int) (4 * dp), (int) (4 * dp));
        TextView t = new TextView(this);
        t.setText(path); t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, tpx(13) * fs); t.setTextColor(Color.rgb(235, 238, 245));
        t.setSingleLine(true); t.setEllipsize(android.text.TextUtils.TruncateAt.START);
        row.addView(t, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView r = new TextView(this);
        r.setText("🔄"); r.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, tpx(18) * fs); r.setGravity(Gravity.CENTER);
        r.setPadding((int) (8 * dp), (int) (4 * dp), (int) (8 * dp), (int) (4 * dp));
        r.setFocusable(true); r.setClickable(true);
        r.setOnClickListener(v -> pick(req));
        row.addView(r, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = lp.rightMargin = (int) (8 * dp);
        lp.topMargin = (int) (6 * dp);
        box.addView(row, lp);
    }
    private static String hold() { return Lang.s("Para trocar esta pasta depois, toque e segure no ícone do jogo.", "To change this folder later, touch and hold the game icon."); }
    private String stepLabel(int s) { return single || s == ST_PERM || s > ST_DUB ? "" : Lang.s("Passo ", "Step ") + s + Lang.s(" de ", " of ") + lastStep(); }
    /* em inglês o jogo fica no original: sem os passos de tradução e dublagem */
    private static int lastStep() { return Lang.en ? ST_PREP : ST_DUB; }

    private void show(int s) {
        step = s;
        if (s != ST_PREP) lost = null;
        walking = !single && s >= ST_LOGS && s <= ST_DUB;
        layoutFor(s);
        /* o texto diminui só o necessário para caber entre o cabeçalho e o rodapé */
        for (fs = 1; ; fs -= 0.04f) {
            box.removeAllViews();
            box.setGravity(Gravity.CENTER);
            build(s);
            box.measure(View.MeasureSpec.makeMeasureSpec(Math.round(scrW * 0.42f), View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
            if (s == ST_PREP && lost == null || box.getMeasuredHeight() <= BODY_H * u || fs < 0.65f) break;
        }
        col.post(() -> col.scrollTo(0, 0));
    }
    private void build(int s) {
        switch (s) {
        case ST_LANG:
            header(Lang.s("Escolha o idioma", "Choose your language"));
            text(Lang.s("Toque em uma bandeira. A instalação, o menu lateral e os avisos vão aparecer no idioma escolhido.",
                        "Tap a flag. The setup, the side menu and the messages will use the language you choose."), 14, C_GRAY, false);
            gap(12);
            flags();
            gap(12);
            text(Lang.s("Dá para mudar depois no menu lateral, em Localização.", "You can change this later in the side menu, under Localization."), 13, C_TIP, false);
            footer(Lang.s("Próximo passo", "Next step"), true, v -> { Lang.choose(prefs, Lang.en); step = -1; decide(); });
            break;
        case ST_PERM:
            header(Lang.s("Acesso ao armazenamento", "Storage access"));
            text(Lang.s("O app precisa ler os arquivos do seu jogo e gravar o save e os logs nas pastas que você escolher. Na próxima tela, ative \"Permitir acesso para gerenciar todos os arquivos\" e volte para o app.", "The app needs to read your game files and write the save and the logs to the folders you choose. On the next screen, turn on \"Allow access to manage all files\" and come back to the app."), 14, C_GRAY, false);
            gap(6);
            footer(Lang.s("Liberar acesso", "Allow access"), true, v -> {
                waiting = true;
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
                } catch (Exception e) {
                    try { startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); } catch (Exception e2) { waiting = false; }
                }
            });
            button(Lang.s("Sair", "Exit"), false, v -> finish());
            break;
        case ST_LOGS:
            folderStep(Lang.s("Pasta dos logs", "Logs folder"), Lang.s("Os logs são relatórios do que acontece enquanto você joga. Se tiver algum problema, use \"Enviar logs e reportar um bug\" em Extras, no menu lateral do jogo: os logs são juntados num arquivo e a página para relatar abre sozinha.\n", "Logs are reports of what happens while you play. If you run into a problem, use \"Send logs and report a bug\" under Extras, in the in-game side menu: the logs are packed into one file and the report page opens by itself.\n") + hold(),
                prefs.getString(KEY_LOGS, null) != null ? logsDir(this).getAbsolutePath() : null, REQ_LOGS);
            break;
        case ST_SAVE:
            folderStep(Lang.s("Pasta do save", "Save folder"), Lang.s("O save guarda seu progresso e suas configurações. Ele fica nesta pasta, fora do app: atualizar ou reinstalar não apaga nada. Se você trocar de pasta, o save vai junto.\n", "The save keeps your progress and settings. It stays in this folder, outside the app: updating or reinstalling erases nothing. If you change folders, the save moves too.\n") + hold(),
                prefs.getString(KEY_SAVE, null) != null ? saveDir(this).getAbsolutePath() : null, REQ_SAVE);
            break;
        case ST_GAME: {
            String dir = prefs.getString(KEY_DIR, null);
            if (dir != null && !hasExe(new File(dir))) dir = null;
            folderStep(Lang.s("Pasta do jogo", "Game folder"), Lang.s("Escolha a pasta que tem o Pure.exe e a pasta Data. O app recompila só o executável e as DLLs; fases, músicas e vídeos continuam sendo lidos desta pasta sempre que você joga. Não apague a pasta do jogo.\n", "Choose the folder that contains Pure.exe and the Data folder. The app only recompiles the executable and the DLLs; tracks, music and videos are still read from this folder every time you play. Do not delete the game folder.\n") + hold(),
                dir, REQ_GAME);
            break;
        }
        case ST_FX:
            driversScreen();
            break;
        case ST_OLD:
            oldDriver();
            break;
        case ST_CRASH:
            crashed();
            break;
        case ST_PERF:
            perfStep();
            break;
        case ST_PREP:
            if (lost != null) blocked(); else prepare();
            break;
        case ST_TRAD:   /* este e o próximo passo só existem em português */
            question("Tradução", "Deseja traduzir todos os textos do jogo para português do Brasil?",
                     "Os menus, as dicas e as mensagens do jogo passarão a aparecer em português. Dá para mudar depois no menu lateral, em Localização.", "Próximo passo", "textos_pt", v -> show(ST_DUB));
            break;
        case ST_DUB:
            question("Dublagem", "Deseja dublar as vozes do narrador do jogo para português do Brasil?",
                     "Somente o narrador é dublado. Os pilotos continuam em inglês.\nA dublagem usa uma voz gerada por I.A. A voz original não foi clonada.", "Iniciar jogo", MainActivity.dubOffset(this) >= 0 ? "dublagem" : null,
                     v -> { step = -1; startGame(); });
            break;
        }
    }
    /* as duas bandeiras; a escolhida tem contorno azul e a tela muda de idioma na hora */
    private void flags() {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER);
        for (int i = 0; i < 2; i++) {
            final boolean us = i == 0, on = Lang.en == us;
            LinearLayout c = new LinearLayout(this);
            c.setOrientation(LinearLayout.VERTICAL);
            c.setGravity(Gravity.CENTER_HORIZONTAL);
            int m = Math.round(34 * u);
            c.setPadding(m, m, m, Math.round(20 * u));
            GradientDrawable g = new GradientDrawable();
            g.setCornerRadius(32 * u); g.setColor(on ? Color.rgb(24, 44, 60) : Color.rgb(20, 22, 27));
            g.setStroke(Math.max(1, Math.round((on ? 7 : 2) * u)), on ? C_BLUE : Color.rgb(60, 66, 80));
            c.setBackground(g);
            int h = Math.round(230 * u);
            FlagView f = new FlagView(this, us);
            f.setAlpha(on ? 1 : 0.55f);
            c.addView(f, new LinearLayout.LayoutParams(Math.round(h * FlagView.ratio(us)), h));
            TextView t = text(c, us ? "English" : "Português (Brasil)", 0, on ? Color.WHITE : C_GRAY, on);
            t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 46 * u * fs);
            t.setPadding(0, Math.round(18 * u), 0, 0);
            c.setClickable(true); c.setFocusable(true);
            c.setContentDescription(us ? "English" : "Português (Brasil)");
            c.setOnClickListener(v -> { if (Lang.en != us) { Lang.en = us; show(step); } });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(Math.round(470 * u), LinearLayout.LayoutParams.WRAP_CONTENT);
            lp.leftMargin = lp.rightMargin = Math.round(22 * u);
            row.addView(c, lp);
        }
        box.addView(row, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
    }
    /* passos 1 a 3: antes de escolher, Lang.s("Escolher pasta", "Choose folder") no rodapé; depois, o
       caminho com 🔄 e Lang.s("Trocar pasta", "Change folder"), e Lang.s("Próximo passo", "Next step") no rodapé */
    private void folderStep(String title, String tip, String path, int req) {
        header(title);
        text(tip, 14, C_GRAY, false);
        gap(4);
        if (path == null) {
            footer(Lang.s("Escolher pasta", "Choose folder"), true, v -> pick(req));
            if (req == REQ_GAME) button(Lang.s("Sair", "Exit"), false, v -> finish());
            return;
        }
        pathRow(path, req);
        if (req == REQ_GAME) {
            boolean ok = path.equals(prefs.getString("jogo_conferido", ""));
            text((ok ? Lang.s("✓ Pure.exe versão 1.0.0.1 conferido", "✓ Pure.exe version 1.0.0.1 verified") : Lang.s("Pure.exe diferente da versão testada (1.0.0.1)", "Pure.exe differs from the tested version (1.0.0.1)")), 13,
                 ok ? Color.rgb(110, 220, 130) : Color.rgb(255, 196, 90), false);
        }
        button(Lang.s("Trocar pasta", "Change folder"), false, v -> pick(req));
        footer(single ? Lang.s("Concluir", "Done") : Lang.s("Próximo passo", "Next step"), true, v -> next());
    }
    /* passo 3: Performance e Estabilidade (tudo opcional) */
    private static String fxTip() { return Lang.s("Os efeitos visuais são montados enquanto você joga, o que pode causar pequenos engasgos na primeira vez. Eles ficam guardados nesta pasta e, nas próximas vezes, o jogo fica mais rápido e estável. Se você mantiver a pasta, eles são reaproveitados mesmo depois de reinstalar ou atualizar o app. Sem pasta personalizada, o app usa uma pasta interna, que se perde ao reinstalar ou apagar os dados.", "Visual effects are built while you play, which can cause small stutters the first time. They are kept in this folder and, from then on, the game runs faster and smoother. If you keep the folder, they are reused even after you reinstall or update the app. Without a custom folder, the app uses an internal one, which is lost when you reinstall or clear the data."); }
    private void perfStep() {
        header(Lang.s("Performance e Estabilidade", "Performance and Stability"));
        question2(Lang.s("Importar driver de vídeo?", "Import a video driver?"));
        text(Lang.s("Sem driver de vídeo, o jogo usa o driver do sistema.", "Without one, the game uses the system driver."), 13, C_GRAY, false);
        for (Drivers.Info d : Drivers.list(this)) removableRow(Drivers.label(d), () -> { Drivers.remove(this, d.id); show(step); });
        plus(v -> pickDriver(this, REQ_DRV));
        gap(6);
        fxPart();
    }
    private void fxPart() {
        question2(Lang.s("Criar ou vincular pasta de efeitos?", "Create or link an effects folder?"));
        text(fxTip(), 12, C_GRAY, false);
        File fx = Drivers.fxDir(this);
        if (fx != null) {
            removableRow(fx.getAbsolutePath(), () -> { Mover.unlinkFx(this, prefs); changed = true; show(step); });
            int n = Drivers.fxCount(fx);
            text(n > 0 ? Lang.s("✓ Pasta vinculada: ", "✓ Folder linked: ") + n + Lang.s(" efeitos guardados", " effects stored") : Lang.s("✓ Pasta vinculada (os efeitos aparecem aqui conforme você joga)", "✓ Folder linked (effects show up here as you play)"), 13, Color.rgb(110, 220, 130), false);
        } else plus(v -> pick(REQ_FX));
        footer(single ? Lang.s("Concluir", "Done") : Lang.s("Próximo passo", "Next step"), true, v -> next());
    }
    /* ---------- Drivers e Efeitos (atalho do ícone e avisos de driver) ---------- */
    private void driversScreen() {
        header(Lang.s("Drivers e Efeitos", "Drivers and Effects"));
        text(Lang.s("Se o jogo não abrir ou tiver falhas na imagem, teste outro driver.", "If the game does not open or has glitches, try another driver."), 13, C_GRAY, false);
        Drivers.Info on = Drivers.active(this);
        driverRow(Lang.s("Driver do sistema", "System driver"), Lang.s("O que vem no celular", "The one that comes with the phone"), on == null, () -> useDriver(null), null);
        for (Drivers.Info d : Drivers.list(this)) {
            boolean me = on != null && on.id.equals(d.id);
            driverRow(d.name == null || d.name.isEmpty() ? d.lib : d.name, (d.version == null ? "" : d.version.trim()) + (me ? Lang.s("  ·  em uso", "  ·  in use") : ""), me, () -> useDriver(d.id),
                () -> { if (me) changed = true; Drivers.remove(this, d.id); show(step); });
        }
        plus(v -> pickDriver(this, REQ_DRV));
        text(Lang.s("Importar driver (.zip)", "Import driver (.zip)"), 12, C_GRAY, false);
        gap(4);
        text(Lang.s("Pasta de efeitos", "Effects folder"), 15, Color.WHITE, true);
        File fx = Drivers.fxDir(this);
        if (fx == null) text(Lang.s("Guarda os efeitos visuais já montados, para o jogo engasgar menos.", "Keeps the visual effects already built, so the game stutters less."), 12, C_GRAY, false);
        if (fx != null) removableRow(fx.getAbsolutePath(), () -> { Mover.unlinkFx(this, prefs); changed = true; show(step); });
        linkRow(fx != null ? Lang.s("Trocar pasta de efeitos", "Change effects folder") : Lang.s("Escolher pasta de efeitos", "Choose effects folder"), v -> pick(REQ_FX));
        footer(Lang.s("Concluir", "Done"), true, v -> next());
    }
    private void useDriver(String id) {
        Drivers.Info on = Drivers.active(this);
        if (id == null ? on == null : on != null && id.equals(on.id)) return;
        Drivers.setActive(this, id);
        changed = true;
        show(step);
    }
    /* driver com bolinha de escolha; onRemove null = sem o X */
    private void driverRow(String label, String sub, boolean on, Runnable pick, Runnable onRemove) {
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER_VERTICAL);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(9 * dp); g.setColor(on ? Color.rgb(20, 38, 54) : Color.rgb(24, 27, 34)); g.setStroke(Math.max(1, Math.round((on ? 5 : 3) * u)), on ? C_BLUE : Color.rgb(60, 66, 80));
        row.setBackground(g);
        row.setPadding(Math.round(30 * u), Math.round(12 * u * fs), Math.round(16 * u), Math.round(12 * u * fs));
        View dot = new View(this) {
            final android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(android.graphics.Canvas c) {
                float r = getWidth() / 2f;
                p.setColor(on ? C_BLUE : Color.rgb(130, 136, 148));
                p.setStyle(android.graphics.Paint.Style.STROKE); p.setStrokeWidth(r * 0.2f);
                c.drawCircle(r, r, r * 0.86f, p);
                p.setStyle(android.graphics.Paint.Style.FILL);
                if (on) c.drawCircle(r, r, r * 0.5f, p);
            }
        };
        LinearLayout.LayoutParams dl = new LinearLayout.LayoutParams(Math.round(48 * u), Math.round(48 * u));
        dl.rightMargin = Math.round(28 * u);
        row.addView(dot, dl);
        LinearLayout tx = new LinearLayout(this);
        tx.setOrientation(LinearLayout.VERTICAL);
        TextView a = text(tx, label, 13, Color.rgb(235, 238, 245), false);
        a.setGravity(Gravity.START); a.setPadding(0, 0, 0, 0); a.setSingleLine(true); a.setEllipsize(android.text.TextUtils.TruncateAt.END);
        if (!sub.isEmpty()) { TextView b = text(tx, sub, 10, C_GRAY, false); b.setGravity(Gravity.START); b.setPadding(0, 0, 0, 0); }
        row.addView(tx, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        if (onRemove != null) removeX(row, onRemove);
        row.setClickable(true); row.setFocusable(true);
        row.setContentDescription(label);
        row.setOnClickListener(v -> pick.run());
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = lp.rightMargin = Math.round(24 * u); lp.topMargin = Math.round(14 * u * fs);
        box.addView(row, lp);
    }
    /* ação em azul, sem fundo de botão */
    private void linkRow(String s, View.OnClickListener l) {
        TextView t = text("+  " + s, 14, C_BLUE, true);
        t.setPadding(0, Math.round(16 * u * fs), 0, Math.round(16 * u * fs));
        t.setClickable(true); t.setFocusable(true);
        t.setOnClickListener(l);
    }

    /* ---------- avisos: o driver ou a pasta do jogo podem impedir o jogo de abrir ---------- */
    private static final int C_WARN = Color.rgb(255, 214, 90), C_RED = Color.rgb(255, 138, 128);
    private boolean tryOld;   /* "Tentar assim mesmo" vale para esta abertura */
    /* triângulo amarelo com "!" */
    private View warnSign() {
        return new View(this) {
            final android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(android.graphics.Canvas c) {
                float h = getHeight(), m = h * 0.09f, cx = getWidth() / 2f, hw = h * 0.53f;
                android.graphics.Path t = new android.graphics.Path();
                t.moveTo(cx, m); t.lineTo(cx + hw - m, h - m); t.lineTo(cx - hw + m, h - m); t.close();
                p.setColor(Color.rgb(255, 202, 40));
                p.setStyle(android.graphics.Paint.Style.FILL_AND_STROKE); p.setStrokeWidth(m * 1.7f); p.setStrokeJoin(android.graphics.Paint.Join.ROUND);
                c.drawPath(t, p);
                p.setStyle(android.graphics.Paint.Style.FILL); p.setColor(Color.rgb(33, 28, 10));
                c.drawRoundRect(cx - h * 0.052f, h * 0.34f, cx + h * 0.052f, h * 0.68f, h * 0.05f, h * 0.05f, p);
                c.drawCircle(cx, h * 0.79f, h * 0.06f, p);
            }
        };
    }
    private void warnSign(LinearLayout into, int size) {
        LinearLayout.LayoutParams l = new LinearLayout.LayoutParams(Math.round(size * 1.15f * u * fs), Math.round(size * u * fs));
        l.gravity = Gravity.CENTER_HORIZONTAL; l.topMargin = Math.round(14 * u); l.bottomMargin = Math.round(12 * u);
        into.addView(warnSign(), l);
    }
    private String gpu() { Hardware.tier(this, prefs); return prefs.getString("gpu", "").replace("(TM) ", ""); }
    /* os drivers em .zip (Turnip) e o libadrenotools só servem para placas Adreno */
    private boolean adreno() { return gpu().toLowerCase(java.util.Locale.ROOT).contains("adreno"); }
    private void openDrivers() {
        Drivers.clearTry(this);
        single = true;
        setIntent(new Intent("com.atvsfreestyle.TROCAR_EFEITOS"));
        show(ST_FX);
    }
    private void oldDriver() {
        String gpu = gpu().isEmpty() ? "" : " (" + gpu() + ")", vk = Drivers.vulkanText(Drivers.systemVulkan(this));
        View.OnClickListener go = v -> { tryOld = true; Drivers.clearTry(this); startGame(); };
        if (!adreno()) {
            header(Lang.s("Driver de vídeo antigo", "Outdated video driver"));
            warnSign(box, 170);
            text(Lang.s("O jogo pode não abrir neste celular", "The game may not open on this phone"), 16, C_WARN, true);
            text(Lang.s("O driver de vídeo oferece Vulkan ", "The video driver offers Vulkan ") + vk + Lang.s(", e o jogo precisa de Vulkan 1.3 ou mais novo. Veja se há uma atualização do sistema do celular. Drivers importados, como o Turnip, só servem para placas de vídeo Adreno, e a deste celular é outra", ", and the game needs Vulkan 1.3 or newer. Check for a system update on your phone. Imported drivers, such as Turnip, only work with Adreno graphics, and this phone uses a different one") + gpu + ".", 13, C_GRAY, false);
            footer(Lang.s("Tentar assim mesmo", "Try anyway"), true, go);
            return;
        }
        header(Lang.s("Falta um driver de vídeo", "A video driver is missing"));
        warnSign(box, 170);
        text(Lang.s("O jogo não abre com o driver de vídeo deste celular", "The game does not open with this phone's video driver"), 16, C_WARN, true);
        text(Lang.s("Ele oferece Vulkan ", "It offers Vulkan ") + vk + Lang.s(", e o jogo precisa de Vulkan 1.3 ou mais novo. Baixe um driver compatível com a sua placa de vídeo", ", and the game needs Vulkan 1.3 or newer. Download a driver that supports your graphics card") + gpu
            + Lang.s(", como o Turnip, e importe o arquivo .zip aqui. Seu save e suas opções não mudam.", ", such as Turnip, and import the .zip file here. Your save and settings stay the same."), 13, C_GRAY, false);
        text(Lang.s("Depois, para trocar de driver, toque e segure no ícone do jogo e escolha Drivers e Efeitos.", "To change drivers later, touch and hold the game icon and choose Drivers and Effects."), 12, C_TIP, false);
        button(Lang.s("Tentar assim mesmo", "Try anyway"), false, go);
        footer(Lang.s("Importar driver", "Import driver"), true, v -> pickDriver(this, REQ_DRV));
    }
    private void crashed() {
        header(Lang.s("O jogo fechou ao abrir", "The game closed while opening"));
        warnSign(box, 170);
        View.OnClickListener again = v -> { tryOld = true; Drivers.clearTry(this); startGame(); }, logs = v -> Relatorio.report(this);
        String send = Lang.s("Enviar logs", "Send logs"), retry = Lang.s("Tentar de novo", "Try again");
        /* sem placa Adreno não há outro driver para indicar, a não ser voltar ao do sistema */
        if (adreno() || Drivers.active(this) != null) {
            text(Lang.s("O driver de vídeo pode ser a causa", "The video driver may be the cause"), 16, C_WARN, true);
            text(Lang.s("Na última vez, o jogo fechou logo ao abrir. Teste outro driver de vídeo. Se continuar fechando, confira se a pasta do jogo está completa e envie os logs em uma Issue no GitHub.", "Last time, the game closed right after opening. Try another video driver. If it keeps closing, check that the game folder is complete and send the logs in an Issue on GitHub."), 13, C_GRAY, false);
            buttons2(retry, false, true, again, send, false, true, logs, 36);
            footer(Lang.s("Abrir Drivers", "Open Drivers"), true, v -> openDrivers());
        } else {
            text(Lang.s("Na última vez, o jogo fechou logo ao abrir", "Last time, the game closed right after opening"), 16, C_WARN, true);
            text(Lang.s("Se continuar fechando, confira se a pasta do jogo está completa e se há uma atualização do sistema do celular. Depois, envie os logs em uma Issue no GitHub.", "If it keeps closing, check that the game folder is complete and look for a system update on your phone. Then send the logs in an Issue on GitHub."), 13, C_GRAY, false);
            button(send, false, logs);
            footer(retry, true, again);
        }
    }
    /* a tela de aviso que cabe antes de abrir o jogo, ou 0 */
    private int warning() {
        boolean crash = Drivers.crashedId(this) != null;
        if (!crash) Drivers.clearTry(this);
        if (Drivers.active(this) == null) {
            int v = Drivers.systemVulkan(this);
            if (!tryOld && v > 0 && v < Drivers.VK_1_3 && !prefs.getBoolean("vulkan_ok", false)) return ST_OLD;
        }
        return crash ? ST_CRASH : 0;
    }

    /* ---------- faltam arquivos essenciais: a recompilação não começa ---------- */
    private List<String> lost;
    private void blocked() {
        header(Lang.s("Recompilação interrompida", "Recompiling stopped"));
        warnSign(box, 120);
        text(Lang.s("Faltam arquivos essenciais na pasta do jogo", "Essential files are missing from the game folder"), 16, C_RED, true);
        text(Lang.s("O jogo não abre sem eles. Copie os arquivos da lista para a pasta do jogo e toque em Conferir de novo.", "The game does not open without them. Copy the listed files to the game folder and tap Check again."), 13, Color.WHITE, false);
        text(Lang.s("Arquivos que faltam: ", "Missing files: ") + lost.size(), 12, C_GRAY, true);
        box.addView(fileList(lost), listSize());
        foot2(Lang.s("Escolher outra pasta", "Choose another folder"), v -> pick(REQ_GAME), Lang.s("Conferir de novo", "Check again"), v -> { lost = null; show(ST_PREP); });
    }
    private LinearLayout.LayoutParams listSize() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.round(390 * u));
        lp.leftMargin = lp.rightMargin = Math.round(24 * u); lp.topMargin = Math.round(6 * u);
        return lp;
    }
    /* lista que rola dentro do quadro, com a barrinha do lado. Pode ter milhares de nomes: só as linhas à vista são criadas */
    private View fileList(List<String> files) {
        android.widget.FrameLayout fr = new android.widget.FrameLayout(this);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(9 * dp); g.setColor(Color.rgb(24, 27, 34)); g.setStroke(Math.max(1, Math.round(3 * u)), Color.rgb(60, 66, 80));
        fr.setBackground(g);
        final int rowH = Math.round(64 * u);
        android.widget.ListView lv = new android.widget.ListView(this) {
            /* a coluna inteira também rola: dentro do quadro, o dedo é da lista */
            @Override public boolean onInterceptTouchEvent(android.view.MotionEvent e) { getParent().requestDisallowInterceptTouchEvent(true); return super.onInterceptTouchEvent(e); }
        };
        lv.setDivider(null); lv.setVerticalScrollBarEnabled(false); lv.setSelector(new android.graphics.drawable.ColorDrawable(Color.argb(40, 122, 200, 255)));
        lv.setAdapter(new android.widget.BaseAdapter() {
            @Override public int getCount() { return files.size(); }
            @Override public Object getItem(int i) { return files.get(i); }
            @Override public long getItemId(int i) { return i; }
            @Override public View getView(int i, View old, android.view.ViewGroup p) {
                TextView t = old != null ? (TextView) old : new TextView(LauncherActivity.this);
                t.setText(files.get(i)); t.setTextColor(Color.rgb(235, 238, 245)); t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 41 * u);
                t.setSingleLine(true); t.setEllipsize(android.text.TextUtils.TruncateAt.START);
                t.setGravity(Gravity.CENTER_VERTICAL | Gravity.START);
                t.setPadding(Math.round(26 * u), 0, Math.round(40 * u), 0);
                t.setLayoutParams(new android.widget.AbsListView.LayoutParams(android.widget.AbsListView.LayoutParams.MATCH_PARENT, rowH));
                return t;
            }
        });
        android.widget.FrameLayout.LayoutParams ll = new android.widget.FrameLayout.LayoutParams(android.widget.FrameLayout.LayoutParams.MATCH_PARENT, android.widget.FrameLayout.LayoutParams.MATCH_PARENT);
        ll.topMargin = ll.bottomMargin = Math.round(6 * u);
        fr.addView(lv, ll);
        final View bar = new View(this) {
            final android.graphics.Paint p = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG);
            @Override protected void onDraw(android.graphics.Canvas c) {
                float w = getWidth(), h = getHeight(), all = (float) files.size() * rowH, see = lv.getHeight();
                if (all <= see) return;
                View first = lv.getChildAt(0);
                float y = first != null ? lv.getFirstVisiblePosition() * (float) rowH - first.getTop() : 0;
                p.setColor(Color.rgb(44, 49, 60)); c.drawRoundRect(0, 0, w, h, w / 2, w / 2, p);
                float t = Math.max(6 * w, h * see / all), at = (h - t) * Math.min(1, y / (all - see));
                p.setColor(C_BLUE); c.drawRoundRect(0, at, w, at + t, w / 2, w / 2, p);
            }
        };
        lv.setOnScrollListener(new android.widget.AbsListView.OnScrollListener() {
            @Override public void onScrollStateChanged(android.widget.AbsListView v, int s) { }
            @Override public void onScroll(android.widget.AbsListView v, int a, int b, int n) { bar.invalidate(); }
        });
        android.widget.FrameLayout.LayoutParams bl = new android.widget.FrameLayout.LayoutParams(Math.round(10 * u), android.widget.FrameLayout.LayoutParams.MATCH_PARENT, Gravity.END);
        bl.topMargin = bl.bottomMargin = Math.round(18 * u); bl.rightMargin = Math.round(16 * u);
        fr.addView(bar, bl);
        return fr;
    }
    /* dois botões no rodapé; o da direita é o principal */
    private void foot2(String a, View.OnClickListener la, String b, View.OnClickListener lb) {
        foot.removeAllViews();
        LinearLayout row = new LinearLayout(this);
        for (int i = 0; i < 2; i++) {
            Button x = pill(i == 0 ? a : b, i == 1, true, i == 0 ? la : lb);
            x.setPadding(0, 0, 0, 0); x.setMaxLines(1); x.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 50 * u);
            ((GradientDrawable) x.getBackground()).setCornerRadius(FOOT_H * u / 2);
            LinearLayout.LayoutParams l = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1f);
            if (i == 1) l.leftMargin = Math.round(28 * u);
            row.addView(x, l);
            if (i == 1) x.requestFocus();
        }
        foot.addView(row, new android.widget.FrameLayout.LayoutParams(android.widget.FrameLayout.LayoutParams.MATCH_PARENT, Math.round(FOOT_H * u)));
    }
    /* faltam arquivos, mas dá para jogar: aviso fixo no lugar das dicas */
    private void missingNote(LinearLayout into, int n, int bad) {
        warnSign(into, 170);
        if (bad > 0) {   /* arquivos alterados: pode seguir, mas o jogo deve fechar ao carregar uma prova */
            text(into, n > 0 ? Lang.s("A pasta do jogo tem problemas", "The game folder has problems") : Lang.s("Há arquivos alterados na pasta do jogo", "Some game files have been altered"), 16, C_WARN, true);
            text(into, (n == 0 ? "" : n == 1 ? Lang.s("Falta 1 arquivo. ", "1 file is missing. ") : Lang.s("Faltam " + n + " arquivos. ", n + " files are missing. "))
                + (bad == 1 ? Lang.s("1 arquivo de animação dos pilotos está diferente do original.", "1 rider animation file differs from the original.")
                            : Lang.s(bad + " arquivos de animação dos pilotos estão diferentes dos originais.", bad + " rider animation files differ from the originals."))
                + Lang.s(" Você pode prosseguir, mas o jogo pode fechar ao carregar uma prova.", " You can continue, but the game may close while loading an event."), 14, Color.WHITE, false);
            text(into, Lang.s("Para corrigir, reinstale o jogo no PC e copie a pasta completa para o celular dentro de um .zip.", "To fix it, reinstall the game on a PC and copy the complete folder to your phone inside a .zip."), 12, C_GRAY, false).setPadding(0, Math.round(16 * u), 0, 0);
            return;
        }
        text(into, Lang.s("Faltam arquivos na pasta do jogo", "Files are missing from the game folder"), 16, C_WARN, true);
        text(into, (n == 1 ? Lang.s("Falta 1 arquivo.", "1 file is missing.") : Lang.s("Faltam " + n + " arquivos.", n + " files are missing."))
            + Lang.s(" Você pode prosseguir, mas o jogo pode ficar instável ou sem alguns elementos gráficos.", " You can continue, but the game may be unstable or some graphics may not appear."), 14, Color.WHITE, false);
        text(into, Lang.s("Para corrigir, copie de novo a pasta completa do jogo para o celular.", "To fix it, copy the complete game folder to your phone again."), 12, C_GRAY, false).setPadding(0, Math.round(16 * u), 0, 0);
    }
    private void question2(String q) {
        TextView t = text(q + Lang.s("  (Opcional)", "  (Optional)"), 16, Color.WHITE, true);
        android.text.SpannableString sp = new android.text.SpannableString(t.getText());
        int i = q.length();
        sp.setSpan(new android.text.style.ForegroundColorSpan(Color.rgb(142, 160, 176)), i, sp.length(), 0);
        sp.setSpan(new android.text.style.StyleSpan(android.graphics.Typeface.NORMAL), i, sp.length(), 0);
        t.setText(sp);
        t.setPadding(0, (int) (6 * dp), 0, 0);
    }
    /* linha com texto e um X para remover */
    private void removableRow(String label, Runnable onRemove) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(9 * dp); g.setColor(Color.rgb(24, 27, 34)); g.setStroke((int) Math.max(1, dp), Color.rgb(60, 66, 80));
        row.setBackground(g);
        row.setPadding((int) (12 * dp), (int) (3 * dp), (int) (4 * dp), (int) (3 * dp));
        TextView t = new TextView(this);
        t.setText(label); t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, tpx(13) * fs); t.setTextColor(Color.rgb(235, 238, 245));
        t.setSingleLine(true); t.setEllipsize(android.text.TextUtils.TruncateAt.MARQUEE); t.setMarqueeRepeatLimit(-1); t.setSelected(true);
        row.addView(t, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        removeX(row, onRemove);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = lp.rightMargin = (int) (8 * dp);
        lp.topMargin = (int) (5 * dp);
        box.addView(row, lp);
    }
    private void removeX(LinearLayout row, Runnable onRemove) {
        TextView x = new TextView(this);
        x.setText("✕"); x.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, tpx(16) * fs); x.setTextColor(Color.rgb(255, 138, 128)); x.setGravity(Gravity.CENTER);
        GradientDrawable xg = new GradientDrawable(); xg.setShape(GradientDrawable.OVAL); xg.setColor(Color.rgb(42, 45, 53));
        x.setBackground(xg);
        x.setFocusable(true); x.setClickable(true);
        x.setOnClickListener(v -> onRemove.run());
        x.setContentDescription(Lang.s("Remover", "Remove"));
        row.addView(x, new LinearLayout.LayoutParams(Math.round(80 * u * fs), Math.round(80 * u * fs)));
    }
    /* botão redondo "+" */
    private void plus(View.OnClickListener l) {
        TextView b = new TextView(this);
        b.setText("+"); b.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, tpx(26) * fs); b.setTextColor(Color.rgb(10, 34, 54)); b.setGravity(Gravity.CENTER);
        b.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        b.setIncludeFontPadding(false);
        GradientDrawable g = new GradientDrawable(); g.setShape(GradientDrawable.OVAL); g.setColor(C_BLUE);
        b.setBackground(g);
        b.setFocusable(true); b.setClickable(true);
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(Math.round(100 * u * fs), Math.round(100 * u * fs));
        lp.gravity = Gravity.CENTER_HORIZONTAL; lp.topMargin = (int) (6 * dp);
        box.addView(b, lp);
    }
    /* seletor de arquivo .zip do driver (também usado pelo menu do jogo) */
    static void pickDriver(Activity a, int req) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        i.putExtra(Intent.EXTRA_MIME_TYPES, new String[] { "application/zip", "application/x-zip-compressed", "application/octet-stream" });
        if (a instanceof LauncherActivity) ((LauncherActivity) a).waiting = true;
        try { a.startActivityForResult(i, req); }
        catch (Exception e) { Toast.makeText(a, Lang.s("Não consegui abrir o seletor de arquivos.", "Could not open the file picker."), Toast.LENGTH_LONG).show(); }
    }
    /* importa em segundo plano; o novo driver já fica ligado */
    static void importDriver(Activity a, Uri uri, Runnable done) {
        Toast.makeText(a, Lang.s("Importando o driver…", "Importing the driver…"), Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            String err = null; Drivers.Info d = null;
            try { d = Drivers.importZip(a, uri); Drivers.setActive(a, d.id); } catch (Exception e) { err = e.getMessage(); }
            final String fe = err; final Drivers.Info fd = d;
            a.runOnUiThread(() -> {
                if (fe != null) new android.app.AlertDialog.Builder(a).setTitle(Lang.s("Driver não importado", "Driver not imported")).setMessage(fe).setPositiveButton("OK", null).show();
                else Toast.makeText(a, Lang.s("Driver importado e ligado: ", "Driver imported and turned on: ") + Drivers.label(fd), Toast.LENGTH_LONG).show();
                if (done != null) done.run();
            });
        }).start();
    }

    /* passos 6 e 7: ainda não disponíveis */
    /* key: opção que o Sim/Não grava; null = ainda não existe (Lang.s("Em breve", "Coming soon")) */
    private void question(String title, String q, String tip, String go, String key, View.OnClickListener l) {
        header(title);
        text(q, 17, Color.WHITE, false).setTypeface(android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL));
        text(tip, 14, C_GRAY, false);
        gap(4);
        if (key != null) {
            boolean yes = prefs.getBoolean(key, true);
            buttons2("Sim", yes, true, v -> { prefs.edit().putBoolean(key, true).apply(); show(step); },
                     "Não", !yes, true, v -> { prefs.edit().putBoolean(key, false).apply(); show(step); }, 36);
        } else {
            buttons2("Sim", false, false, null, "Não", false, false, null, 36);
            text("Em breve", 13, Color.rgb(255, 196, 90), true);
        }
        footer(go, true, l);
    }

    /* ---------- recompilação com dicas ---------- */
    private static String[] tips() { return new String[] {
        Lang.s("Seu save nunca é apagado. Se a pasta escolhida já tiver um Save, o app pergunta se você quer continuar com ele ou começar um jogo novo; no jogo novo o antigo vira Save_Old (depois Save_Old2, Save_Old3...). Para voltar a um save antigo, com o jogo fechado, renomeie a pasta atual e deixe só \"Save\" no nome da que você quer.", "Your save is never erased. If the chosen folder already has a Save, the app asks whether you want to continue with it or start a new game; with a new game, the old one becomes Save_Old (then Save_Old2, Save_Old3...). To go back to an old save, close the game, rename the current folder and give the name \"Save\" to the one you want."),
        Lang.s("Para fazer backup do seu progresso, é só copiar a pasta Save para outro lugar.", "To back up your progress, just copy the Save folder somewhere else."),
        Lang.s("Atualizar, reinstalar ou apagar os dados do app não apaga o save, porque ele fica na pasta que você escolheu.", "Updating, reinstalling or clearing the app data does not erase the save, because it stays in the folder you chose."),
        Lang.s("Para trocar depois a pasta do jogo, do save ou dos logs, o driver de vídeo ou a pasta de efeitos, toque e segure no ícone do jogo.", "To change the game, save or logs folder, the video driver or the effects folder later, touch and hold the game icon."),
        Lang.s("Não apague a pasta do jogo: o app recompila só o executável e as DLLs, e fases, músicas e vídeos são lidos dela sempre que você joga.", "Do not delete the game folder: the app only recompiles the executable and the DLLs, and tracks, music and videos are read from it every time you play."),
        Lang.s("O menu lateral abre com o Select do controle ou tocando na borda esquerda da tela.", "The side menu opens with Select on your controller or by touching the left edge of the screen."),
        Lang.s("No menu lateral você liga o painel de desempenho (FPS, CPU, GPU e temperatura) e escolhe linha ou coluna.", "In the side menu you can turn on the performance overlay (FPS, CPU, GPU and temperature) and choose row or column."),
        Lang.s("No menu lateral você escolhe o desenho dos botões na tela: Xbox, PlayStation ou automático.", "In the side menu you can choose how the on-screen buttons look: Xbox, PlayStation, PC or automatic."),
        Lang.s("Em Driver, no menu lateral, você liga, desliga, importa e remove drivers de vídeo. Com todos desligados, o jogo usa o driver do sistema.", "Under Driver, in the side menu, you can turn on, turn off, import and remove video drivers. With all of them off, the game uses the system driver."),
        Lang.s("Os efeitos visuais montados enquanto você joga ficam guardados na pasta de efeitos: da segunda vez em diante o jogo engasga menos.", "Visual effects built while you play are kept in the effects folder: from the second time on, the game stutters less."),
    }; }
    private volatile int prepGen;
    private static final Object PREP_LOCK = new Object();
    private void prepare() {
        final boolean xl = Recomp.available(this);
        header(Lang.s("Recompilando o jogo", "Recompiling the game"));
        final ProgressBar pb = xl ? new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal) : new ProgressBar(this);
        if (xl) {
            pb.setMax(1000);
            pb.setProgressTintList(android.content.res.ColorStateList.valueOf(Color.rgb(190, 225, 255)));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (scrW * 0.42f * 0.84f), LinearLayout.LayoutParams.WRAP_CONTENT);
            lp.gravity = Gravity.CENTER_HORIZONTAL;
            box.addView(pb, lp);
        } else box.addView(pb);
        TextView status = text(Lang.s("Conferindo os arquivos…", "Checking the files…"), 13, C_GRAY, false);
        /* dicas: passam sozinhas ou arrastando para os lados; as bolinhas mostram qual é */
        final TipPager tips = new TipPager(this, tips(), 54 * u, C_TIP);
        LinearLayout.LayoutParams tl = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f);
        box.addView(tips, tl);
        final View dots = tips.dots(u);
        box.addView(dots, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.round(56 * u)));
        final boolean last = single || Lang.en;   /* atualização do app ou jogo trocado: daqui vai direto para o jogo */
        footer(last ? Lang.s("Iniciar jogo", "Start game") : "Próximo passo", false, null);
        Handler h = new Handler(Looper.getMainLooper());
        final int gen = ++prepGen;
        new Thread(() -> {
            String m0 = checkGame();
            Arquivos a0 = null;
            if (m0 == null) try { a0 = Arquivos.check(this, new File(prefs.getString(KEY_DIR, ""))); } catch (Exception e) { }   /* sem a lista, segue sem conferir */
            final Arquivos miss = a0;
            final int nMiss = miss != null ? miss.count() : 0, nBad = miss != null ? miss.altered.size() : 0;
            if (nMiss > 0 || nBad > 0) h.post(() -> {
                if (gen != prepGen || step != ST_PREP) return;
                if (!miss.essential.isEmpty()) {
                    lost = new ArrayList<>(miss.essential); lost.addAll(miss.other);
                    show(ST_PREP);
                    return;
                }
                box.removeView(tips); box.removeView(dots);
                box.setGravity(Gravity.CENTER_HORIZONTAL | Gravity.TOP);
                LinearLayout note = new LinearLayout(this);
                note.setOrientation(LinearLayout.VERTICAL);
                box.addView(note);
                for (fs = 1; ; fs -= 0.04f) {   /* diminui até caber, como no show() */
                    note.removeAllViews();
                    missingNote(note, nMiss, nBad);
                    box.measure(View.MeasureSpec.makeMeasureSpec(Math.round(scrW * 0.42f), View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
                    if (box.getMeasuredHeight() <= BODY_H * u || fs < 0.65f) break;
                }
            });
            if (nMiss > 0 && !miss.essential.isEmpty()) return;
            /* uma tradução por vez: quem voltou e avançou de novo espera a que está em andamento */
            if (m0 == null && xl) synchronized (PREP_LOCK) { m0 = gen == prepGen ? translate(h, pb, status) : ""; }
            if (nMiss > 0) Relatorio.compile(this, false, "faltam " + nMiss + " arquivos na pasta do jogo, nenhum essencial: " + miss.other);
            if (nBad > 0) Relatorio.compile(this, false, nBad + " arquivos de animação dos pilotos com conteúdo diferente do original: " + miss.altered);
            final String msg = m0;
            h.post(() -> {
                /* a tela pode ter sido refeita (girar, voltar ao app): só a preparação mais recente responde */
                if (gen != prepGen || step != ST_PREP) return;
                if (msg != null) { status.setText(msg); footer(Lang.s("Escolher a pasta do jogo", "Choose the game folder"), true, v -> show(ST_GAME)); return; }
                prefs.edit().putBoolean(KEY_SETUP, true).apply();
                if (xl) status.setText(Lang.s("Recompilado: 100%  ·  pronto para jogar", "Recompiled: 100%  ·  ready to play"));
                /* o usuário lê as dicas no tempo dele e segue pelo botão */
                footer(last ? Lang.s("Iniciar jogo", "Start game") : "Próximo passo", true, v -> { if (last) { single = false; step = -1; startGame(); } else show(ST_TRAD); }).setOnKeyListener(tips.keys);
            });
        }).start();
    }
    /* versão final: traduz o jogo para ARM64 (só na primeira vez ou depois de
       atualizar o app / trocar o jogo); o progresso vem da libmain */
    private String translate(Handler h, ProgressBar pb, TextView status) {
        String dir = prefs.getString(KEY_DIR, null);
        File exe = Recomp.find(new File(dir), "Pure.exe");
        h.post(() -> status.setText(Lang.s("Conferindo o Pure.exe…", "Checking Pure.exe…")));
        String sha = Recomp.sha256(exe);
        final boolean known = sha.equals(Recomp.KNOWN_SHA);
        try { Recomp.copyAssets(this); Recomp.load(); }
        catch (Throwable e) { return Lang.s("Não consegui iniciar o tradutor: ", "Could not start the translator: ") + e.getMessage(); }
        final boolean[] done = { false };
        Runnable poll = new Runnable() { public void run() {
            if (done[0]) return;
            int p = Recomp.nativeProgress();
            pb.setProgress(p);
            status.setText(Lang.s("Recompilado: ", "Recompiled: ") + p / 10 + "%" +
                           (known ? "" : Lang.s("\nAviso: este Pure.exe é diferente da versão testada; pode não funcionar.", "\nWarning: this Pure.exe differs from the tested version; it may not work.")));
            h.postDelayed(this, 250);
        }};
        h.post(poll);
        String d = Recomp.dir(this).getAbsolutePath();
        long t0 = android.os.SystemClock.elapsedRealtime();
        Relatorio.compile(this, true, "começou, app " + Recomp.versionCode(this) + ", Pure.exe " + (known ? "original" : "DIFERENTE do original, sha256 " + sha));
        int r = Recomp.nativePrepare(dir, d, d);
        done[0] = true;
        StringBuilder made = new StringBuilder();
        File[] cs = new File(d).listFiles();
        if (cs != null) for (File f : cs) if (!f.getName().endsWith("_an.txt")) made.append(", ").append(f.getName()).append(' ').append(f.length()).append(" bytes");
        Relatorio.compile(this, false, (r == 0 ? "terminou bem" : "FALHOU, erro " + r) + " em " + (android.os.SystemClock.elapsedRealtime() - t0) / 1000 + " s" + made);
        if (r != 0) return Recomp.error(r);
        prefs.edit().putString("xl_stamp", Recomp.stamp(this, dir)).putString("xl_sha", sha).apply();
        h.post(() -> { pb.setProgress(1000); status.setText(Lang.s("Recompilado: 100%  ·  pronto para jogar", "Recompiled: 100%  ·  ready to play")); });
        return null;
    }
    private String checkGame() {
        String dir = prefs.getString(KEY_DIR, null);
        if (dir == null || !hasExe(new File(dir))) return Lang.s("A pasta do jogo não tem o Pure.exe.", "The game folder does not contain Pure.exe.");
        File data = null;
        String[] n = new File(dir).list();
        if (n != null) for (String s : n) if (s.equalsIgnoreCase("Data")) data = new File(dir, s);
        if (data == null || !data.isDirectory()) return Lang.s("A pasta do jogo não tem a pasta Data.", "The game folder does not contain the Data folder.");
        saveDir(this).mkdirs(); logsDir(this).mkdirs();
        return null;
    }

    /* ---------- seletor de pastas ---------- */
    private void pick(int req) {
        waiting = true;
        try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), req); }
        catch (Exception e) { waiting = false; Toast.makeText(this, Lang.s("Não consegui abrir o seletor de pastas.", "Could not open the folder picker."), Toast.LENGTH_LONG).show(); }
    }

    /* content://...tree/primary%3AATVsFreestyle%2FPure -> /storage/emulated/0/ATVsFreestyle/Pure */
    static String treeToPath(Uri uri) {
        try {
            String id = DocumentsContract.getTreeDocumentId(uri);
            int c = id.indexOf(':');
            String vol = c >= 0 ? id.substring(0, c) : id, rel = c >= 0 ? id.substring(c + 1) : "";
            String base = "primary".equalsIgnoreCase(vol) ? Environment.getExternalStorageDirectory().getAbsolutePath()
                                                          : "/storage/" + vol;
            return rel.isEmpty() ? base : base + "/" + rel;
        } catch (Exception e) { return null; }
    }

    /* cria (ou usa) a subpasta "nome" dentro da pasta escolhida; se a própria
       pasta escolhida já se chama assim, usa ela */
    private static File sub(File parent, String name) {
        if (parent.getName().equalsIgnoreCase(name)) return parent;
        String[] n = parent.list();
        if (n != null) for (String s : n) if (s.equalsIgnoreCase(name)) return new File(parent, s);
        return new File(parent, name);
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        /* "waiting" continua ligado: o onResume que vem logo depois só redesenha o passo atual */
        if (res != RESULT_OK || data == null || data.getData() == null) return; /* fica no mesmo passo */
        if (req == REQ_DRV) { importDriver(this, data.getData(), () -> {
            changed = true;
            if (step == ST_OLD && Drivers.active(this) != null) openDrivers(); else show(step);
        }); return; }
        String path = treeToPath(data.getData());
        if (path == null) { Toast.makeText(this, Lang.s("Não consegui usar essa pasta.", "Could not use that folder."), Toast.LENGTH_LONG).show(); return; }
        File dir = new File(path);
        if (req == REQ_GAME) {
            if (!hasExe(dir) && hasExe(new File(dir, "Pure"))) dir = new File(dir, "Pure");
            if (!hasExe(dir)) { Toast.makeText(this, Lang.s("Essa pasta não tem o Pure.exe. Escolha outra.", "That folder does not contain Pure.exe. Choose another one."), Toast.LENGTH_LONG).show(); return; }
            final File gdir = dir;
            String bad = checkFiles(gdir);
            if (bad == null) {
                changed = true;
                prefs.edit().putString(KEY_DIR, gdir.getAbsolutePath()).putString("jogo_conferido", gdir.getAbsolutePath()).apply();
                picked();
            } else {
                new android.app.AlertDialog.Builder(this)
                    .setTitle(Lang.s("Versão do jogo diferente", "Different game version"))
                    .setMessage(Lang.s("Estes arquivos não são a versão que o app conhece:\n\n", "These files are not the version the app knows:\n\n") + bad
                        + Lang.s("\nO app foi preparado para o Pure.exe 1.0.0.1 (agosto de 2008) com as DLLs que vêm com ele. Com outra versão o jogo provavelmente não abre ou fecha sozinho.\n\nVeja no GitHub do projeto qual versão é a certa.", "\nThe app was made for Pure.exe 1.0.0.1 (August 2008) with the DLLs that come with it. With another version the game will probably not open, or will close by itself.\n\nSee the project page on GitHub to find out which version is the right one."))
                    .setPositiveButton(Lang.s("Escolher outra pasta", "Choose another folder"), (d, w) -> pick(REQ_GAME))
                    .setNegativeButton(Lang.s("Usar mesmo assim", "Use it anyway"), (d, w) -> {
                        changed = true;
                        prefs.edit().putString(KEY_DIR, gdir.getAbsolutePath()).remove("jogo_conferido").apply();
                        picked();
                    })
                    .show();
            }
        } else if (req == REQ_FX) {
            /* pasta que já tem efeitos guardados (ou que já se chama Efeitos) é usada
               como está; senão cria a subpasta Efeitos dentro dela */
            File fx = Drivers.fxCount(dir) > 0 ? dir : sub(dir, "Efeitos");
            if (!fx.isDirectory() && !fx.mkdirs()) { Toast.makeText(this, Lang.s("Não consegui criar a pasta Efeitos aí.", "Could not create the Efeitos (effects) folder there."), Toast.LENGTH_LONG).show(); return; }
            Mover.choose(this, prefs, Mover.FX, fx, true);
            changed = true;
            show(step);
        } else if (req == REQ_LOGS) {
            File logs = sub(dir, "Logs");
            if (!logs.isDirectory() && !logs.mkdirs()) { Toast.makeText(this, Lang.s("Não consegui criar a pasta Logs aí.", "Could not create the Logs folder there."), Toast.LENGTH_LONG).show(); return; }
            Mover.choose(this, prefs, KEY_LOGS, logs, true);
            changed = true;
            picked();
        } else if (req == REQ_SAVE) {
            File save = sub(dir, "Save");
            /* Passo a passo de novo (app novo, reinstalado ou "Apagar dados"): se a
               pasta já tiver um Save, a pessoa escolhe continuar com ele ou começar
               um jogo novo. No jogo novo o Save antigo não é apagado: vira Save_Old,
               Save_Old2, ... */
            if (!prefs.getBoolean(KEY_SETUP, false) && save.isDirectory() && !isEmpty(save)) {
                final File found = save;
                new android.app.AlertDialog.Builder(this)
                    .setTitle(Lang.s("Encontrei um save anterior", "Previous save found"))
                    .setMessage(Lang.s("Esta pasta já tem um save do jogo. Quer continuar de onde parou ou começar um jogo novo?\n\nNo jogo novo o save antigo não é apagado: ele é guardado como Save_Old.", "This folder already has a game save. Do you want to pick up where you left off or start a new game?\n\nA new game does not erase the old save: it is kept as Save_Old."))
                    .setCancelable(false)
                    .setPositiveButton(Lang.s("Continuar o save", "Continue save"), (d, w) -> useSave(found, null, false))
                    .setNegativeButton(Lang.s("Começar novo jogo", "Start new game"), (d, w) -> replaceSave(found, false))
                    .show();
                return;
            }
            File now = Mover.source(this, prefs, KEY_SAVE);
            if (!Mover.same(now, save) && Mover.nested(now, save)) { Toast.makeText(this, Lang.s("Essa pasta fica dentro da pasta Save atual, ou o contrário. Escolha outra.", "That folder is inside the current Save folder, or the other way around. Choose another one."), Toast.LENGTH_LONG).show(); return; }
            /* trocando de pasta com dois saves: a pessoa escolhe qual vale */
            if (!Mover.same(now, save) && Mover.hasSave(save) && Mover.hasSave(now)) {
                final File found = save;
                new android.app.AlertDialog.Builder(this)
                    .setTitle(Lang.s("Esta pasta já tem um save", "This folder already has a save"))
                    .setMessage(Lang.s("Qual save você quer usar?\n\nMeu save atual: ele vai para esta pasta, e o que já está nela é guardado como Save_Old.\n\nO save desta pasta: o jogo passa a usar ele, e o seu save atual fica guardado em ", "Which save do you want to use?\n\nMy current save: it moves to this folder, and the one already there is kept as Save_Old.\n\nThe save in this folder: the game starts using it, and your current save stays in ") + now.getAbsolutePath() + ".")
                    .setCancelable(false)
                    .setPositiveButton(Lang.s("Meu save atual", "My current save"), (d, w) -> replaceSave(found, true))
                    .setNegativeButton(Lang.s("O save desta pasta", "The save in this folder"), (d, w) -> useSave(found, null, false))
                    .setNeutralButton(Lang.s("Cancelar", "Cancel"), null)
                    .show();
                return;
            }
            useSave(save, null, true);
        }
    }

    private void useSave(File save, String renamed, boolean move) {
        if (!save.isDirectory() && !save.mkdirs()) { Toast.makeText(this, Lang.s("Não consegui criar a pasta Save aí.", "Could not create the Save folder there."), Toast.LENGTH_LONG).show(); return; }
        File old = Mover.source(this, prefs, KEY_SAVE);
        move = move && !Mover.same(old, save) && Mover.hasSave(old);
        Mover.choose(this, prefs, KEY_SAVE, save, move);
        changed = true;
        Toast.makeText(this, move ? Lang.s("O save vai para ", "The save will move to ") + save.getAbsolutePath() + (renamed != null ? Lang.s(". O que estava lá foi guardado como ", ". The one that was there is kept as ") + renamed + "." : ".")
            : renamed != null ? Lang.s("O save antigo foi guardado como ", "The old save was kept as ") + renamed + Lang.s(". Um jogo novo vai começar.", ". A new game will start.")
            : Lang.s("Save em ", "Save in ") + save.getAbsolutePath(), Toast.LENGTH_LONG).show();
        picked();
    }
    /* guarda o save que já está na pasta como Save_Old, Save_Old2... e usa a pasta; move: traz o save atual */
    private void replaceSave(File found, boolean move) {
        File o = new File(found.getParentFile(), "Save_Old");
        for (int k = 2; o.exists(); k++) o = new File(found.getParentFile(), "Save_Old" + k);
        if (found.renameTo(o)) useSave(new File(found.getParentFile(), "Save"), o.getName(), move);
        else Toast.makeText(this, Lang.s("Não consegui renomear a pasta Save antiga.", "Could not rename the old Save folder."), Toast.LENGTH_LONG).show();
    }

    /* pasta escolhida: no passo a passo a tela mostra o caminho e espera o
       Lang.s("Próximo passo", "Next step"); pelo atalho do ícone (um passo só) segue direto */
    private void picked() {
        if (single) { next(); return; }
        lost = null;   /* pasta nova: confere de novo */
        show(step);
    }

    private static boolean isEmpty(File d) { String[] n = d.list(); return n == null || n.length == 0; }


    private static boolean updateTried;
    private void startGame() {
        if (moving) return;
        /* o jogo ainda está aberto com a pasta antiga: abre o app de novo do zero */
        if (MainActivity.used && (changed || Mover.pending(prefs))) {
            box.removeAllViews(); foot.removeAllViews();
            text(Lang.s("Reabrindo o jogo com a mudança", "Reopening the game with the change"), 22, Color.WHITE, true);
            RestartActivity.go(this);
            return;
        }
        if (Mover.pending(prefs)) {
            moving = true;
            box.removeAllViews(); foot.removeAllViews();
            text(Lang.s("Movendo os arquivos para a pasta nova", "Moving the files to the new folder"), 22, Color.WHITE, true);
            text(Lang.s("Não feche o app.", "Do not close the app."), 16, C_GRAY, false);
            new Thread(() -> {
                String msg = Mover.run(getApplicationContext(), prefs);
                new Handler(Looper.getMainLooper()).post(() -> {
                    moving = false;
                    if (isFinishing() || isDestroyed()) return;
                    if (msg == null) { startGame(); return; }
                    new android.app.AlertDialog.Builder(this).setTitle(Lang.s("Os arquivos não foram movidos", "The files were not moved")).setMessage(msg)
                        .setCancelable(false).setPositiveButton(Lang.s("Abrir o jogo", "Open the game"), (d, w) -> startGame()).show();
                });
            }, "mover").start();
            return;
        }
        /* atualização baixada numa abertura anterior: instala antes do jogo
           começar (uma vez por abertura; se recusar, o jogo abre normal) */
        if (!updateTried && Updater.ready(this) != null) {
            updateTried = true;
            if (Updater.install(this, false)) {
                box.removeAllViews();
                text(Lang.s("Atualizando o ATV's Freestyle", "Updating ATV's Freestyle"), 22, Color.WHITE, true);
                text(Lang.s("Quando a instalação terminar, abra o jogo de novo.", "When the installation finishes, open the game again."), 16, C_GRAY, false);
                return;
            }
        }
        int warn = warning();
        if (warn != 0) { single = false; show(warn); return; }
        Drivers.clearTry(this);
        Intent i = new Intent(this, MainActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        finish();
    }
}
