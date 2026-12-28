package com.atvsfreestyle;

import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.StatFs;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintWriter;
import java.io.Writer;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeMap;

/* Relatórios gravados na pasta Logs a cada abertura do jogo:
     aparelho.log  aparelho, app, configurações e por que o app fechou nas últimas vezes
     arquivos.log  o que há na pasta do jogo, se o programa e as DLLs são os originais e o
                   SHA-256 de cada arquivo (para achar arquivo modificado ou incompleto)
     sistema.log   mensagens do Android e do driver de vídeo (só as deste app)
   Nada aqui muda a tela nem impede o jogo de abrir. */
final class Relatorio {
    private Relatorio() { }

    /* leitura dos arquivos grandes: espera o jogo abrir e vai devagar, para não tirar FPS */
    private static final long ESPERA_MS = 15000, BYTES_POR_S = 50L << 20;
    private static boolean started;
    private static Process logcat;

    static synchronized void start(Context c, SharedPreferences p, File logs, String gameDir) {
        if (started) return;
        started = true;
        final Context app = c.getApplicationContext();
        startLogcat(logs);
        Thread t = new Thread(() -> {
            try { android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_BACKGROUND); } catch (Throwable e) { }
            device(app, p, logs);
            try { files(new File(gameDir), new File(logs, "arquivos.log"), new File(app.getFilesDir(), "sha_do_jogo.txt"), compileText(app), p, ESPERA_MS, BYTES_POR_S); }
            catch (Throwable e) { MainActivity.jlog("relatório dos arquivos falhou: " + e); }
        }, "relatorio");
        t.setDaemon(true);
        t.start();
    }

    /* ---------- enviar logs: .zip em Download e a página de relato do GitHub ---------- */
    private static void toast(android.app.Activity a, String t) { android.widget.Toast.makeText(a, t, android.widget.Toast.LENGTH_LONG).show(); }
    static void openUrl(android.app.Activity a, String u) {
        try { a.startActivity(new android.content.Intent(android.content.Intent.ACTION_VIEW, android.net.Uri.parse(u)).addFlags(android.content.Intent.FLAG_ACTIVITY_NEW_TASK)); }
        catch (Exception e) { toast(a, Lang.s("Não achei um navegador para abrir a página", "Could not find a browser to open the page")); }
    }
    static void report(android.app.Activity a) {
        String zip = zipLogs(a);
        String body = Lang.s("**O que aconteceu:**\n\n\n**Como repetir:**\n\n\n---\n", "**What happened:**\n\n\n**How to reproduce it:**\n\n\n---\n")
            + Lang.s("Versão: ", "Version: ") + Updater.installedVersion(a) + Lang.s("\nAparelho: ", "\nDevice: ") + android.os.Build.MANUFACTURER + " " + android.os.Build.MODEL
            + "\nAndroid: " + android.os.Build.VERSION.RELEASE + "\n\n"
            + (zip != null ? Lang.s("Logs: anexe o arquivo **", "Logs: attach the file **") + zip + Lang.s("** (pasta Download do celular) arrastando ou tocando em \"Paste, drop, or click to add files\".", "** (in your phone's Download folder) by dragging it or tapping \"Paste, drop, or click to add files\".") : Lang.s("Logs: anexe os arquivos da pasta Logs do app.", "Logs: attach the files from the app Logs folder."));
        try {
            openUrl(a, MainActivity.REPO + "/issues/new?title=" + java.net.URLEncoder.encode(Lang.s("Problema: ", "Problem: "), "UTF-8")
                + "&body=" + java.net.URLEncoder.encode(body, "UTF-8"));
        } catch (Exception e) { openUrl(a, MainActivity.REPO + "/issues/new"); }
        if (zip != null) toast(a, Lang.s("Logs juntados em Download/", "Logs packed into Download/") + zip + Lang.s(" para anexar", ", ready to attach"));
    }
    /* junta a pasta Logs (atual e anteriores) num .zip em Download */
    private static String zipLogs(Context c) {
        try {
            File logs = LauncherActivity.logsDir(c);
            String name = "ATVsFreestyle-logs-" + new java.text.SimpleDateFormat("yyyy-MM-dd-HHmm", java.util.Locale.ROOT).format(new java.util.Date()) + ".zip";
            File out = new File(android.os.Environment.getExternalStoragePublicDirectory(android.os.Environment.DIRECTORY_DOWNLOADS), name);
            try (java.util.zip.ZipOutputStream z = new java.util.zip.ZipOutputStream(new java.io.FileOutputStream(out))) {
                addZip(z, logs, "");
            }
            return name;
        } catch (Throwable e) { MainActivity.jlog("logs: zip falhou " + e); return null; }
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

    /* ---------- sistema.log ---------- */
    private static void startLogcat(File logs) {
        try {
            /* sem permissão especial, o Android só entrega as mensagens do próprio app */
            logcat = new ProcessBuilder("logcat", "-b", "main,system,crash", "-v", "threadtime",
                "-f", new File(logs, "sistema.log").getAbsolutePath(), "-r", "2048", "-n", "1").redirectErrorStream(true).start();
            logcat.getOutputStream().close();
        } catch (Throwable e) { MainActivity.jlog("sistema.log não começou: " + e); }
    }

    /* ---------- aparelho.log ---------- */
    private interface Part { void run(PrintWriter w) throws Exception; }
    private static void part(PrintWriter w, String title, Part p) {
        w.println(); w.println("== " + title);
        try { p.run(w); } catch (Throwable e) { w.println("(não consegui ler: " + e + ")"); }
        w.flush();
    }
    static void device(Context c, SharedPreferences prefs, File logs) {
        try (PrintWriter w = new PrintWriter(new FileWriter(new File(logs, "aparelho.log"), false))) {
            w.println("ATV's Freestyle - aparelho e configurações - " + date(System.currentTimeMillis()));
            part(w, "Aplicativo", x -> app(c, x));
            part(w, "Aparelho", Relatorio::phone);
            part(w, "Memória e espaço", x -> memory(c, prefs, x));
            part(w, "Tela, bateria e temperatura", x -> screen(c, x));
            part(w, "Configurações salvas no app", x -> {
                for (Map.Entry<String, ?> e : new TreeMap<String, Object>(prefs.getAll()).entrySet()) x.println(e.getKey() + " = " + e.getValue());
            });
            part(w, "Últimos fechamentos do app", x -> exits(c, logs, x));
        } catch (Throwable e) { MainActivity.jlog("aparelho.log falhou: " + e); }
    }
    private static void app(Context c, PrintWriter w) throws Exception {
        PackageManager pm = c.getPackageManager();
        PackageInfo i = pm.getPackageInfo(c.getPackageName(), PackageManager.GET_SIGNING_CERTIFICATES);
        w.println("versão: " + i.versionName + " (" + i.versionCode + ")");
        w.println("instalado: " + date(i.firstInstallTime) + ", atualizado: " + date(i.lastUpdateTime));
        w.println("APK: " + new File(c.getPackageCodePath()).length() + " bytes");
        if (i.signingInfo != null) for (android.content.pm.Signature s : i.signingInfo.getApkContentsSigners())
            w.println("assinatura: " + hex(MessageDigest.getInstance("SHA-256").digest(s.toByteArray())).substring(0, 16));
        Drivers.Info d = Drivers.active(c);
        w.println("driver de vídeo: " + (d != null ? "importado, " + Drivers.label(d) : "do sistema"));
        w.println("idioma do celular: " + Locale.getDefault());
    }
    private static void phone(PrintWriter w) {
        w.println("modelo: " + Build.MANUFACTURER + " " + Build.MODEL + " (" + Build.DEVICE + ")");
        if (Build.VERSION.SDK_INT >= 31) w.println("chip: " + Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL);
        w.println("placa: " + Build.HARDWARE + " / " + Build.BOARD);
        w.println("Android: " + Build.VERSION.RELEASE + " (API " + Build.VERSION.SDK_INT + "), correção de segurança " + Build.VERSION.SECURITY_PATCH);
        w.println("sistema: " + Build.DISPLAY);
        w.println("arquiteturas: " + java.util.Arrays.toString(Build.SUPPORTED_ABIS));
        StringBuilder f = new StringBuilder();
        int n = Runtime.getRuntime().availableProcessors();
        for (int k = 0; k < n; k++) f.append(k > 0 ? ", " : "").append(mhz(k));
        w.println("processador: " + n + " núcleos, máximo em MHz: " + f);
        w.println("kernel: " + System.getProperty("os.version"));
    }
    private static String mhz(int cpu) {
        try (BufferedReader r = new BufferedReader(new FileReader("/sys/devices/system/cpu/cpu" + cpu + "/cpufreq/cpuinfo_max_freq"))) {
            return Long.toString(Long.parseLong(r.readLine().trim()) / 1000);
        } catch (Throwable e) { return "?"; }
    }
    private static void memory(Context c, SharedPreferences prefs, PrintWriter w) {
        ActivityManager.MemoryInfo m = new ActivityManager.MemoryInfo();
        ((ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE)).getMemoryInfo(m);
        w.println("RAM: " + mb(m.totalMem) + " no total, " + mb(m.availMem) + " livre, pouca memória: " + (m.lowMemory ? "sim" : "não"));
        w.println("GPU: " + prefs.getString("gpu", "?"));
        for (File f : new File[] { c.getFilesDir(), c.getExternalFilesDir(null) }) if (f != null) {
            StatFs s = new StatFs(f.getAbsolutePath());
            w.println("espaço livre em " + f + ": " + mb(s.getAvailableBytes()) + " de " + mb(s.getTotalBytes()));
        }
    }
    private static void screen(Context c, PrintWriter w) {
        android.view.Display d = ((android.hardware.display.DisplayManager) c.getSystemService(Context.DISPLAY_SERVICE)).getDisplay(android.view.Display.DEFAULT_DISPLAY);
        for (android.view.Display.Mode m : d.getSupportedModes())
            w.println("modo da tela: " + m.getPhysicalWidth() + "x" + m.getPhysicalHeight() + " a " + Math.round(m.getRefreshRate()) + " Hz" + (m.getModeId() == d.getMode().getModeId() ? " (atual)" : ""));
        android.content.Intent b = c.registerReceiver(null, new android.content.IntentFilter(android.content.Intent.ACTION_BATTERY_CHANGED));
        if (b != null) w.println("bateria: " + b.getIntExtra("level", -1) + "%, " + b.getIntExtra("temperature", 0) / 10.0 + " °C, na tomada: " + (b.getIntExtra("plugged", 0) != 0 ? "sim" : "não"));
        android.os.PowerManager pm = (android.os.PowerManager) c.getSystemService(Context.POWER_SERVICE);
        w.println("economia de energia: " + (pm.isPowerSaveMode() ? "sim" : "não") + ", aquecimento (0 a 6): " + pm.getCurrentThermalStatus());
    }
    /* o Android guarda por que o app fechou: falha, falta de memória, travamento... */
    private static void exits(Context c, File logs, PrintWriter w) throws Exception {
        if (Build.VERSION.SDK_INT < 30) { w.println("(precisa do Android 11)"); return; }
        List<ApplicationExitInfo> l = ((ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE)).getHistoricalProcessExitReasons(null, 0, 8);
        if (l.isEmpty()) w.println("(nenhum registro)");
        boolean trace = false;
        for (ApplicationExitInfo e : l) {
            w.println(date(e.getTimestamp()) + "  " + reason(e.getReason()) + ", código " + e.getStatus() + ", memória " + mb(e.getRss() << 10)
                + (e.getDescription() != null ? ", " + e.getDescription() : ""));
            if (trace || e.getReason() != ApplicationExitInfo.REASON_CRASH_NATIVE && e.getReason() != ApplicationExitInfo.REASON_ANR) continue;
            try (InputStream in = e.getTraceInputStream()) {   /* só o mais recente */
                if (in == null) continue;
                String name = e.getReason() == ApplicationExitInfo.REASON_ANR ? "travamento.txt" : "falha-nativa.pb";
                try (OutputStream out = new FileOutputStream(new File(logs, name))) {
                    byte[] b = new byte[65536]; int n; long t = 0;
                    while (t < 4 << 20 && (n = in.read(b)) > 0) { out.write(b, 0, n); t += n; }
                }
                w.println("    detalhes em " + name);
                trace = true;
            }
        }
    }
    private static String reason(int r) {
        switch (r) {
        case ApplicationExitInfo.REASON_EXIT_SELF: return "o próprio app fechou";
        case ApplicationExitInfo.REASON_SIGNALED: return "encerrado por sinal";
        case ApplicationExitInfo.REASON_LOW_MEMORY: return "FALTA DE MEMÓRIA";
        case ApplicationExitInfo.REASON_CRASH: return "FALHA (Java)";
        case ApplicationExitInfo.REASON_CRASH_NATIVE: return "FALHA (código nativo)";
        case ApplicationExitInfo.REASON_ANR: return "TRAVOU (não respondeu)";
        case ApplicationExitInfo.REASON_INITIALIZATION_FAILURE: return "FALHA ao iniciar";
        case ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE: return "USO EXCESSIVO de recursos";
        case ApplicationExitInfo.REASON_USER_REQUESTED: return "fechado pelo usuário";
        case ApplicationExitInfo.REASON_USER_STOPPED: return "parado pelo usuário";
        default: return "motivo " + r;
        }
    }

    /* ---------- compilação do jogo (LauncherActivity.translate): entra no arquivos.log ---------- */
    private static File compileFile(Context c) { return new File(c.getFilesDir(), "compilacao.txt"); }
    static void compile(Context c, boolean first, String line) {
        try (Writer w = new FileWriter(compileFile(c), !first)) { w.write(date(System.currentTimeMillis()) + "  " + line + "\n"); }
        catch (Throwable e) { }
    }
    private static String compileText(Context c) {
        StringBuilder s = new StringBuilder();
        try (BufferedReader r = new BufferedReader(new FileReader(compileFile(c)))) { String l; while ((l = r.readLine()) != null) s.append(l).append('\n'); }
        catch (Throwable e) { s.append("(compilado antes deste registro existir)\n"); }
        return s.toString();
    }

    /* ---------- arquivos.log ---------- */
    static void files(File game, File out, File cacheFile, String compiled, SharedPreferences prefs, long wait, long rate) throws Exception {
        try (PrintWriter w = new PrintWriter(new FileWriter(out, false))) {
            w.println("ATV's Freestyle - arquivos do jogo - " + date(System.currentTimeMillis()));
            w.println("pasta do jogo: " + game);
            if (prefs != null) w.println("conferidos quando a pasta foi escolhida: "
                + (game.getAbsolutePath().equals(prefs.getString("jogo_conferido", null)) ? "sim, os quatro eram os originais" : "não, ou a pessoa tocou em \"Usar mesmo assim\""));
            w.println(); w.println("== Programa e DLLs (comparados agora com os originais)");
            int bad = 0;
            for (String[] k : LauncherActivity.KNOWN) {
                File f = Recomp.find(game, k[0]);
                if (f == null) { w.println("FALTA       " + k[0]); bad++; continue; }
                String h = LauncherActivity.sha256(f);
                boolean ok = k[1].equals(h);
                if (!ok) bad++;
                w.println((ok ? "ORIGINAL    " : h == null ? "NÃO LI      " : "MODIFICADO  ") + f.getName() + "  " + f.length() + " bytes  " + date(f.lastModified()) + (ok ? "" : "  sha256 " + h));
            }
            w.println(bad == 0 ? "resultado: os quatro são os originais" : "RESULTADO: " + bad + " de 4 NÃO são os originais");
            w.println(); w.println("== Última compilação do jogo"); w.print(compiled);

            List<File> all = new ArrayList<>();
            boolean full = list(game, all, 0);
            long total = 0; int empty = 0;
            for (File f : all) { total += f.length(); if (f.length() == 0) empty++; }
            w.println(); w.println("== Lista da pasta (" + all.size() + " arquivos, " + total + " bytes, " + empty + " vazios)" + (full ? "" : " LISTA CORTADA"));
            w.println("tamanho | data | caminho");
            for (File f : all) w.println(f.length() + " | " + date(f.lastModified()) + " | " + rel(game, f) + (f.length() == 0 ? "   <- VAZIO" : ""));
            w.flush();

            /* o SHA-256 de tudo demora: só o que mudou é lido de novo */
            w.println(); w.println("== SHA-256 de cada arquivo");
            Map<String, String> cache = readCache(cacheFile);
            List<File> todo = new ArrayList<>();
            for (File f : all) {
                String r = rel(game, f), low = r.toLowerCase(Locale.ROOT);
                if (low.startsWith("save/") || low.startsWith("logs/")) continue;
                String h = cache.get(key(f));
                if (h != null) w.println(h + "  " + r); else todo.add(f);
            }
            w.flush();
            if (!todo.isEmpty()) {
                w.println("(faltam " + todo.size() + "; são lidos aos poucos com o jogo aberto)"); w.flush();
                Thread.sleep(wait);
                /* os pequenos primeiro: se o jogo fechar cedo, falta o mínimo possível */
                todo.sort((a, b) -> Long.compare(a.length(), b.length()));
                try (Writer cw = new FileWriter(cacheFile, true)) {
                    for (File f : todo) {
                        String k = key(f), h = slowSha(f, rate);
                        w.println((h != null ? h : "NÃO LI: arquivo com erro de leitura") + "  " + rel(game, f)); w.flush();
                        if (h != null) { cw.write(h + " " + k + "\n"); cw.flush(); }
                    }
                }
            }
            w.println("(fim: todos os arquivos foram lidos)");
        }
    }
    private static boolean list(File d, List<File> out, int depth) {
        File[] fs = d.listFiles();
        if (fs == null) return true;
        java.util.Arrays.sort(fs, (a, b) -> a.getName().compareToIgnoreCase(b.getName()));
        for (File f : fs) {
            if (out.size() >= 20000) return false;
            if (!f.isDirectory()) out.add(f);
            else if (depth >= 12 || !list(f, out, depth + 1)) return false;
        }
        return true;
    }
    private static String rel(File base, File f) { return f.getPath().substring(base.getPath().length() + 1); }
    private static String key(File f) { return f.length() + ":" + f.lastModified() + ":" + f.getPath(); }
    private static Map<String, String> readCache(File f) {
        Map<String, String> m = new HashMap<>();
        try (BufferedReader r = new BufferedReader(new FileReader(f))) {
            String l;
            while ((l = r.readLine()) != null) if (l.length() > 65 && l.charAt(64) == ' ') m.put(l.substring(65), l.substring(0, 64));
        } catch (Throwable e) { }
        return m;
    }
    private static String slowSha(File f, long rate) {
        try (InputStream in = new FileInputStream(f)) {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] b = new byte[1 << 20]; int n; long t0 = System.nanoTime(), done = 0;
            while ((n = in.read(b)) > 0) {
                md.update(b, 0, n); done += n;
                long ahead = done * 1000 / rate - (System.nanoTime() - t0) / 1000000;
                if (ahead > 0) Thread.sleep(ahead);
            }
            return hex(md.digest());
        } catch (Exception e) { return null; }
    }
    private static String hex(byte[] d) {
        StringBuilder s = new StringBuilder();
        for (byte b : d) s.append(String.format("%02x", b & 0xff));
        return s.toString();
    }
    private static String mb(long b) { return (b >> 20) + " MB"; }
    private static String date(long t) { return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT).format(new Date(t)); }
}
