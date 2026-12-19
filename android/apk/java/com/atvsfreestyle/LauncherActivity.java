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
    static final int ST_PERM = 0, ST_LOGS = 1, ST_SAVE = 2, ST_GAME = 3, ST_PREP = 4;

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

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        dp = getResources().getDisplayMetrics().density;
        ScrollView sv = new ScrollView(this);
        sv.setBackgroundColor(Color.rgb(16, 18, 22));
        sv.setFillViewport(true);
        box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        int pad = (int) (12 * dp);
        box.setPadding(pad, pad, pad, pad);
        sv.addView(box);
        setContentView(sv);
        fullScreen();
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
        if (step < ST_PREP) show(step + 1);
    }

    /* ---------- telas ---------- */
    private TextView text(String s, float size, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s); t.setTextSize(size); t.setTextColor(color);
        if (bold) t.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        t.setGravity(Gravity.CENTER);
        t.setPadding(0, (int) (3 * dp), 0, (int) (3 * dp));
        box.addView(t, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return t;
    }
    private Button button(String s, boolean primary, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(s); b.setAllCaps(false); b.setTextSize(15);
        b.setMinHeight(0); b.setMinimumHeight(0);
        b.setPadding((int) (12 * dp), (int) (10 * dp), (int) (12 * dp), (int) (10 * dp));
        b.setTextColor(primary ? Color.BLACK : Color.WHITE);
        GradientDrawable g = new GradientDrawable();
        g.setCornerRadius(12 * dp);
        g.setColor(primary ? Color.rgb(120, 200, 255) : Color.rgb(48, 52, 60));
        b.setBackground(g);
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (320 * dp), LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.topMargin = (int) (8 * dp);
        lp.gravity = Gravity.CENTER_HORIZONTAL;
        box.addView(b, lp);
        b.setFocusable(true);
        return b;
    }
    /* a permissão não conta como passo (muitas vezes já está dada): 4 passos */
    private String stepLabel(int s) { return single || s == ST_PERM ? "" : "Passo " + s + " de 4"; }

    private void show(int s) {
        step = s;
        box.removeAllViews();
        text("ATV's Freestyle" + (single ? "" : "  ·  " + stepLabel(s)), 18, Color.rgb(120, 200, 255), true);
        switch (s) {
        case ST_PERM:
            text("Acesso ao armazenamento", 20, Color.WHITE, true);
            text("O app precisa ler os arquivos do seu jogo e gravar o save e os logs nas pastas que você escolher. " +
                 "Na próxima tela, ative \"Permitir acesso para gerenciar todos os arquivos\" e volte para o app.", 15, Color.LTGRAY, false);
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
            text("Pasta dos logs", 20, Color.WHITE, true);
            text("Escolha a pasta onde será criada a pasta \"Logs\" (relatórios para achar erros)." +
                 (prefs.getString(KEY_LOGS, null) != null ? "\nAtual: " + logsDir(this).getAbsolutePath() : ""), 14, Color.LTGRAY, false);
            button("Escolher pasta", true, v -> pick(REQ_LOGS)).requestFocus();
            if (prefs.getString(KEY_LOGS, null) != null) button("Manter a atual", false, v -> next());
            break;
        case ST_SAVE:
            text("Pasta do save", 20, Color.WHITE, true);
            text("Escolha a pasta onde será criada a pasta \"Save\" (progresso e configurações). O save que você já tem é copiado para ela." +
                 (prefs.getString(KEY_SAVE, null) != null ? "\nAtual: " + saveDir(this).getAbsolutePath() : ""), 14, Color.LTGRAY, false);
            button("Escolher pasta", true, v -> pick(REQ_SAVE)).requestFocus();
            if (prefs.getString(KEY_SAVE, null) != null) button("Manter a atual", false, v -> next());
            break;
        case ST_GAME: {
            String dir = prefs.getString(KEY_DIR, null);
            text("Pasta do jogo", 20, Color.WHITE, true);
            text("Escolha a pasta do seu jogo: a que contém o Pure.exe e a pasta Data." +
                 (dir != null ? "\n\nAtual: " + dir : ""), 15, Color.LTGRAY, false);
            button("Escolher pasta", true, v -> pick(REQ_GAME)).requestFocus();
            if (dir != null && hasExe(new File(dir))) button("Manter a atual", false, v -> next());
            button("Sair", false, v -> finish());
            break;
        }
        case ST_PREP:
            prepare();
            break;
        }
    }

    /* ---------- preparação com dicas ---------- */
    private static final String[] TIPS = {
        "Toque e segure o ícone do app para trocar a pasta do jogo, do save ou dos logs.",
        "Toque e segure o ícone e use \"Criar Atalho\" para pôr na tela inicial um atalho com a imagem e o nome que quiser.",
        "Durante o jogo, deslize da borda esquerda ou aperte Select/View no controle para abrir o menu lateral (fecha com B).",
        "No menu lateral você liga o painel de desempenho (FPS, CPU, GPU, temperatura) e escolhe linha ou coluna.",
        "No menu lateral, \"Botões na tela\" troca os ícones do jogo entre PC, Xbox e PlayStation.",
        "No menu lateral, \"Filtro de imagem\" deixa as cores mais vivas e a imagem mais nítida, em tempo real.",
        "O save fica na pasta Save que você escolheu: dá para copiar e guardar um backup quando quiser.",
        "Se você apagar os dados do app, o save não se perde: no próximo passo a passo a pasta Save vira Save_Old (depois Save_Old2, Save_Old3...) e o jogo começa um save novo.",
        "Para voltar a um save antigo: renomeie a pasta Save atual para outro nome e tire o \"_Old...\" da pasta que você quer, deixando só \"Save\". O jogo sempre lê a pasta chamada Save.",
        "Este app não traz nenhum arquivo do jogo: ele usa a sua cópia, e o código roda nativo no processador ARM64.",
    };
    private int prepGen;
    private void prepare() {
        final boolean xl = Recomp.available(this);
        text("Preparando o jogo", 20, Color.WHITE, true);
        final ProgressBar pb = xl ? new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal) : new ProgressBar(this);
        if (xl) {
            pb.setMax(1000);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams((int) (320 * dp), LinearLayout.LayoutParams.WRAP_CONTENT);
            lp.gravity = Gravity.CENTER_HORIZONTAL;
            box.addView(pb, lp);
        } else box.addView(pb);
        /* "Recompilado: N%" logo abaixo da barra; as dicas por baixo */
        TextView status = text("Conferindo os arquivos…", 15, Color.rgb(200, 200, 210), false);
        TextView tip = text(TIPS[0], 16, Color.rgb(230, 230, 180), false);
        Handler h = new Handler(Looper.getMainLooper());
        final int[] i = { 0 };
        Runnable rot = new Runnable() { public void run() {
            if (step != ST_PREP) return;
            i[0] = (i[0] + 1) % TIPS.length; tip.setText(TIPS[i[0]]); h.postDelayed(this, 5000);
        }};
        h.postDelayed(rot, 5000);
        final int gen = ++prepGen;
        new Thread(() -> {
            long t0 = System.currentTimeMillis();
            String m0 = checkGame();
            if (m0 == null && xl) m0 = translate(h, pb, status);
            final String msg = m0;
            /* tempo mínimo para dar para ler as dicas na primeira abertura */
            long left = (prefs.getBoolean(KEY_SETUP, false) || xl ? 0 : 9000) - (System.currentTimeMillis() - t0);
            if (left > 0) try { Thread.sleep(left); } catch (InterruptedException e) { }
            h.post(() -> {
                /* a tela pode ter sido refeita (girar, voltar ao app): só a preparação mais recente responde */
                if (gen != prepGen || step != ST_PREP) return;
                if (msg != null) { status.setText(msg); button("Escolher a pasta do jogo", true, v -> show(ST_GAME)); return; }
                prefs.edit().putBoolean(KEY_SETUP, true).apply();
                if (xl) {   /* recompilação terminada: o jogo abre pelo botão */
                    button("Abrir jogo", true, v -> { step = -1; startGame(); });
                    return;
                }
                step = -1;
                startGame();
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
        h.post(() -> { pb.setProgress(1000); status.setText("Recompilado: 100%"); });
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
                prefs.edit().putString(KEY_DIR, gdir.getAbsolutePath()).apply();
                next();
            } else {
                new android.app.AlertDialog.Builder(this)
                    .setTitle("Versão do jogo diferente")
                    .setMessage("Estes arquivos não são a versão que o app conhece:\n\n" + bad
                        + "\nO app foi preparado para o Pure.exe 1.0.0.1 (agosto de 2008) com as DLLs que vêm com ele. "
                        + "Com outra versão o jogo provavelmente não abre ou fecha sozinho.\n\n"
                        + "Veja no GitHub do projeto qual versão é a certa.")
                    .setPositiveButton("Escolher outra pasta", (d, w) -> pick(REQ_GAME))
                    .setNegativeButton("Usar mesmo assim", (d, w) -> {
                        prefs.edit().putString(KEY_DIR, gdir.getAbsolutePath()).apply();
                        next();
                    })
                    .show();
            }
        } else if (req == REQ_LOGS) {
            File logs = sub(dir, "Logs");
            if (!logs.isDirectory() && !logs.mkdirs()) { Toast.makeText(this, "Não consegui criar a pasta Logs aí.", Toast.LENGTH_LONG).show(); return; }
            prefs.edit().putString(KEY_LOGS, logs.getAbsolutePath()).apply();
            Toast.makeText(this, "Logs em " + logs.getAbsolutePath(), Toast.LENGTH_SHORT).show();
            next();
        } else if (req == REQ_SAVE) {
            File save = sub(dir, "Save");
            /* Passo a passo de novo (app novo ou "Apagar dados"): uma pasta Save
               que já exista ali não é apagada nem misturada; vira Save_Old,
               Save_Old2, ... e o jogo começa um save novo. Para voltar a um save
               antigo basta renomear a pasta dele para "Save". */
            String renamed = null;
            if (!prefs.getBoolean(KEY_SETUP, false) && save.isDirectory() && !isEmpty(save)) {
                File o = new File(save.getParentFile(), "Save_Old");
                for (int k = 2; o.exists(); k++) o = new File(save.getParentFile(), "Save_Old" + k);
                if (save.renameTo(o)) { renamed = o.getName(); save = new File(save.getParentFile(), "Save"); }
                else { Toast.makeText(this, "Não consegui renomear a pasta Save antiga.", Toast.LENGTH_LONG).show(); return; }
            }
            if (!save.isDirectory() && !save.mkdirs()) { Toast.makeText(this, "Não consegui criar a pasta Save aí.", Toast.LENGTH_LONG).show(); return; }
            File old = saveDir(this);
            int copied = 0;
            if (!old.getAbsolutePath().equals(save.getAbsolutePath()) && isEmpty(save) && old.isDirectory())
                copied = copyTree(old, save);
            prefs.edit().putString(KEY_SAVE, save.getAbsolutePath()).apply();
            if (renamed != null)
                Toast.makeText(this, "A pasta Save que já existia virou " + renamed + ". Um save novo foi criado.", Toast.LENGTH_LONG).show();
            else Toast.makeText(this, copied > 0 ? "Save copiado para " + save.getAbsolutePath() + " (" + copied + " arquivos)"
                                            : "Save em " + save.getAbsolutePath(), Toast.LENGTH_LONG).show();
            next();
        }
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

    private void startGame() {
        Intent i = new Intent(this, MainActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        finish();
    }
}
