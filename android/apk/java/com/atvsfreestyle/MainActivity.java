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
   desempenho, medição, sair; a troca de pastas fica
   no toque longo do ícone). Start fica com o jogo (Esc). */
public class MainActivity extends SDLActivity {
    static volatile boolean used;   /* o jogo já rodou neste processo: as pastas dele não mudam mais */
    static native void nativeSetMenu(boolean open);
    static native void nativeRedraw();                    /* redesenha o quadro congelado com a opção nova */
    static native void nativeSetOption(int what, int v);
    static final int OPT_ASYNC = 0, OPT_PACING = 1, OPT_UNLOCK = 2, OPT_PROF = 3, OPT_PAD_STYLE = 4, OPT_TEXTS = 5, OPT_DUB = 6, OPT_LEG_VIDEO = 7, OPT_POST_FX = 8;

    /* o SDL liga o acelerômetro sozinho e a interface acordava a cada leitura
       (~50 por segundo) durante a corrida; o jogo não usa esse sensor */
    @Override protected org.libsdl.app.SDLSurface createSDLSurface(android.content.Context c) {
        return new org.libsdl.app.SDLSurface(c) { @Override public void enableSensor(int type, boolean on) { } };
    }

    private HudOverlay hud;
    private LanView lan;       /* corrida em rede: nomes no rodapé e avisos */
    private HeatView heat;                 /* emoji de temperatura */
    private TouchControls touch;
    private final android.os.Handler ui = new android.os.Handler(android.os.Looper.getMainLooper());
    private boolean menuOpen;
    private float dp;
    private SharedPreferences prefs;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        used = true;
        /* 0.43: a tela nunca apaga com o jogo aberto */
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        prefs = getSharedPreferences(LauncherActivity.PREFS, MODE_PRIVATE);
        Lang.load(this, prefs);
        String dir = prefs.getString(LauncherActivity.KEY_DIR, "");
        File logs = LauncherActivity.logsDir(this);
        logs.mkdirs();
        keepOldLogs(logs);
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
            /* 0.47: o assíncrono passa a começar desligado, também para quem tinha a opção salva */
            if (prefs.getInt("async_ver", 0) < 47) prefs.edit().putBoolean("dxvk_async", false).putInt("async_ver", 47).apply();
            /* 0.57: numa instalação nova o painel começa desligado; quem já usava o app fica como estava */
            if (!prefs.contains("hud_mask")) prefs.edit().putInt("hud_mask", prefs.contains("hud") && prefs.getBoolean("hud", true) ? 0xFF : 0).apply();
            /* 0.55: o 1% low entra ligado uma vez no painel de quem já o usava; depois vale o que estiver no menu */
            if (!prefs.contains("low1_ver")) {
                int m = prefs.getInt("hud_mask", 0);
                prefs.edit().putInt("hud_mask", m == 0 ? 0 : m | 512).putInt("low1_ver", 55).apply();
            }
            android.system.Os.setenv("DXVK_ASYNC", prefs.getBoolean("dxvk_async", false) ? "1" : "0", true);
            android.system.Os.setenv("ATV_UNLOCK_ALL", prefs.getBoolean("liberar_tudo", false) ? "1" : "0", true);
            /* textos do jogo em português: o runtime troca cada texto na memória (assets/pt.bin) */
            File pt = new File(getFilesDir(), "pt.bin");
            copyAsset("pt.bin", pt);
            android.system.Os.setenv("ATV_TEXTS", pt.getAbsolutePath(), true);
            android.system.Os.setenv("ATV_TEXTS_ON", prefs.getBoolean("textos_pt", true) ? "1" : "0", true);
            android.system.Os.setenv("ATV_LEGENDA_VIDEO", prefs.getBoolean("legenda_video", false) ? "1" : "0", true);
            /* narrador em português: as falas são lidas direto de dentro do APK, sem ocupar espaço de novo */
            long at = dubOffset(this);
            if (at >= 0) {
                android.system.Os.setenv("ATV_VOZ", getPackageCodePath(), true);
                android.system.Os.setenv("ATV_VOZ_OFF", Long.toString(at), true);
                android.system.Os.setenv("ATV_DUBLAGEM", prefs.getBoolean("dublagem", true) ? "1" : "0", true);
            }
            /* pasta de efeitos escolhida no passo 3 (senão a DXVK usa a pasta interna do app) */
            File fx = Drivers.fxDir(this);
            if (fx != null && (fx.isDirectory() || fx.mkdirs()) && fx.canWrite()) android.system.Os.setenv("DXVK_STATE_CACHE_PATH", fx.getAbsolutePath(), true);
            /* driver de vídeo importado (libadrenotools) */
            Drivers.Info drv = Drivers.active(this);
            android.system.Os.setenv("ATV_NATIVE_LIB_DIR", getApplicationInfo().nativeLibraryDir, true);
            if (drv != null) {
                android.system.Os.setenv("ATV_DRIVER_DIR", new File(Drivers.root(this), drv.id).getAbsolutePath(), true);
                android.system.Os.setenv("ATV_DRIVER_NAME", drv.lib, true);
                android.system.Os.setenv("ATV_DRIVER_LABEL", Drivers.label(drv), true);
                android.system.Os.setenv("ATV_DRIVER_OKFILE", Drivers.okFile(this).getAbsolutePath(), true);
                Drivers.markTry(this, drv);
            } else { android.system.Os.unsetenv("ATV_DRIVER_DIR"); android.system.Os.unsetenv("ATV_DRIVER_NAME"); }
            android.system.Os.setenv("ATV_PAD_STYLE", padStyleEffective(), true);
            int tier = Hardware.tier(this, prefs);
            android.system.Os.setenv("ATV_DEF_TIER", Integer.toString(tier), true);
            if (!prefs.contains("fps_lim")) prefs.edit().putInt("fps_lim", Hardware.fpsLimit(tier, Hardware.maxHz(getWindowManager().getDefaultDisplay()))).apply();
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
        if (HudOverlay.logDir != null) Relatorio.start(this, prefs, logs, dir);
        super.onCreate(savedInstanceState);
        watchWifi();
        dp = getResources().getDisplayMetrics().density;
        /* usa também a área do furo da câmera: imagem na tela inteira */
        try {
            android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
            lp.layoutInDisplayCutoutMode = android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(lp);
        } catch (Throwable e) { }
        try {
            touch = new TouchControls(this, prefs);
            touch.setHost(new TouchControls.Host() {
                @Override public void onEditDone() { onTouchEditDone(); }
                @Override public void onKeyboard() { showTextEntry(); }
                @Override public void onPhoto() { startPhoto(); }
            });
            touch.setStyle(padStyleEffective());
            logPads();
            ((android.hardware.input.InputManager) getSystemService(INPUT_SERVICE)).registerInputDeviceListener(padWatch, ui);
            addContentView(touch, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            touch.setVisibility(touchWanted() && !controllerConnected() ? View.VISIBLE : View.GONE);
            ui.postDelayed(textPoll, 500);
        } catch (Throwable e) { touch = null; }
        try {
            heat = new HeatView(this, screenH() / 1220f);
            addContentView(heat, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            lan = new LanView(this, prefs.getString(LauncherActivity.KEY_DIR, ""));
            addContentView(lan, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            ui.postDelayed(lanPoll, 1000);
            speed = new SpeedView(this, prefs.getString(LauncherActivity.KEY_DIR, ""));
            addContentView(speed, new FrameLayout.LayoutParams(1, 1));
            ui.postDelayed(speedPoll, 1000);
            updView = new UpdateView(this, prefs.getString(LauncherActivity.KEY_DIR, ""));
            addContentView(updView, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            Updater.start(this);
            ui.postDelayed(updPoll, 300);
            hud = new HudOverlay(this);
            hud.heat = heat::setTemp;
            hud.setMask(hudMask());
            hud.setVisibility(hudVisible() ? View.VISIBLE : View.GONE);
            addContentView(hud, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT,
                ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP | Gravity.START));
            hud.setColumn(prefs.getBoolean("hud_col", false));
            hud.setListener(new HudOverlay.Listener() {
                @Override public void onHudChanged(boolean col, float cx, float y) {
                    prefs.edit().putBoolean("hud_col", col).putFloat("hud_cx", cx).putFloat("hud_y", y).apply();
                    placeHeat(0);
                }
                @Override public void onHudMoved() { if (!menuOpen) placeHeat(0); }
            });
            /* posição salva; na primeira vez, centralizado no topo */
            hud.post(() -> {
                if (!prefs.contains("hud_cx") && prefs.contains("hud_x"))
                    prefs.edit().putFloat("hud_cx", hud.oldCenter(prefs.getFloat("hud_x", 0))).remove("hud_x").apply();
                hudHome();
            });
            addContentView(edgeStrip(), new FrameLayout.LayoutParams((int) (18 * dp), ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
            skipIcon = new SkipView(this);
            skipIcon.language(prefs.getBoolean("textos_pt", true));
            skipIcon.setVisibility(View.GONE);
            addContentView(skipIcon, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            ui.postDelayed(skipPoll, 1000);
            photo = new PhotoMode(this);
            addContentView(photo, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            buildMenu();
        } catch (Exception e) { }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "dxvk_d3d9", "main" };
    }

    private void copyAsset(String name, File to) {
        try (java.io.InputStream in = getAssets().open(name); java.io.OutputStream out = new java.io.FileOutputStream(to)) {
            byte[] b = new byte[16384];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
        } catch (java.io.IOException e) { to.delete(); }
    }

    /* faixa invisível na borda esquerda: arrastar para a direita abre o menu */
    private View edgeStrip() {
        View v = new View(this);
        v.setOnTouchListener(new View.OnTouchListener() {
            float x0;
            @Override public boolean onTouch(View view, MotionEvent e) {
                if (e.getActionMasked() == MotionEvent.ACTION_DOWN) { x0 = e.getRawX(); return touch == null || !touch.photoAt(e.getX() + view.getLeft(), e.getY() + view.getTop()); }
                if (e.getActionMasked() == MotionEvent.ACTION_MOVE && !menuOpen && e.getRawX() - x0 > 40 * dp) { openMenu(); return true; }
                return true;
            }
        });
        return v;
    }

    /* 0.43: abrir o jogo não apaga mais o teste anterior. Os arquivos da
       abertura anterior vão para Logs/Anteriores/<data e hora>; ficam as 3
       últimas. A abertura atual continua gravando direto em Logs. */
    static void keepOldLogs(File logs) {
        try {
            File[] fs = logs.listFiles(File::isFile);
            if (fs == null || fs.length == 0) return;
            long newest = 0;
            for (File f : fs) newest = Math.max(newest, f.lastModified());
            File old = new File(logs, "Anteriores");
            String name = new java.text.SimpleDateFormat("yyyy-MM-dd HH-mm-ss", java.util.Locale.ROOT).format(new java.util.Date(newest));
            File dst = new File(old, name);
            dst.mkdirs();
            for (File f : fs) if (!f.renameTo(new File(dst, f.getName()))) f.delete();
            File[] ds = old.listFiles(File::isDirectory);
            if (ds != null && ds.length > 3) {
                java.util.Arrays.sort(ds, (x, y) -> x.getName().compareTo(y.getName()));
                for (int i = 0; i < ds.length - 3; i++) deleteTree(ds[i]);
            }
        } catch (Throwable e) { }
    }
    private static void deleteTree(File f) {
        File[] c = f.listFiles();
        if (c != null) for (File x : c) deleteTree(x);
        f.delete();
    }

    /* menu lateral novo (0.43): ver SideMenu */
    private SideMenu side;
    private int hudMask() { return prefs.getInt("hud_mask", 0); }
    private boolean hudVisible() { return hudMask() != 0; }
    private int screenH() {
        int sh = getResources().getDisplayMetrics().heightPixels;
        try { if (android.os.Build.VERSION.SDK_INT >= 30) sh = getWindowManager().getCurrentWindowMetrics().getBounds().height(); } catch (Throwable e) { }
        return sh;
    }
    /* menuW: largura do menu lateral, se ele estiver aberto */
    private void placeHeat(int menuW) {
        if (heat != null) heat.place(prefs.getInt("heat_pos", HeatView.PADRAO), menuW, hud);
    }
    private void buildMenu() {
        SharedPreferences.Editor ed = prefs.edit();
        /* o limite de 45 saiu do menu */
        if (prefs.getInt("fps_lim", 60) == 45) ed.putInt("fps_lim", 60);
        /* filtro de cor: fora do menu por enquanto, imagem sempre original */
        ed.putInt("grade", 0);
        ed.apply();
        applyGrade();
        applyShadow();
        for (String k : POST_FX) applyPostFx(k);
        applyFps();
        side = new SideMenu(this, prefs, screenH(), new SideMenu.Host() {
            @Override public void close() { closeMenu(); }
            @Override public void quit() { MainActivity.this.quit(); }
            @Override public void photo() { startPhoto(); }
            @Override public void editTouch() { MainActivity.this.editTouch(); }
            @Override public void changed(String key) { optionChanged(key); }
            @Override public void extra(String what) { extraAction(what); }
            @Override public void section(String key) { showSection(key); }
            @Override public void confirm(String title, String msg, String yes, String no, Runnable r) {
                if (dialog != null) return;
                dialog = new DirtDialog(MainActivity.this, side.px(1000) / 1000f, title, msg, yes, no, r, () -> dialog = null);
            }
            @Override public void restart() { MainActivity.this.restart(); }
        });
        side.root.setVisibility(View.GONE);
        addContentView(side.root, new FrameLayout.LayoutParams(side.width(), ViewGroup.LayoutParams.MATCH_PARENT, Gravity.START));
    }

    /* ---------- Extras (0.43) ---------- */
    static final String REPO = "https://github.com/FranciscoNexus/ATV-s-Freestyle";
    private void toast(String t) { android.widget.Toast.makeText(this, t, android.widget.Toast.LENGTH_LONG).show(); }
    private void openUrl(String u) {
        try { startActivity(new Intent(Intent.ACTION_VIEW, android.net.Uri.parse(u)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)); }
        catch (Exception e) { toast(Lang.s("Não achei um navegador para abrir a página", "Could not find a browser to open the page")); }
    }
    private void extraAction(String what) {
        jlog("menu: extras " + what);
        if (what.equals("update")) {
            if (!Updater.official(this)) { toast(Lang.s("Este é o app de teste: ele não se atualiza sozinho", "This is the test app: it does not update itself")); return; }
            toast(Lang.s("Procurando atualização…", "Checking for updates…"));
            Updater.check(this, (code, v) -> {
                if (code == 0) toast(Lang.s("Você já está na versão mais nova (", "You already have the latest version (") + Updater.installedVersion(this) + ")");
                else if (code == 1) { toast(Lang.s("Versão ", "Version ") + v + Lang.s(" baixada. Instalando…", " downloaded. Installing…")); Updater.install(this, true); }
                else toast(Lang.s("Não deu para procurar agora. Confira a internet e tente de novo.", "Could not check right now. Check your internet connection and try again."));
            });
        } else if (what.equals("bug")) {
            String zip = zipLogs();
            String body = Lang.s("**O que aconteceu:**\n\n\n**Como repetir:**\n\n\n---\n", "**What happened:**\n\n\n**How to reproduce it:**\n\n\n---\n")
                + Lang.s("Versão: ", "Version: ") + Updater.installedVersion(this) + Lang.s("\nAparelho: ", "\nDevice: ") + android.os.Build.MANUFACTURER + " " + android.os.Build.MODEL
                + "\nAndroid: " + android.os.Build.VERSION.RELEASE + "\n\n"
                + (zip != null ? Lang.s("Logs: anexe o arquivo **", "Logs: attach the file **") + zip + Lang.s("** (pasta Download do celular) arrastando ou tocando em \"Paste, drop, or click to add files\".", "** (in your phone's Download folder) by dragging it or tapping \"Paste, drop, or click to add files\".") : Lang.s("Logs: anexe os arquivos da pasta Logs do app.", "Logs: attach the files from the app Logs folder."));
            try {
                openUrl(REPO + "/issues/new?title=" + java.net.URLEncoder.encode(Lang.s("Problema: ", "Problem: "), "UTF-8")
                    + "&body=" + java.net.URLEncoder.encode(body, "UTF-8"));
            } catch (Exception e) { openUrl(REPO + "/issues/new"); }
            if (zip != null) toast(Lang.s("Logs juntados em Download/", "Logs packed into Download/") + zip + Lang.s(" para anexar", ", ready to attach"));
        } else if (what.equals("credits")) {
            openUrl(REPO + "#readme");
        } else if (what.equals("driver_import")) {
            LauncherActivity.pickDriver(this, REQ_DRIVER);
        }
    }
    static final int REQ_DRIVER = 77;
    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req == REQ_DRIVER && res == RESULT_OK && data != null && data.getData() != null)
            LauncherActivity.importDriver(this, data.getData(), () -> { if (side != null) side.refresh(); toast(Lang.s("Driver importado. Ele vale quando o jogo reabrir", "Driver imported. It applies when the game reopens")); });
    }
    /* junta a pasta Logs (atual e anteriores) num .zip em Download */
    private String zipLogs() {
        try {
            File logs = LauncherActivity.logsDir(this);
            String name = "ATVsFreestyle-logs-" + new java.text.SimpleDateFormat("yyyy-MM-dd-HHmm", java.util.Locale.ROOT).format(new java.util.Date()) + ".zip";
            File out = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS), name);
            try (java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(new java.io.FileOutputStream(out))) {
                addZip(z, logs, "");
            }
            return name;
        } catch (Throwable e) { jlog("logs: zip falhou " + e); return null; }
    }
    private static void addZip(java.util.zip.ZipOutputStream z, File dir, String pre) throws java.io.IOException {
        File[] fs = dir.listFiles();
        if (fs == null) return;
        for (File f : fs) {
            if (f.isDirectory()) { addZip(z, f, pre + f.getName() + "/"); continue; }
            z.putNextEntry(new java.util.zip.ZipEntry(pre + f.getName()));
            try (java.io.FileInputStream in = new java.io.FileInputStream(f)) {
                byte[] b = new byte[65536]; int n;
                while ((n = in.read(b)) > 0) z.write(b, 0, n);
            }
            z.closeEntry();
        }
    }

    private void optionChanged(String key) {
        Object val = prefs.getAll().get(key);
        jlog("menu: " + key + (val != null ? " = " + val : ""));
        switch (key) {
            case "hud":
                if (hud != null) {
                    hud.setMask(hudMask());
                    boolean col = prefs.getBoolean("hud_col", false);
                    if (hud.isColumn() != col) hud.setColumn(col);
                    showSection("painel");
                }
                break;
            case "tc_on":
                if (touch != null) touch.releaseAll();
                applyPadStyle();   /* no automático o desenho depende de haver botões na tela */
                showSection("ctrl");
                break;
            case "pad_style":
                applyPadStyle();
                if (touch != null) touch.showPreview();
                break;
            case "tc_haptic":
                if (touch != null) touch.setHaptic(prefs.getBoolean("tc_haptic", true));
                break;
            case "heat_pos": showSection("painel"); break;
            case "sgsr": applyGrade(); redraw(); break;
            case "fps_lim": applyFps(); break;
            case "sombra": applyShadow(); redraw(); break;
            case "fx_cor": case "fx_bloom": case "fx_desfoque": applyPostFx(key); redraw(); break;
            case Lang.KEY:   /* o menu se refaz sozinho; aqui, o painel e os botões de toque */
                if (touch != null) touch.invalidate();
                if (hud != null) hud.setMask(hudMask());
                for (String k : new String[] { "textos_pt", "legenda_video", "dublagem" }) optionChanged(k);   /* mudam junto com o idioma */
                break;
            case "textos_pt":
                option(OPT_TEXTS, prefs.getBoolean("textos_pt", true));
                if (skipIcon != null) { skipIcon.language(prefs.getBoolean("textos_pt", true)); skipIcon.invalidate(); }
                break;
            case "legenda_video": option(OPT_LEG_VIDEO, prefs.getBoolean("legenda_video", false)); break;
            case "dublagem": option(OPT_DUB, prefs.getBoolean("dublagem", true)); break;
            case "prof": option(OPT_PROF, prefs.getBoolean("prof", false)); break;
            case "pacing": option(OPT_PACING, prefs.getBoolean("pacing", false)); break;
            case "dxvk_async": option(OPT_ASYNC, prefs.getBoolean("dxvk_async", false)); break;
            case "liberar_tudo": option(OPT_UNLOCK, prefs.getBoolean("liberar_tudo", false)); break;
        }
    }
    /* posição do pacote de vozes dentro do APK (guardado sem compressão); -1 = esta montagem não tem */
    static long dubOffset(android.content.Context c) {
        try (android.content.res.AssetFileDescriptor f = c.getAssets().openFd("narrador.voz")) { return f.getStartOffset(); }
        catch (Throwable e) { return -1; }
    }
    private void option(int what, boolean on) { try { nativeSetOption(what, on ? 1 : 0); } catch (Throwable e) { } }
    private void redraw() { try { nativeRedraw(); } catch (Throwable e) { } }
    private void applyPadStyle() {
        String st = padStyleEffective();
        try { android.system.Os.setenv("ATV_PAD_STYLE", st, true); nativeSetOption(OPT_PAD_STYLE, 0); } catch (Throwable e) { }
        if (touch != null) touch.setStyle(st);
        redraw();
    }

    /* com o menu aberto, os botões de toque e o painel de desempenho aparecem ao
       lado dele só enquanto a seção deles está aberta */
    private boolean touchBefore;   /* os botões estavam na tela quando o menu abriu */
    private void showSection(String key) {
        if (!menuOpen) return;
        if (touch != null) touch.setVisibility("ctrl".equals(key) && touchWanted() ? View.VISIBLE : View.GONE);
        if (hud != null) {
            boolean on = "painel".equals(key) && hudVisible();
            hud.setVisibility(on ? View.VISIBLE : View.GONE);
            if (on) hud.post(() -> { if (menuOpen) { hud.besideMenu(side.width()); placeHeat(side.width()); } });
        }
        if (heat != null) {
            heat.setVisibility("painel".equals(key) ? View.VISIBLE : View.GONE);
            placeHeat(side.width());
        }
    }
    private void hudBack() {
        if (heat != null) heat.setVisibility(View.VISIBLE);
        if (hud == null) return;
        hud.setVisibility(hudVisible() ? View.VISIBLE : View.GONE);
        hud.post(() -> {
            if (menuOpen) return;
            hudHome();
        });
    }
    private void hudHome() {
        hud.putAt(prefs.getFloat("hud_cx", ((View) hud.getParent()).getWidth() / 2f), prefs.getFloat("hud_y", 0));
        placeHeat(0);
    }
    private DirtDialog dialog;
    private void restart() {
        jlog("reabrindo o app");
        try { RestartActivity.go(this); } catch (Throwable e) { toast(Lang.s("Não deu para reabrir. Feche e abra o jogo.", "Could not reopen. Close the game and open it again.")); return; }
        try { finishAndRemoveTask(); } catch (Throwable e) { }
    }


    /* ---------- controles de toque ---------- */
    private boolean touchWanted() { return prefs.getBoolean("tc_on", true); }
    /* caixa de texto acima do teclado do celular; OK ou Enter manda o texto
       para o jogo como teclas (apaga o que havia, digita e confirma com Enter) */
    private LinearLayout textBox;
    private void showTextEntry() {
        if (textBox != null) return;
        final android.widget.EditText et = new android.widget.EditText(this);
        et.setSingleLine(true);
        et.setTextColor(Color.BLACK);
        et.setTextSize(18);
        et.setHint(Lang.s("Digite e toque em OK", "Type and tap OK"));
        /* começa com o nome que já está no jogo, todo selecionado: dá para apagar ou mudar só um pedaço */
        try { String now = TouchControls.nativeTextGet(); if (now != null && now.length() > 0) { et.setText(now); et.setSelectAllOnFocus(true); } } catch (Throwable e) { }
        et.setImeOptions(android.view.inputmethod.EditorInfo.IME_ACTION_DONE | android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        et.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        et.setFilters(new android.text.InputFilter[] { new android.text.InputFilter.LengthFilter(TouchControls.nativeTextActive() >= 2 ? 14 : 24) });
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
        TextView cancel = new TextView(this); cancel.setText(Lang.s("Cancelar", "Cancel")); cancel.setTextColor(Color.rgb(180, 180, 190)); cancel.setTextSize(16);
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

    /* Aviso de pular vídeo: o runtime tira o texto do jogo e diz qual vídeo está
       na tela (1 = apresentação da pista, 2 = tutorial com narração e legenda);
       aqui desenhamos "Aperte (B) para pular" inteiro, com o botão do controle (B
       ou ○) recortado da imagem circle_buttons do próprio jogo (Common.textures,
       128x64, 32 bits). No tutorial ele fica logo acima da caixa da legenda. No estilo PC vale o texto original do jogo. */
    /* ---------- modo foto ----------
       Entra pelo botão de câmera da tela ou pelo do menu lateral; sai pelo voltar do
       Android (sem abrir o menu) ou pelo B do controle. */
    private PhotoMode photo;
    private boolean photoOn, photoB, photoTouch, photoSeen;   /* B apertado dentro do modo; botões de toque estavam na tela */
    private long photoT;
    private static boolean racing() { try { return TouchControls.nativeRaceState() == 1; } catch (Throwable e) { return false; } }
    private void startPhoto() {
        if (photo == null || photoOn || !menuOpen && !racing() || touch != null && touch.isEditing()) return;
        photoTouch = menuOpen ? touchBefore : touch != null && touch.getVisibility() == View.VISIBLE;
        photoOn = true; photoB = photoSeen = false; photoT = android.os.SystemClock.uptimeMillis();
        try { PhotoMode.nativePhoto(true); } catch (Throwable e) { photoOn = false; return; }
        if (menuOpen) closeMenu();
        if (touch != null) { touch.setFrozen(true); touch.setVisibility(View.GONE); }
        if (hud != null) hud.setVisibility(View.GONE);
        if (heat != null) heat.setVisibility(View.GONE);
        if (skipIcon != null) skipIcon.setVisibility(View.GONE);
        photo.open();
        ui.removeCallbacks(photoPoll); ui.postDelayed(photoPoll, 100);
        jlog("modo foto: entrou");
    }
    private void endPhoto(String why) {
        if (!photoOn) return;
        photoOn = false;
        ui.removeCallbacks(photoPoll);
        try { PhotoMode.nativePhoto(false); } catch (Throwable e) { }
        photo.close();
        hudBack();
        if (touch != null) { touch.setFrozen(false); touch.setVisibility(photoTouch && touchWanted() ? View.VISIBLE : View.GONE); }
        jlog("modo foto: saiu (" + why + ")");
    }
    /* o jogo recusou o pedido ou a corrida acabou (online ela não para) */
    private final Runnable photoPoll = new Runnable() {
        @Override public void run() {
            if (!photoOn) return;
            int st = 2;
            try { st = PhotoMode.nativePhotoState(); } catch (Throwable e) { }
            /* 3 s seguidos sem quadros de corrida, com o app na frente: ao voltar de outro app o jogo ainda está acordando */
            if (st == 2 || !hasWindowFocus()) photoT = android.os.SystemClock.uptimeMillis();
            else if (android.os.SystemClock.uptimeMillis() - photoT > (st == 0 && !photoSeen ? 300 : 3000)) { endPhoto("o jogo encerrou"); return; }
            photoSeen |= st == 2;
            ui.postDelayed(this, 200);
        }
    };

    private SkipView skipIcon;
    private String skipStyle;
    private int skipShown;
    static final class SkipView extends View {
        private static final float SKIP_W = 0.1105f, SKIP_D = 0.0135f;
        android.graphics.Bitmap btn;
        String letter = "B";   /* só se a imagem do jogo não for encontrada */
        int video = 1;
        boolean legenda;       /* "Legendas em vídeos" ligada */
        private String before = "Press", after = "to skip";
        void language(boolean pt) { before = pt ? "Aperte" : "Press"; after = pt ? "para pular" : "to skip"; }
        private final android.graphics.Paint tp = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG),
                                             bp = new android.graphics.Paint(android.graphics.Paint.ANTI_ALIAS_FLAG | android.graphics.Paint.FILTER_BITMAP_FLAG);
        private final android.graphics.RectF r = new android.graphics.RectF();
        SkipView(android.content.Context c) {
            super(c);
            tp.setColor(Color.WHITE);
            tp.setTypeface(android.graphics.Typeface.create(android.graphics.Typeface.SANS_SERIF, android.graphics.Typeface.BOLD_ITALIC));
        }
        @Override protected void onDraw(android.graphics.Canvas cv) {
            int w = getWidth(), h = getHeight();
            if (w <= 0) return;
            boolean story = video == 2 && legenda;   /* acima da caixa; sem legenda, no pé da tela */
            float d = w * SKIP_D;
            /* tamanho da letra para o aviso em inglês ocupar a mesma largura do original; o português usa a mesma letra */
            tp.setTextSize(100f);
            float ts = 100f * (w * SKIP_W - 1.7f * d) / (tp.measureText("Press") + tp.measureText("to skip"));
            ts = Math.min(ts, h * 0.0242f);   /* 0.59: mesma altura das letras da legenda do jogo */
            tp.setTextSize(ts);
            tp.setShadowLayer(ts * 0.12f, ts * 0.05f, ts * 0.07f, Color.argb(220, 0, 0, 0));
            float x = w * (story ? 0.1015f : 0.106f), cy = h * (story ? 0.748f : 0.873f);
            float base = cy - (tp.ascent() + tp.descent()) / 2f, half = ts * 0.72f, gap = ts * 0.32f;
            cv.drawText(before, x, base, tp);
            x += tp.measureText(before) + gap;
            if (btn != null) {
                r.set(x, cy - half, x + 3 * half, cy + half);   /* esticado como no rodapé do jogo */
                cv.drawBitmap(btn, null, r, bp);
                x += 3 * half + gap;
            } else {
                cv.drawText(letter, x, base, tp);
                x += tp.measureText(letter) + gap;
            }
            cv.drawText(after, x, base, tp);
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
                int cx = style.equals("ps") ? 0 : 1, cy = style.equals("ps") ? 1 : 0;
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
                int want = menuOpen || photoOn || st.equals("pc") ? 0 : TouchControls.nativeSkipPrompt();
                if (want != skipShown || want != 0 && !st.equals(skipStyle)) {
                    if (want != 0 && !st.equals(skipStyle)) {
                        skipIcon.btn = loadButton(st);
                        skipIcon.letter = st.equals("ps") ? "O" : "B";
                        skipStyle = st;
                    }
                    if (want != 0) { skipIcon.video = want; skipIcon.legenda = prefs.getBoolean("legenda_video", false); }
                    skipIcon.invalidate();
                    skipIcon.setVisibility(want != 0 ? View.VISIBLE : View.GONE);
                    if (want != skipShown) jlog("aviso de pular vídeo: " + (want != 0 ? "mostrado (" + want + ")" : "escondido"));
                    skipShown = want;
                }
            } catch (Throwable e) { }
            ui.postDelayed(this, 200);
        }
    };

    private final Runnable lanPoll = new Runnable() {
        @Override public void run() {
            try { lan.update(!menuOpen && !photoOn, racing()); } catch (Throwable e) { }
            ui.postDelayed(this, 200);
        }
    };

    private SpeedView speed;
    private final Runnable speedPoll = new Runnable() {
        @Override public void run() {
            boolean on = false;
            try { on = speed.update(!menuOpen && !photoOn && racing()); } catch (Throwable e) { }
            ui.postDelayed(this, on ? 50 : 150);
        }
    };

    /* ---------- atualização ----------
       Pergunta assim que a procura acha uma versão nova, em qualquer tela antes da
       corrida; na tela do logo mostra a linha com a versão. A procura para no menu principal. */
    private UpdateView updView;
    private boolean updAsked, updWaitPerm;
    private final Runnable updPoll = new Runnable() {
        @Override public void run() {
            try {
                int scr = UpdateView.nativeScreen();
                boolean race = racing();
                if ((scr == 2 || race) && !Updater.stopped()) Updater.stop();
                if (Updater.state == Updater.FOUND && !updAsked && !race && !menuOpen && !photoOn && dialog == null && textBox == null
                    && (touch == null || !touch.isEditing()) && hasWindowFocus()) askUpdate();
                updView.update(scr == 1 && !menuOpen, scr == 1 ? Updater.message(MainActivity.this) : "");
            } catch (Throwable e) { }
            ui.postDelayed(this, 250);
        }
    };
    private void askUpdate() {
        updAsked = true;
        final String v = Updater.found;
        /* o Android não deixa o app de teste virar o oficial: só a linha da tela do logo avisa */
        if (!Updater.official(this)) { jlog("atualização: app de teste, sem pergunta"); return; }
        jlog("atualização: perguntando se quer a versão " + v);
        final boolean[] ok = { false };
        dialog = new DirtDialog(this, side != null ? side.px(1000) / 1000f : screenH() / 1080f,
            Lang.s("Atualização disponível", "Update available"),
            Lang.s("A versão " + v + " já saiu e você está na " + Updater.installedVersion(this) + ". Quer atualizar agora?",
                   "Version " + v + " is out and you are on " + Updater.installedVersion(this) + ". Do you want to update now?"),
            Lang.s("Atualizar", "Update"), Lang.s("Agora não", "Not now"),
            () -> {
                ok[0] = true;
                jlog("atualização: aceita");
                toast(Lang.s("Baixando a versão ", "Downloading version ") + v);
                Updater.accept(this, (code, ver) -> updReady(code, ver));
            }, () -> { dialog = null; ui.post(() -> { if (!ok[0]) jlog("atualização: agora não"); }); }).guard(800);
    }
    private void updReady(int code, String v) {
        if (isFinishing() || isDestroyed()) return;
        if (code != 1) { toast(Lang.s("Não deu para baixar a versão " + v + ". Tente de novo em Extras, no menu lateral.", "Could not download version " + v + ". Try again under Extras, in the side menu.")); return; }
        /* em corrida não interrompe: o quit() instala ao sair */
        if (racing() || photoOn) { toast(Lang.s("Versão " + v + " baixada. Ela será instalada ao sair do jogo.", "Version " + v + " downloaded. It will be installed when you quit the game.")); return; }
        updInstall();
    }
    private void updInstall() {
        updWaitPerm = android.os.Build.VERSION.SDK_INT >= 26 && !getPackageManager().canRequestPackageInstalls();
        Updater.install(this, true);
    }

    /* caixa de texto do jogo; a troca corrida/menus é do TouchControls */
    private int lastText;
    private final Runnable textPoll = new Runnable() {
        @Override public void run() {
            try {
                int tk = TouchControls.nativeTextActive(); boolean ta = tk != 0;
                if (touch != null) touch.setTextActive(ta);
                /* caixa de texto do jogo abriu (nome do quadriciclo etc.): abre o
                   teclado sozinho, também com controle conectado. O nome do jogo
                   em rede já escolhido não pede de novo; o botão do teclado o muda */
                if (ta && tk != lastText && tk != 2 && !menuOpen && (touch == null || !touch.isEditing())) {
                    jlog("caixa de texto do jogo aberta: abrindo o teclado");
                    showTextEntry();
                }
                if (!ta && lastText != 0 && textBox != null) { jlog("caixa de texto do jogo fechada: fechando o teclado"); closeTextEntry(textBox); }
                lastText = tk;
            } catch (Throwable e) { }
            ui.postDelayed(this, 250);
        }
    };

    /* edição: fecha o painel mas mantém o jogo congelado até Salvar */
    private void editTouch() {
        if (touch == null) return;
        menuOpen = false;
        side.root.setVisibility(View.GONE);
        if (hud != null) hud.setVisibility(View.GONE);
        if (heat != null) heat.setVisibility(View.GONE);
        touch.setVisibility(View.VISIBLE);
        touch.startEdit();
    }
    private void onTouchEditDone() {
        try { nativeSetMenu(false); } catch (Throwable e) { }
        hudBack();
        if (touch != null) { touch.setFrozen(false); touch.setVisibility(touchWanted() ? View.VISIBLE : View.GONE); }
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
        if (touch != null && !menuOpen && touch.getVisibility() == View.VISIBLE && !touch.isEditing() && fromPad(e)) {
            touch.releaseAll();
            touch.setVisibility(View.GONE);
            jlog("comando: controle (botões de toque escondidos)");
        }
    }
    @Override
    public boolean dispatchTouchEvent(MotionEvent e) {
        if (touch != null && touchWanted() && touch.getVisibility() != View.VISIBLE
            && e.getActionMasked() == MotionEvent.ACTION_DOWN && !menuOpen && !photoOn) { touch.setVisibility(View.VISIBLE); jlog("comando: toque (botões de volta)"); }
        return super.dispatchTouchEvent(e);
    }
    static native void nativeSetShadowBoost(float k);
    /* clareia o lado na sombra de pilotos e quadriciclos: 0 desligado, 1 leve, 2 forte */
    private void applyShadow() {
        int k = prefs.getInt("sombra", 0);
        try { nativeSetShadowBoost(k == 0 ? 0f : k == 1 ? 0.2f : 0.4f); } catch (Throwable e) { }
    }
    /* cor, bloom e desfoque de movimento: 0 original, 1 suave, 2 neutro ou desligado */
    private static final String[] POST_FX = { "fx_cor", "fx_bloom", "fx_desfoque" };
    private void applyPostFx(String key) {
        for (int i = 0; i < POST_FX.length; i++)
            if (POST_FX[i].equals(key)) try { nativeSetOption(OPT_POST_FX + i, prefs.getInt(key, 0)); } catch (Throwable e) { }
    }
    static native void nativeSetPresentMode(int mode);

    /* ---------- limite de FPS ----------
       O jogo espera até a hora certa de cada quadro (frametime fixo) e a tela
       do celular é pedida na taxa que combina: 24, 30, 40, 60 e 120 numa tela de
       120 Hz; 45 numa de 90 Hz. Quando a tela fica exatamente na taxa do
       limite, quem segura o ritmo é a própria tela (vsync), sem espera extra. */
    private static final int[] FPS_OPTS = { 120, 60, 45, 40, 30, 24, 0 };
    static native void nativeSetFpsLimit(int fps);
    static native void nativeSetPanelHz(float hz);
    private void applyFps() {
        final int f = prefs.getInt("fps_lim", 60);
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
    /* ---------- rede local (multiplayer) ----------
       O jogo procura partidas por difusão. O Android descarta esses pacotes para
       poupar bateria, a não ser que o app segure um MulticastLock. */
    static native void nativeSetWifi(long net);
    private android.net.wifi.WifiManager.MulticastLock lanMulti;
    private android.net.wifi.WifiManager.WifiLock lanFast;
    private void watchWifi() {
        try {
            android.net.ConnectivityManager cm = (android.net.ConnectivityManager) getSystemService(CONNECTIVITY_SERVICE);
            /* sem exigir internet: o Wi-Fi pode ser só o roteador de outro celular */
            android.net.NetworkRequest rq = new android.net.NetworkRequest.Builder()
                .addTransportType(android.net.NetworkCapabilities.TRANSPORT_WIFI)
                .removeCapability(android.net.NetworkCapabilities.NET_CAPABILITY_INTERNET).build();
            cm.registerNetworkCallback(rq, new android.net.ConnectivityManager.NetworkCallback() {
                private android.net.Network cur;
                @Override public void onAvailable(android.net.Network n) { cur = n; set(n.getNetworkHandle()); }
                @Override public void onLost(android.net.Network n) { if (n.equals(cur)) { cur = null; set(0); } }
                private void set(long h) { try { nativeSetWifi(h); } catch (Throwable e) { jlog("rede: " + e); } }
            });
        } catch (Throwable e) { jlog("rede: aviso de Wi-Fi não ligou: " + e); }
    }
    private boolean lanWas;
    private final Runnable lanOff = () -> { try { lanMulti.release(); lanFast.release(); jlog("rede: Wi-Fi liberado"); } catch (Throwable e) { } };
    /* chamado pelo nativo (net.c) quando o jogo abre o primeiro socket e fecha o último */
    public synchronized void lanActive(boolean on) {
        try {
            if (lanMulti == null) {
                android.net.wifi.WifiManager wm = (android.net.wifi.WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
                lanMulti = wm.createMulticastLock("atv-lan");
                lanMulti.setReferenceCounted(false);
                lanFast = wm.createWifiLock(android.net.wifi.WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "atv-lan");
                lanFast.setReferenceCounted(false);
            }
            if (on) { lanMulti.acquire(); lanFast.acquire(); }
            ui.removeCallbacks(lanOff);
            if (!on) ui.postDelayed(lanOff, 120000);   /* cada procura abre e fecha os sockets: o Wi-Fi não dorme entre elas */
            if (on != lanWas) jlog("rede: " + (on ? "em uso, Wi-Fi acordado" : "sem uso, o Wi-Fi descansa em 2 minutos"));
            lanWas = on;
        } catch (Throwable e) { jlog("rede: " + e); }
    }

    @Override
    protected void onResume() {
        super.onResume();
        /* a superfície é recriada ao voltar ao app: pede a taxa da tela de novo */
        ui.postDelayed(() -> { if (prefs != null) applyFps(); }, 1500);
        Updater.asleep = false;
        /* voltou da tela do Android que libera a instalação de apps */
        if (updWaitPerm) {
            updWaitPerm = false;
            if (getPackageManager().canRequestPackageInstalls()) ui.postDelayed(() -> Updater.install(this, true), 500);
            else jlog("atualização: instalação de apps não liberada");
        }
    }
    @Override
    protected void onPause() { Updater.asleep = true; super.onPause(); }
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
    /* imagem final: bit 0 = cor "viva" (fora do menu), bit 1 = SGSR 1 */
    private void applyGrade() {
        boolean on = HudOverlay.sgsr = prefs.getBoolean("sgsr", false);
        try { nativeSetPresentMode((prefs.getInt("grade", 0) != 0 ? 1 : 0) | (on ? 2 : 0)); } catch (Throwable e) { }
    }
    /* desenho dos botões nas telas do jogo: PC (teclas), Xbox ou PlayStation.
       Automático: o do controle conectado; sem controle, PC. */
    private boolean controllerConnected() { return pad() != null; }
    /* AUTO: o desenho segue o controle conectado (Xbox ou PlayStation); sem
       controle fica o do PC, que é o original do jogo */
    private static String padKind() {
        android.view.InputDevice d = pad();
        return d == null ? "pc" : padKind(d.getVendorId(), d.getName());
    }
    /* 0.60: peças internas do celular (leitor de digital, toque) também se dizem
       "gamepad" ao Android, e o AUTO começava com os botões de Xbox. Controle de
       verdade tem os botões A e B e um direcional ou analógico; se for uma peça
       interna sem fabricante, só vale depois que apertarem um botão nela. */
    private static int padInUse = -1;
    private static android.view.InputDevice pad() {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            int s = d.getSources();
            if ((s & android.view.InputDevice.SOURCE_GAMEPAD) != android.view.InputDevice.SOURCE_GAMEPAD
                && (s & android.view.InputDevice.SOURCE_JOYSTICK) != android.view.InputDevice.SOURCE_JOYSTICK) continue;
            boolean[] k = d.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B, KeyEvent.KEYCODE_DPAD_LEFT);
            boolean stick = d.getMotionRange(MotionEvent.AXIS_X, android.view.InputDevice.SOURCE_JOYSTICK) != null
                || d.getMotionRange(MotionEvent.AXIS_HAT_X, android.view.InputDevice.SOURCE_JOYSTICK) != null;
            if (id == padInUse || isRealPad(k[0] && k[1], k[2] || stick, d.isExternal(), d.getVendorId())) return d;
        }
        return null;
    }
    static boolean isRealPad(boolean ab, boolean dir, boolean external, int vendor) { return ab && dir && (external || vendor != 0); }
    /* o que o Android diz de cada aparelho de entrada: serve para achar outro caso assim */
    private void logPads() {
        for (int id : android.view.InputDevice.getDeviceIds()) {
            android.view.InputDevice d = android.view.InputDevice.getDevice(id);
            if (d == null || d.isVirtual() || (d.getSources() & 0x1000400) == 0) continue;   /* bits de gamepad e joystick */
            boolean[] k = d.hasKeys(KeyEvent.KEYCODE_BUTTON_A, KeyEvent.KEYCODE_BUTTON_B);
            jlog("entrada: " + d.getName() + ", fabricante " + d.getVendorId() + ", externo " + d.isExternal() + ", A/B " + (k[0] && k[1]) + ", fontes 0x" + Integer.toHexString(d.getSources()));
        }
        jlog("estilo dos botões: " + prefs.getString("pad_style", "auto") + " -> " + padStyleEffective());
    }
    static String padKind(int vendor, String name) {
        String n = name == null ? "" : name.toLowerCase(java.util.Locale.ROOT);
        return vendor == 0x054c || n.contains("dualshock") || n.contains("dualsense") || n.contains("playstation") ? "ps" : "xbox";
    }
    private String autoStyle;
    private final PadWatch padWatch = new PadWatch();
    private class PadWatch implements android.hardware.input.InputManager.InputDeviceListener {
        @Override public void onInputDeviceAdded(int id) { check(); }
        @Override public void onInputDeviceRemoved(int id) { check(); }
        @Override public void onInputDeviceChanged(int id) { check(); }
        void check() {
            String k = padKind();
            if (k.equals(autoStyle)) return;
            autoStyle = k;
            jlog("controle conectado: " + k);
            if (prefs.getString("pad_style", "auto").equals("auto")) applyPadStyle();
        }
    }
    private String padStyleEffective() {
        String p = prefs.getString("pad_style", "auto");
        if (!p.equals("auto")) return p;
        if (autoStyle == null) autoStyle = padKind();
        return autoStyle;
    }
    private void openMenu() {
        if (side == null || menuOpen || photoOn || (touch != null && touch.isEditing())) return;
        menuOpen = true;
        if (touch != null) { touchBefore = touch.getVisibility() == View.VISIBLE; touch.setFrozen(true); touch.setVisibility(View.GONE); }
        try { nativeSetMenu(true); } catch (Throwable e) { }
        /* o painel de desempenho some enquanto o menu está aberto (por cima
           dele o menu aparecia cortado) */
        if (hud != null) hud.setVisibility(View.GONE);
        if (heat != null) heat.setVisibility(View.GONE);
        try {
            int[] r = new int[4];
            HudOverlay.nativePresentSize(r);
            side.setRes(r[0], r[1], r[2], r[3]);
        } catch (Throwable e) { }
        /* sem animação: aberto pelo controle (fora do modo de toque), a animação
           de entrada parava no primeiro quadro no HyperOS e o menu ficava
           escondido na borda (vídeos da 0.38 e 0.39). Agora aparece direto. */
        side.onOpen(racing());
        side.root.bringToFront();
        side.root.setVisibility(View.VISIBLE);
        side.root.requestLayout();
        side.root.invalidate();
        jlog("menu aberto");
    }

    private void closeMenu() {
        if (side == null || !menuOpen) return;
        menuOpen = false;
        jlog("menu fechado");
        side.root.setVisibility(View.GONE);
        if (dialog != null) dialog.close(false);
        hudBack();
        if (touch != null) { touch.setFrozen(false); touch.setVisibility(touchBefore && touchWanted() ? View.VISIBLE : View.GONE); }
        try { nativeSetMenu(false); } catch (Throwable e) { }
        View s = getWindow().getDecorView().findFocus();
        if (s != null) s.clearFocus();
        if (mSurface != null) mSurface.requestFocus();
    }

    /* sai e tira o app da lista de recentes: o pedido de remover a tarefa vai
       ao sistema antes de o processo morrer (antes o card branco ficava) */
    private boolean updating;
    private void quit() {
        jlog("saindo: removendo da lista de recentes");
        /* 0.43: atualização baixada em segundo plano instala ao sair do jogo */
        boolean upd = false;
        try { upd = Updater.ready(this) != null && Updater.install(this, false); } catch (Throwable e) { }
        updating = upd;
        try { finishAndRemoveTask(); } catch (Throwable e) { }
        ui.postDelayed(() -> android.os.Process.killProcess(android.os.Process.myPid()), upd ? 2500 : 400);
    }
    /* App fechado pela lista de recentes: o SDL encerraria o processo com as
       threads do jogo ainda rodando, e elas usavam travas já destruídas (sinal 6
       ao fechar). Encerra de uma vez, como o quit(). Com atualização a instalar,
       o quit() é quem encerra. */
    @Override
    protected void onDestroy() {
        if (!updating && !isChangingConfigurations()) {
            jlog("tela destruída: encerrando");
            android.os.Process.killProcess(android.os.Process.myPid());
        }
        super.onDestroy();
    }
    /* chamado pelo jogo (Quit do menu do jogo), de outra thread */
    public void quitFromNative() { runOnUiThread(this::quit); }

    /* registro do lado Java (logs/java.log): teclas do menu, teclado, saída */
    private static java.io.Writer jl;
    private static final java.util.ArrayList<String> jlCedo = new java.util.ArrayList<>();   /* antes de a pasta dos logs ser conhecida */
    static synchronized void jlog(String m) {
        try {
            String l = String.format(java.util.Locale.ROOT, "%9.2f %s%n", android.os.SystemClock.uptimeMillis() / 1000.0, m);
            if (jl == null) {
                if (HudOverlay.logDir == null) { if (jlCedo.size() < 100) jlCedo.add(l); return; }
                jl = new java.io.FileWriter(new java.io.File(HudOverlay.logDir, "java.log"), false);
                for (String x : jlCedo) jl.write(x);
                jlCedo.clear();
            }
            jl.write(l);
            jl.flush();
        } catch (Throwable e) { }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int k = e.getKeyCode();
        boolean down = e.getAction() == KeyEvent.ACTION_DOWN;
        padUsed(e);
        if (down && e.getDeviceId() != padInUse && KeyEvent.isGamepadButton(k) && fromPad(e)) { padInUse = e.getDeviceId(); padWatch.check(); }
        if (!down && (menuOpen || photoOn || dialog != null || touch != null && touch.isEditing())) padUp(e);
        if (touch != null && touch.isEditing() && (k == KeyEvent.KEYCODE_BACK || k == KeyEvent.KEYCODE_BUTTON_SELECT)) return true;
        if (dialog != null) { dialog.key(k, down, e.getRepeatCount()); return true; }
        if (photoOn) {
            if (k == KeyEvent.KEYCODE_BACK || k == KeyEvent.KEYCODE_ESCAPE) { if (down && e.getRepeatCount() == 0) endPhoto("voltar"); return true; }
            if (k == KeyEvent.KEYCODE_BUTTON_SELECT) return true;
            /* sai ao soltar o B, para ele não valer também na corrida */
            if (k == KeyEvent.KEYCODE_BUTTON_B) { if (down) { photoB = true; return true; } boolean r = super.dispatchKeyEvent(e); if (photoB) endPhoto("B"); return r; }
            return super.dispatchKeyEvent(e);   /* o que for solto aqui tem de chegar ao controle do jogo */
        }
        if (k == KeyEvent.KEYCODE_BUTTON_SELECT || k == KeyEvent.KEYCODE_BACK) {
            android.view.InputDevice d = e.getDevice();
            boolean pad = k == KeyEvent.KEYCODE_BUTTON_SELECT;
            jlog("tecla " + KeyEvent.keyCodeToString(k) + (down ? " desce" : " sobe") + " rep " + e.getRepeatCount()
                + " scan " + e.getScanCode() + " de " + (d != null ? d.getName() : "?") + " (" + e.getDeviceId() + ")"
                + " t " + e.getEventTime() + " aperto " + e.getDownTime());
            if (down && e.getRepeatCount() == 0) {
                /* 0.38: o GameSir G8 mandou um segundo "Select desce" ao soltar o
                   botão (~0,5 s depois), e o menu abria e fechava. No controle o
                   Select agora só abre; fecha com B. O voltar do
                   Android continua abrindo e fechando. */
                if (!menuOpen) openMenu();
                else if (!pad) closeMenu();
            }
            return true;
        }
        if (menuOpen) {
            /* com o menu aberto, o controle navega nele: direcional move, A confirma, B fecha */
            return side.key(k, down, e.getRepeatCount());
        }
        return super.dispatchKeyEvent(e);
    }

    /* botão do controle solto com o menu, um diálogo ou o modo foto na frente: a SDL precisa
       saber, senão o botão que já estava apertado antes de abrir fica preso no jogo (na 0.61,
       as manobras paravam até o controle ser religado). Vai direto, sem depender do foco. */
    private static void padUp(KeyEvent e) {
        if (!KeyEvent.isGamepadButton(e.getKeyCode()) && (e.getSource() & android.view.InputDevice.SOURCE_DPAD) != android.view.InputDevice.SOURCE_DPAD) return;
        try { org.libsdl.app.SDLControllerManager.onNativePadUp(e.getDeviceId(), e.getKeyCode()); } catch (Throwable t) { }
    }

    /* direcional "hat" e analógico também navegam no menu */
    private int navDx, navDy;
    private void nav() { if (dialog != null) dialog.step(navDx); else side.step(navDx, navDy); }
    private final Runnable navRepeat = new Runnable() {
        @Override public void run() {
            if (!menuOpen && dialog == null || navDx == 0 && navDy == 0) { navDx = navDy = 0; return; }
            /* segurar só repete para cima e para baixo: ◀ ▶ abre e fecha seções */
            if (navDy != 0) nav();
            ui.postDelayed(this, 130);
        }
    };
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent e) {
        if (Math.abs(e.getAxisValue(MotionEvent.AXIS_X)) > 0.3f || Math.abs(e.getAxisValue(MotionEvent.AXIS_Y)) > 0.3f
            || Math.abs(e.getAxisValue(MotionEvent.AXIS_HAT_X)) > 0.5f || Math.abs(e.getAxisValue(MotionEvent.AXIS_HAT_Y)) > 0.5f
            || e.getAxisValue(MotionEvent.AXIS_RTRIGGER) > 0.3f || e.getAxisValue(MotionEvent.AXIS_LTRIGGER) > 0.3f) padUsed(e);
        if (!menuOpen && dialog == null) return super.dispatchGenericMotionEvent(e);
        /* a SDL acompanha os eixos mesmo assim: um gatilho solto no menu não pode ficar apertado no jogo */
        if (e.isFromSource(android.view.InputDevice.SOURCE_JOYSTICK))
            try { org.libsdl.app.SDLControllerManager.handleJoystickMotionEvent(e); } catch (Throwable t) { }
        float x = e.getAxisValue(MotionEvent.AXIS_HAT_X), y = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (Math.abs(x) < 0.5f && Math.abs(y) < 0.5f) { x = e.getAxisValue(MotionEvent.AXIS_X); y = e.getAxisValue(MotionEvent.AXIS_Y); }
        /* o eixo mais forte vale; segurar repete, com uma espera maior no começo */
        int dx = 0, dy = 0;
        if (Math.abs(x) > Math.abs(y)) { if (Math.abs(x) > 0.6f) dx = x > 0 ? 1 : -1; } else if (Math.abs(y) > 0.6f) dy = y > 0 ? 1 : -1;
        if (dx != navDx || dy != navDy) { navDx = dx; navDy = dy; ui.removeCallbacks(navRepeat); if (dx != 0 || dy != 0) { nav(); ui.postDelayed(navRepeat, 400); } }
        return true;
    }

    @Override
    public void onBackPressed() {
        if (touch != null && touch.isEditing()) return;
        if (dialog != null) { dialog.close(false); return; }
        if (photoOn) { endPhoto("voltar"); return; }
        if (menuOpen) closeMenu(); else openMenu();
    }
}
