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
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/* Tela de entrada. Na primeira abertura, um passo a passo:
     1. permissão de acesso aos arquivos
     2. pasta onde será criada a pasta "Logs" (ou a padrão do app)
     3. pasta onde será criada a pasta "Save" (ou a padrão do app); o save que
        já existir é copiado para a pasta nova
     4. pasta do jogo (a que tem o Pure.exe)
     5. preparação, com dicas na tela
   Depois disso abre o jogo direto. Os atalhos do ícone (tocar e segurar)
   refazem um passo só: trocar pasta do jogo, do save ou dos logs. */
public class LauncherActivity extends Activity {
    static final String PREFS = "atv", KEY_DIR = "pasta_jogo", KEY_SAVE = "pasta_save", KEY_LOGS = "pasta_logs",
                        KEY_SETUP = "passo_a_passo_feito";
    static final int REQ_GAME = 1, REQ_SAVE = 2, REQ_LOGS = 3;
    static final int ST_PERM = 0, ST_LOGS = 1, ST_SAVE = 2, ST_GAME = 3, ST_PREP = 4, ST_TRAD = 5, ST_DUB = 6;

    private SharedPreferences prefs;
    private int step = -1;
    private boolean single;      /* só um passo (atalho do ícone) */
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
            if (f == null) { sb.append("• ").append(k[0]).append(": não encontrado\n"); continue; }
            String h = sha256(f);
            if (!k[1].equals(h)) sb.append("• ").append(k[0]).append(h == null ? ": não consegui ler\n" : ": versão diferente\n");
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

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        /* 0.43: a tela nunca apaga com o app aberto (lendo as dicas, a tela
           apagou e o passo a passo pulou os passos 5 e 6) */
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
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
        setContentView(root);
        fullScreen();
        /* 0.43: procura a Release mais nova em segundo plano (1 tentativa, sem aviso) */
        Updater.checkOnce(this);
    }

    /* Silhueta do passo (fotos de paisagem CC0 dentro; nada do jogo) de um lado
       e os textos na parte preta do outro. As imagens foram feitas para uma
       tela de 2712x1220 e são escaladas juntas para manter o mesmo tamanho
       relativo em todos os passos. */
    private void layoutFor(int s) {
        android.graphics.Point sz = new android.graphics.Point();
        getWindowManager().getDefaultDisplay().getRealSize(sz);
        scrW = Math.max(sz.x, sz.y); scrH = Math.min(sz.x, sz.y);
        int k = Math.max(1, Math.min(6, s == ST_PERM ? 1 : s));
        boolean artRight = (k % 2) == 1;
        android.graphics.drawable.Drawable d = getResources().getDrawable(getResources().getIdentifier("wz" + k, "drawable", getPackageName()), null);
        float sc = Math.min(scrW / 2712f, scrH / 1220f);
        android.widget.FrameLayout.LayoutParams ap = new android.widget.FrameLayout.LayoutParams(
            Math.round(d.getIntrinsicWidth() * sc), Math.round(d.getIntrinsicHeight() * sc),
            Gravity.CENTER_VERTICAL | (artRight ? Gravity.END : Gravity.START));
        ap.leftMargin = ap.rightMargin = Math.round(scrW * 0.05f);
        art.setLayoutParams(ap);
        art.setImageDrawable(d);
        android.widget.FrameLayout.LayoutParams cp = new android.widget.FrameLayout.LayoutParams(
            Math.round(scrW * 0.42f), android.widget.FrameLayout.LayoutParams.MATCH_PARENT,
            artRight ? Gravity.START : Gravity.END);
        cp.leftMargin = cp.rightMargin = Math.round(scrW * 0.055f);
        col.setLayoutParams(cp);
        int pad = (int) (10 * dp);
        box.setPadding(0, pad, 0, pad);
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
        if (waiting) { waiting = false; if (step == ST_PERM) decide(); else show(step); return; }
        decide();
    }

    /* escolhe o passo a mostrar */
    private void decide() {
        String act = getIntent() != null ? getIntent().getAction() : null;
        if (!hasPermission()) { show(ST_PERM); return; }
        if (act != null && act.endsWith("TROCAR_PASTA")) { single = true; show(ST_GAME); return; }
        if (act != null && act.endsWith("TROCAR_SAVE")) { single = true; show(ST_SAVE); return; }
        if (act != null && act.endsWith("TROCAR_LOGS")) { single = true; show(ST_LOGS); return; }
        String dir = prefs.getString(KEY_DIR, null);
        boolean gameOk = dir != null && hasExe(new File(dir));
        if (!prefs.getBoolean(KEY_SETUP, false)) {
            /* quem já usava o app (pasta do jogo salva) pula direto para a pasta de logs */
            show(step < ST_LOGS ? ST_LOGS : step);
            return;
        }
        if (!gameOk) { show(ST_GAME); return; }
        /* versão final: falta traduzir (app novo, atualizado ou jogo trocado) */
        if (Recomp.available(this) && !Recomp.ready(this, prefs, dir)) { show(ST_PREP); return; }
        startGame();
    }

    private void next() {
        if (single) {
            single = false;
            setIntent(new Intent(Intent.ACTION_MAIN));
            if (step == ST_GAME || prefs.getBoolean(KEY_SETUP, false)) { startGame(); return; }
        }
        if (step < ST_DUB) show(step + 1);
    }

    /* ---------- telas ---------- */
    private static final int C_BLUE = Color.rgb(122, 200, 255), C_GRAY = Color.rgb(205, 208, 214),
                             C_TIP = Color.rgb(236, 232, 190), C_DARK = Color.rgb(48, 53, 64);
    private TextView text(String s, float size, int color, boolean bold) { return text(box, s, size, color, bold); }
    private TextView text(LinearLayout into, String s, float size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(size); t.setTextColor(color);
        if (bold) t.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, (int) (3 * dp), 0, (int) (3 * dp));
        into.addView(t, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return t;
    }
    private void gap(int h) { View v = new View(this); box.addView(v, new LinearLayout.LayoutParams(1, (int) (h * dp))); }
    private Button pill(String s, boolean primary, boolean enabled, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(s); b.setAllCaps(false); b.setTextSize(15);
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
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (Math.min(scrW * 0.42f * 0.6f, 300 * dp)), (int) (40 * dp));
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
        int w = (int) Math.min(scrW * 0.42f * 0.45f, 220 * dp);
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(w, (int) (hdp * dp)); l1.rightMargin = (int) (6 * dp);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(w, (int) (hdp * dp)); l2.leftMargin = (int) (6 * dp);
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
        t.setText(path); t.setTextSize(13); t.setTextColor(Color.rgb(235, 238, 245));
        t.setSingleLine(true); t.setEllipsize(android.text.TextUtils.TruncateAt.START);
        row.addView(t, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView r = new TextView(this);
        r.setText("🔄"); r.setTextSize(18); r.setGravity(Gravity.CENTER);
        r.setPadding((int) (8 * dp), (int) (4 * dp), (int) (8 * dp), (int) (4 * dp));
        r.setFocusable(true); r.setClickable(true);
        r.setOnClickListener(v -> pick(req));
        row.addView(r, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = lp.rightMargin = (int) (8 * dp);
        lp.topMargin = (int) (6 * dp);
        box.addView(row, lp);
    }
    private static final String HOLD = "Para trocar esta pasta depois, toque e segure no ícone do jogo.";
    private String stepLabel(int s) { return single || s == ST_PERM ? "" : "Passo " + s + " de 6"; }

    private void show(int s) {
        step = s;
        box.removeAllViews();
        layoutFor(s);
        text("ATV's Freestyle" + (single || s == ST_PERM ? "" : "  ·  " + stepLabel(s)), 18, C_BLUE, true);
        switch (s) {
        case ST_PERM:
            text("Acesso ao armazenamento", 25, Color.WHITE, true);
            text("O app precisa ler os arquivos do seu jogo e gravar o save e os logs nas pastas que você escolher. " +
                 "Na próxima tela, ative \"Permitir acesso para gerenciar todos os arquivos\" e volte para o app.", 14, C_GRAY, false);
            gap(6);
            button("Liberar acesso", true, v -> {
                waiting = true;
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, Uri.parse("package:" + getPackageName())));
                } catch (Exception e) {
                    try { startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); } catch (Exception e2) { waiting = false; }
                }
            }).requestFocus();
            button("Sair", false, v -> finish());
            break;
        case ST_LOGS:
            folderStep("Pasta dos logs", "Os logs são relatórios do que acontece enquanto você joga. Se tiver algum problema, " +
                "use \"Enviar logs e reportar um bug\" em Extras, no menu lateral do jogo: os logs são juntados num arquivo e a página para relatar abre sozinha.\n" + HOLD,
                prefs.getString(KEY_LOGS, null) != null ? logsDir(this).getAbsolutePath() : null, REQ_LOGS);
            break;
        case ST_SAVE:
            folderStep("Pasta do save", "O save guarda seu progresso e suas configurações. Ele fica nesta pasta, fora do app: " +
                "atualizar ou reinstalar não apaga nada. Se você já tiver um save, ele é copiado para cá.\n" + HOLD,
                prefs.getString(KEY_SAVE, null) != null ? saveDir(this).getAbsolutePath() : null, REQ_SAVE);
            break;
        case ST_GAME: {
            String dir = prefs.getString(KEY_DIR, null);
            if (dir != null && !hasExe(new File(dir))) dir = null;
            folderStep("Pasta do jogo", "Escolha a pasta que tem o Pure.exe e a pasta Data. O app recompila só o executável e as DLLs; " +
                "fases, músicas e vídeos continuam sendo lidos desta pasta sempre que você joga. Não apague a pasta do jogo.\n" + HOLD,
                dir, REQ_GAME);
            break;
        }
        case ST_PREP:
            prepare();
            break;
        case ST_TRAD:
            question("Tradução", "Deseja traduzir todos os textos do jogo para português do Brasil?",
                     "Os menus, as dicas e as mensagens do jogo passarão a aparecer em português.", "Próximo passo", v -> show(ST_DUB));
            break;
        case ST_DUB:
            question("Dublagem", "Deseja dublar as vozes do narrador do jogo para português do Brasil?",
                     "A dublagem é feita por inteligência artificial, a partir das falas originais do narrador.", "Iniciar jogo",
                     v -> { step = -1; startGame(); });
            break;
        }
        col.post(() -> col.scrollTo(0, 0));
    }
    /* passos 1 a 3: antes de escolher, só "Escolher pasta"; depois, o caminho
       com 🔄, "Trocar pasta" e "Próximo passo" */
    private void folderStep(String title, String tip, String path, int req) {
        text(title, 25, Color.WHITE, true);
        text(tip, 14, C_GRAY, false);
        gap(4);
        if (path == null) {
            button("Escolher pasta", true, v -> pick(req)).requestFocus();
            if (req == REQ_GAME) button("Sair", false, v -> finish());
            return;
        }
        pathRow(path, req);
        if (req == REQ_GAME) {
            boolean ok = path.equals(prefs.getString("jogo_conferido", ""));
            text((ok ? "✓ Pure.exe versão 1.0.0.1 conferido" : "Pure.exe diferente da versão testada (1.0.0.1)"), 13,
                 ok ? Color.rgb(110, 220, 130) : Color.rgb(255, 196, 90), false);
        }
        Button[] b = buttons2("Trocar pasta", false, true, v -> pick(req), single ? "Concluir" : "Próximo passo", true, true, v -> next(), 40);
        b[1].requestFocus();
    }
    /* passos 5 e 6: ainda não disponíveis */
    private void question(String title, String q, String tip, String go, View.OnClickListener l) {
        text(title, 25, Color.WHITE, true);
        text(q, 17, Color.WHITE, false).setTypeface(android.graphics.Typeface.create("sans-serif-medium", android.graphics.Typeface.NORMAL));
        text(tip, 14, C_GRAY, false);
        gap(4);
        buttons2("Sim", false, false, null, "Não", false, false, null, 36);
        text("Em breve", 13, Color.rgb(255, 196, 90), true);
        button(go, true, l).requestFocus();
    }

    /* ---------- recompilação com dicas ---------- */
    private static final String[] TIPS = {
        "Toque e segure no ícone do jogo e escolha Criar Atalho para fazer um atalho com ícone e nome do seu jeito.",
        "Seu save nunca é apagado. Se a pasta escolhida já tiver um Save, o app pergunta se você quer continuar com ele ou começar um jogo novo; no jogo novo o antigo vira Save_Old (depois Save_Old2, Save_Old3...). Para voltar a um save antigo, com o jogo fechado, renomeie a pasta atual e deixe só \"Save\" no nome da que você quer.",
        "Para fazer backup do seu progresso, é só copiar a pasta Save para outro lugar.",
        "Atualizar, reinstalar ou apagar os dados do app não apaga o save, porque ele fica na pasta que você escolheu.",
        "Para trocar a pasta do jogo, do save ou dos logs depois, toque e segure no ícone do jogo.",
        "Não apague a pasta do jogo: o app recompila só o executável e as DLLs, e fases, músicas e vídeos são lidos dela sempre que você joga.",
        "O menu lateral abre com o Select do controle ou tocando na borda esquerda da tela.",
        "No menu lateral você liga o painel de desempenho (FPS, CPU, GPU e temperatura) e escolhe linha ou coluna.",
        "No menu lateral você escolhe o desenho dos botões na tela: Xbox, PlayStation ou automático.",
    };
    private int prepGen;
    private void prepare() {
        final boolean xl = Recomp.available(this);
        text("Recompilando o jogo", 25, Color.WHITE, true);
        final ProgressBar pb = xl ? new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal) : new ProgressBar(this);
        if (xl) {
            pb.setMax(1000);
            pb.setProgressTintList(android.content.res.ColorStateList.valueOf(Color.rgb(190, 225, 255)));
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (scrW * 0.42f * 0.84f), LinearLayout.LayoutParams.WRAP_CONTENT);
            lp.gravity = Gravity.CENTER_HORIZONTAL;
            box.addView(pb, lp);
        } else box.addView(pb);
        TextView status = text("Conferindo os arquivos…", 15, C_GRAY, false);
        final TextView tip = text(TIPS[0], 14, C_TIP, false);
        tip.setMinLines(5);
        /* setas para ler todas as dicas; também trocam sozinhas */
        LinearLayout nav = new LinearLayout(this);
        nav.setOrientation(LinearLayout.HORIZONTAL); nav.setGravity(Gravity.CENTER);
        final TextView cnt = new TextView(this);
        cnt.setTextColor(Color.rgb(170, 172, 180)); cnt.setTextSize(14); cnt.setGravity(Gravity.CENTER);
        final int[] i = { 0 };
        Handler h = new Handler(Looper.getMainLooper());
        final Runnable[] rot = new Runnable[1];
        Runnable upd = () -> { tip.setText(TIPS[i[0]]); cnt.setText((i[0] + 1) + " de " + TIPS.length); };
        rot[0] = () -> {
            if (step != ST_PREP) return;
            i[0] = (i[0] + 1) % TIPS.length; upd.run(); h.postDelayed(rot[0], 7000);
        };
        for (int dir : new int[] { -1, 1 }) {
            TextView a = new TextView(this);
            a.setText(dir < 0 ? "◀" : "▶"); a.setTextSize(13); a.setTextColor(C_TIP); a.setGravity(Gravity.CENTER);
            GradientDrawable g = new GradientDrawable(); g.setShape(GradientDrawable.OVAL); g.setColor(Color.rgb(38, 42, 52));
            a.setBackground(g); a.setFocusable(true); a.setClickable(true);
            final int dd = dir;
            a.setOnClickListener(v -> {
                i[0] = (i[0] + dd + TIPS.length) % TIPS.length; upd.run();
                h.removeCallbacks(rot[0]); h.postDelayed(rot[0], 12000);
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (28 * dp), (int) (28 * dp));
            lp.leftMargin = lp.rightMargin = (int) (10 * dp);
            if (dir < 0) { nav.addView(a, lp); nav.addView(cnt, new LinearLayout.LayoutParams((int) (64 * dp), LinearLayout.LayoutParams.WRAP_CONTENT)); }
            else nav.addView(a, lp);
        }
        box.addView(nav, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        upd.run();
        h.postDelayed(rot[0], 7000);
        final int gen = ++prepGen;
        new Thread(() -> {
            String m0 = checkGame();
            if (m0 == null && xl) m0 = translate(h, pb, status);
            final String msg = m0;
            h.post(() -> {
                /* a tela pode ter sido refeita (girar, voltar ao app): só a preparação mais recente responde */
                if (gen != prepGen || step != ST_PREP) return;
                if (msg != null) { status.setText(msg); button("Escolher a pasta do jogo", true, v -> show(ST_GAME)); return; }
                prefs.edit().putBoolean(KEY_SETUP, true).apply();
                if (xl) status.setText("Recompilado: 100%  ·  pronto para jogar");
                /* o usuário lê as dicas no tempo dele e segue pelo botão */
                button("Próximo passo", true, v -> show(ST_TRAD)).requestFocus();
            });
        }).start();
    }
    /* versão final: traduz o jogo para ARM64 (só na primeira vez ou depois de
       atualizar o app / trocar o jogo); o progresso vem da libmain */
    private String translate(Handler h, ProgressBar pb, TextView status) {
        String dir = prefs.getString(KEY_DIR, null);
        File exe = Recomp.find(new File(dir), "Pure.exe");
        h.post(() -> status.setText("Conferindo o Pure.exe…"));
        String sha = Recomp.sha256(exe);
        final boolean known = sha.equals(Recomp.KNOWN_SHA);
        try { Recomp.copyAssets(this); Recomp.load(); }
        catch (Throwable e) { return "Não consegui iniciar o tradutor: " + e.getMessage(); }
        final boolean[] done = { false };
        Runnable poll = new Runnable() { public void run() {
            if (done[0]) return;
            int p = Recomp.nativeProgress();
            pb.setProgress(p);
            status.setText("Recompilado: " + p / 10 + "%" +
                           (known ? "" : "\nAviso: este Pure.exe é diferente da versão testada; pode não funcionar."));
            h.postDelayed(this, 250);
        }};
        h.post(poll);
        String d = Recomp.dir(this).getAbsolutePath();
        int r = Recomp.nativePrepare(dir, d, d);
        done[0] = true;
        if (r != 0) return Recomp.error(r);
        prefs.edit().putString("xl_stamp", Recomp.stamp(this, dir)).putString("xl_sha", sha).apply();
        h.post(() -> { pb.setProgress(1000); status.setText("Recompilado: 100%  ·  pronto para jogar"); });
        return null;
    }
    private String checkGame() {
        String dir = prefs.getString(KEY_DIR, null);
        if (dir == null || !hasExe(new File(dir))) return "A pasta do jogo não tem o Pure.exe.";
        File data = null;
        String[] n = new File(dir).list();
        if (n != null) for (String s : n) if (s.equalsIgnoreCase("Data")) data = new File(dir, s);
        if (data == null || !data.isDirectory()) return "A pasta do jogo não tem a pasta Data.";
        saveDir(this).mkdirs(); logsDir(this).mkdirs();
        return null;
    }

    /* ---------- seletor de pastas ---------- */
    private void pick(int req) {
        waiting = true;
        try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), req); }
        catch (Exception e) { waiting = false; Toast.makeText(this, "Não consegui abrir o seletor de pastas.", Toast.LENGTH_LONG).show(); }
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
        String path = treeToPath(data.getData());
        if (path == null) { Toast.makeText(this, "Não consegui usar essa pasta.", Toast.LENGTH_LONG).show(); return; }
        File dir = new File(path);
        if (req == REQ_GAME) {
            if (!hasExe(dir) && hasExe(new File(dir, "Pure"))) dir = new File(dir, "Pure");
            if (!hasExe(dir)) { Toast.makeText(this, "Essa pasta não tem o Pure.exe. Escolha outra.", Toast.LENGTH_LONG).show(); return; }
            final File gdir = dir;
            String bad = checkFiles(gdir);
            if (bad == null) {
                prefs.edit().putString(KEY_DIR, gdir.getAbsolutePath()).putString("jogo_conferido", gdir.getAbsolutePath()).apply();
                picked();
            } else {
                new android.app.AlertDialog.Builder(this)
                    .setTitle("Versão do jogo diferente")
                    .setMessage("Estes arquivos não são a versão que o app conhece:\n\n" + bad
                        + "\nO app foi preparado para o Pure.exe 1.0.0.1 (agosto de 2008) com as DLLs que vêm com ele. "
                        + "Com outra versão o jogo provavelmente não abre ou fecha sozinho.\n\n"
                        + "Veja no GitHub do projeto qual versão é a certa.")
                    .setPositiveButton("Escolher outra pasta", (d, w) -> pick(REQ_GAME))
                    .setNegativeButton("Usar mesmo assim", (d, w) -> {
                        prefs.edit().putString(KEY_DIR, gdir.getAbsolutePath()).remove("jogo_conferido").apply();
                        picked();
                    })
                    .show();
            }
        } else if (req == REQ_LOGS) {
            File logs = sub(dir, "Logs");
            if (!logs.isDirectory() && !logs.mkdirs()) { Toast.makeText(this, "Não consegui criar a pasta Logs aí.", Toast.LENGTH_LONG).show(); return; }
            prefs.edit().putString(KEY_LOGS, logs.getAbsolutePath()).apply();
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
                    .setTitle("Encontrei um save anterior")
                    .setMessage("Esta pasta já tem um save do jogo. Quer continuar de onde parou ou começar um jogo novo?\n\n"
                        + "No jogo novo o save antigo não é apagado: ele é guardado como Save_Old.")
                    .setCancelable(false)
                    .setPositiveButton("Continuar o save", (d, w) -> useSave(found, null))
                    .setNegativeButton("Começar novo jogo", (d, w) -> {
                        File o = new File(found.getParentFile(), "Save_Old");
                        for (int k = 2; o.exists(); k++) o = new File(found.getParentFile(), "Save_Old" + k);
                        if (found.renameTo(o)) useSave(new File(found.getParentFile(), "Save"), o.getName());
                        else Toast.makeText(this, "Não consegui renomear a pasta Save antiga.", Toast.LENGTH_LONG).show();
                    })
                    .show();
                return;
            }
            useSave(save, null);
        }
    }

    private void useSave(File save, String renamed) {
        {
            if (!save.isDirectory() && !save.mkdirs()) { Toast.makeText(this, "Não consegui criar a pasta Save aí.", Toast.LENGTH_LONG).show(); return; }
            File old = saveDir(this);
            int copied = 0;
            if (!old.getAbsolutePath().equals(save.getAbsolutePath()) && isEmpty(save) && old.isDirectory())
                copied = copyTree(old, save);
            prefs.edit().putString(KEY_SAVE, save.getAbsolutePath()).apply();
            if (renamed != null)
                Toast.makeText(this, "O save antigo foi guardado como " + renamed + ". Um jogo novo vai começar.", Toast.LENGTH_LONG).show();
            else Toast.makeText(this, copied > 0 ? "Save copiado para " + save.getAbsolutePath() + " (" + copied + " arquivos)"
                                            : "Save em " + save.getAbsolutePath(), Toast.LENGTH_LONG).show();
            picked();
        }
    }

    /* pasta escolhida: no passo a passo a tela mostra o caminho e espera o
       "Próximo passo"; pelo atalho do ícone (um passo só) segue direto */
    private void picked() {
        if (single) { next(); return; }
        show(step);
    }

    private static boolean isEmpty(File d) { String[] n = d.list(); return n == null || n.length == 0; }

    /* cópia recursiva; o cache de telas convertidas (gfxcache) não precisa ir junto */
    private static int copyTree(File from, File to) {
        int n = 0;
        File[] list = from.listFiles();
        if (list == null) return 0;
        to.mkdirs();
        for (File f : list) {
            if (f.getName().equals("gfxcache")) continue;
            File t = new File(to, f.getName());
            if (f.isDirectory()) n += copyTree(f, t);
            else try (InputStream in = new FileInputStream(f); OutputStream out = new FileOutputStream(t)) {
                byte[] buf = new byte[65536]; int r;
                while ((r = in.read(buf)) > 0) out.write(buf, 0, r);
                n++;
            } catch (Exception e) { }
        }
        return n;
    }

    private static boolean updateTried;
    private void startGame() {
        /* atualização baixada numa abertura anterior: instala antes do jogo
           começar (uma vez por abertura; se recusar, o jogo abre normal) */
        if (!updateTried && Updater.ready(this) != null) {
            updateTried = true;
            if (Updater.install(this, false)) {
                box.removeAllViews();
                text("Atualizando o ATV's Freestyle", 22, Color.WHITE, true);
                text("Quando a instalação terminar, abra o jogo de novo.", 16, C_GRAY, false);
                return;
            }
        }
        Intent i = new Intent(this, MainActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        finish();
    }
}
