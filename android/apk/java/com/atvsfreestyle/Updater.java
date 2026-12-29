package com.atvsfreestyle;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInstaller;
import android.os.Build;
import android.widget.Toast;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/* Atualização pela Release mais nova do GitHub (0.43; refeita depois da 1.2).
   - Ao abrir: procura em segundo plano e insiste até conseguir uma resposta ou até o
     menu principal aparecer. Só a resposta do GitHub (poucos KB) trafega. Cada
     tentativa sem sucesso vai para o java.log com o motivo.
   - Versão nova: MainActivity pergunta na hora. O APK só é baixado depois do
     "Atualizar"; pronto, instala na hora ou, em corrida, ao sair do jogo.
   - Tela do logo: UpdateView mostra o estado (message).
   - Extras > Procurar atualização: procura, baixa e instala na hora.
   O Android mostra a confirmação de instalação, a não ser que o próprio app
   tenha instalado a versão atual (Android 12+). */
final class Updater {
    static String api = "https://api.github.com/repos/FranciscoNexus/ATV-s-Freestyle/releases/latest";
    /* o app de testes (PKG no build_apk.sh) fica ao lado do oficial e não segue as versões dele */
    static boolean official(Context c) { return c.getPackageName().equals("com.atvsfreestyle"); }

    interface Done { void result(int code, String version); }   /* 0 sem novidade, 1 baixada, -1 falhou */

    static int versionNum(String v) {
        /* "0.43", "v0.43", "0.43-teste" -> 43 (maior * 10000 + menor * 100 + revisão) */
        if (v == null) return -1;
        String s = v.replaceAll("^[^0-9]*", "");
        String[] p = s.split("[^0-9]+");
        int n = 0, k = 0;
        for (String x : p) { if (x.isEmpty()) continue; if (k == 3) break; n = n * 100 + Integer.parseInt(x); k++; }
        while (k++ < 3) n *= 100;
        return n;
    }

    static String installedVersion(Context c) {
        try { return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName; }
        catch (Exception e) { return "0"; }
    }

    static File apkFile(Context c) { return new File(c.getCacheDir(), "atualizacao.apk"); }

    /* versão baixada e pronta para instalar, ou null */
    static String ready(Context c) {
        if (!official(c)) return null;
        SharedPreferences p = c.getSharedPreferences(LauncherActivity.PREFS, Context.MODE_PRIVATE);
        String v = p.getString("upd_ver", null);
        if (v == null || !apkFile(c).isFile()) return null;
        if (versionNum(v) <= versionNum(installedVersion(c))) {   /* já instalada */
            apkFile(c).delete();
            p.edit().remove("upd_ver").apply();
            return null;
        }
        return v;
    }

    /* ---------- procura ao abrir ---------- */
    static final int SEARCHING = 0, FAILED = 1, LATEST = 2, FOUND = 3, DOWNLOADING = 4;
    static volatile int state = SEARCHING, percent;
    static volatile String found;               /* versão nova, sem o "v" */
    static volatile boolean asleep;             /* app em segundo plano: não tenta */
    private static volatile String foundUrl;
    private static volatile boolean stopped, downloading;
    private static Thread searcher;
    private static volatile HttpURLConnection open;

    private static final class Fail extends Exception {
        final int wait;                         /* segundos até a próxima tentativa; 0 = o padrão */
        Fail(String m, int wait) { super(m); this.wait = wait; }
    }
    private static final class Rel { String ver, url; }

    /* motivo em palavras para o log */
    static String why(Throwable e) {
        String d = " (" + e.getClass().getSimpleName() + (e.getMessage() != null ? ": " + e.getMessage() : "") + ")";
        if (e instanceof Fail) return e.getMessage();
        if (e instanceof java.net.UnknownHostException) return "não achou o endereço do GitHub: sem internet ou DNS com problema" + d;
        if (e instanceof java.net.SocketTimeoutException) return "o GitHub demorou demais para responder" + d;
        if (e instanceof javax.net.ssl.SSLException) return "conexão segura recusada: data do celular errada ou rede com login" + d;
        if (e instanceof java.net.SocketException) return "a conexão caiu ou foi recusada" + d;
        if (e instanceof org.json.JSONException) return "resposta do GitHub em formato inesperado" + d;
        return "erro" + d;
    }
    private static boolean online(Context c) {
        try {
            android.net.ConnectivityManager m = (android.net.ConnectivityManager) c.getSystemService(Context.CONNECTIVITY_SERVICE);
            return m == null || m.getActiveNetwork() != null;
        } catch (Throwable e) { return true; }
    }

    /* a Release mais nova; null = nenhuma publicada. Sem resposta que sirva: exceção */
    private static Rel latest(Context c) throws Exception {
        if (!online(c)) throw new Fail("o celular está sem rede", 3);
        HttpURLConnection h = (HttpURLConnection) new URL(api).openConnection();
        open = h;
        try {
            h.setConnectTimeout(8000); h.setReadTimeout(8000);
            h.setRequestProperty("Accept", "application/vnd.github+json");
            h.setRequestProperty("User-Agent", "ATVsFreestyle-app");
            int rc = h.getResponseCode();
            if (rc == 404) return null;
            if (rc == 403 || rc == 429) throw new Fail("o GitHub limitou as consultas desta rede por um tempo (HTTP " + rc + ")", 120);
            if (rc != 200) throw new Fail("o GitHub respondeu HTTP " + rc, 0);
            org.json.JSONObject j = new org.json.JSONObject(readAll(h.getInputStream()));
            Rel r = new Rel();
            r.ver = j.optString("tag_name", "").replaceAll("^[^0-9]*", "");
            org.json.JSONArray as = j.optJSONArray("assets");
            for (int i = 0; as != null && i < as.length(); i++) {
                org.json.JSONObject a = as.getJSONObject(i);
                if (a.optString("name", "").toLowerCase(java.util.Locale.ROOT).endsWith(".apk")) { r.url = a.optString("browser_download_url"); break; }
            }
            return r;
        } finally { open = null; h.disconnect(); }
    }
    private static boolean newer(Context c, Rel r) { return r != null && r.url != null && versionNum(r.ver) > versionNum(installedVersion(c)); }

    /* começa a procura; chamada de novo na mesma abertura, não faz nada */
    static synchronized void start(Context ctx) {
        if (searcher != null) return;
        final Context c = ctx.getApplicationContext();
        searcher = new Thread(() -> {
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_BACKGROUND);
            MainActivity.jlog("atualização: procurando (instalada: " + installedVersion(c) + ")");
            for (int n = 1; !stopped; n++) {
                int wait = Math.min(30, 3 + 3 * n);
                long t = android.os.SystemClock.uptimeMillis();
                try {
                    Rel r = latest(c);
                    if (stopped) break;
                    if (newer(c, r)) {
                        found = r.ver; foundUrl = r.url; state = FOUND;
                        MainActivity.jlog("atualização: versão " + r.ver + " disponível (tentativa " + n + ")");
                    } else {
                        state = LATEST;
                        MainActivity.jlog("atualização: nada mais novo (tentativa " + n + "): " + (r == null ? "nenhuma versão publicada" : r.url == null ? "a versão " + r.ver + " está publicada sem APK" : "a mais nova publicada é a " + r.ver));
                    }
                    return;
                } catch (Throwable e) {
                    if (stopped) break;
                    state = FAILED;
                    if (e instanceof Fail && ((Fail) e).wait > 0) wait = ((Fail) e).wait;
                    MainActivity.jlog(String.format(java.util.Locale.ROOT, "atualização: tentativa %d falhou em %.1f s: %s; tenta de novo em %d s",
                        n, (android.os.SystemClock.uptimeMillis() - t) / 1000.0, why(e), wait));
                }
                try { do Thread.sleep(wait * 1000L); while (asleep && !stopped); } catch (InterruptedException e) { }
            }
            if (state == SEARCHING) state = FAILED;
            MainActivity.jlog("atualização: procura encerrada sem resposta, o menu principal já apareceu");
        }, "atualizacao");
        searcher.start();
    }
    /* menu principal na tela (ou corrida): a procura para */
    static void stop() {
        if (stopped) return;
        stopped = true;
        Thread t = searcher;
        if (t != null && t.isAlive()) {
            final HttpURLConnection h = open;
            if (h != null) new Thread(() -> { try { h.disconnect(); } catch (Throwable e) { } }).start();
            t.interrupt();
        }
    }
    static boolean stopped() { return stopped; }

    /* a linha da tela do logo */
    static String message(Context c) {
        String v = installedVersion(c);
        switch (state) {
            case LATEST: return Lang.s("Você está na versão mais recente: ", "You have the latest version: ") + v;
            case FOUND: return Lang.s("Nova versão " + found + " disponível. Você está na " + v, "New version " + found + " available. You are on " + v);
            case DOWNLOADING: return Lang.s("Baixando a versão ", "Downloading version ") + found + ": " + percent + "%";
            case FAILED: return Lang.s("Versão " + v + ". Não foi possível procurar atualização", "Version " + v + ". Could not check for updates");
        }
        return Lang.s("Versão " + v + ". Procurando atualização", "Version " + v + ". Checking for updates");
    }

    private static void fetch(Context c, String ver, String url) throws Exception {
        File tmp = new File(c.getCacheDir(), "atualizacao.part");
        try {
            download(url, tmp);
            File f = apkFile(c);
            f.delete();
            if (!tmp.renameTo(f)) throw new Fail("não deu para guardar o APK baixado", 0);
        } finally { tmp.delete(); }
        c.getSharedPreferences(LauncherActivity.PREFS, Context.MODE_PRIVATE).edit().putString("upd_ver", ver).apply();
    }
    private static void post(Done done, int code, String ver) {
        if (done != null) new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> done.result(code, ver));
    }
    /* o jogador escolheu "Atualizar" */
    static void accept(Context ctx, final Done done) {
        if (downloading || found == null) return;
        final Context c = ctx.getApplicationContext();
        final String ver = found, url = foundUrl;
        downloading = true; percent = 0;
        if (ver.equals(clean(ready(c)))) { downloading = false; post(done, 1, ver); return; }
        state = DOWNLOADING;
        new Thread(() -> {
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_BACKGROUND);
            int code = -1;
            try { MainActivity.jlog("atualização: baixando a versão " + ver); fetch(c, ver, url); code = 1; MainActivity.jlog("atualização: versão " + ver + " baixada"); }
            catch (Throwable e) { MainActivity.jlog("atualização: download da versão " + ver + " falhou: " + why(e)); }
            state = FOUND; downloading = false;
            post(done, code, ver);
        }, "atualizacao-apk").start();
    }
    private static String clean(String v) { return v == null ? "" : v.replaceAll("^[^0-9]*", ""); }

    /* Extras > Procurar atualização: uma tentativa, com o resultado na tela */
    static void check(final Context c, final Done done) {
        if (downloading) return;
        new Thread(() -> {
            int code = -1; String ver = null;
            try {
                Rel r = latest(c);
                if (r != null) ver = r.ver;
                if (!newer(c, r)) code = 0;
                else {
                    if (!ver.equals(clean(ready(c)))) fetch(c, ver, r.url);
                    code = 1;
                }
                MainActivity.jlog("atualização (Extras): " + (code == 1 ? "versão " + ver + " baixada" : "nada mais novo"));
            } catch (Throwable e) { MainActivity.jlog("atualização (Extras): falhou: " + why(e)); }
            post(done, code, ver);
        }, "atualizacao").start();
    }

    private static String readAll(InputStream in) throws Exception {
        java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
        byte[] buf = new byte[16384]; int n;
        while ((n = in.read(buf)) > 0) b.write(buf, 0, n);
        in.close();
        return b.toString("UTF-8");
    }

    private static void download(String url, File out) throws Exception {
        for (int hop = 0; hop < 5; hop++) {   /* o GitHub redireciona para outro servidor */
            HttpURLConnection h = (HttpURLConnection) new URL(url).openConnection();
            h.setInstanceFollowRedirects(false);
            h.setConnectTimeout(10000); h.setReadTimeout(20000);
            h.setRequestProperty("User-Agent", "ATVsFreestyle-app");
            int rc = h.getResponseCode();
            if (rc >= 300 && rc < 400) { url = h.getHeaderField("Location"); h.disconnect(); continue; }
            if (rc != 200) throw new Fail("o servidor do APK respondeu HTTP " + rc, 0);
            try (InputStream in = h.getInputStream(); OutputStream o = new FileOutputStream(out)) {
                byte[] buf = new byte[65536]; int n; long all = h.getContentLengthLong(), got = 0;
                while ((n = in.read(buf)) > 0) { o.write(buf, 0, n); got += n; if (all > 0) percent = (int) (got * 100 / all); }
                if (all > 0 && got != all) throw new Fail("o download parou no meio: " + got + " de " + all + " bytes", 0);
            }
            h.disconnect();
            return;
        }
        throw new Exception("redirecionamentos demais");
    }

    /* instala o APK baixado; false se não havia nada pronto */
    static boolean install(Context c, boolean ask) {
        if (ready(c) == null) return false;
        if (Build.VERSION.SDK_INT >= 26 && !c.getPackageManager().canRequestPackageInstalls()) {
            if (!ask) return false;   /* automático: sem permissão, não mostra nada */
            /* primeira vez: o Android precisa liberar "instalar apps desconhecidos" */
            Toast.makeText(c, Lang.s("Para atualizar, permita instalar apps do ATV's Freestyle e volte", "To update, allow ATV's Freestyle to install apps and come back"), Toast.LENGTH_LONG).show();
            Intent i = new Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                android.net.Uri.parse("package:" + c.getPackageName()));
            i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            try { c.startActivity(i); } catch (Exception e) { }
            return true;
        }
        try {
            PackageInstaller pi = c.getPackageManager().getPackageInstaller();
            PackageInstaller.SessionParams sp = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            sp.setAppPackageName(c.getPackageName());
            if (Build.VERSION.SDK_INT >= 31) sp.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
            int id = pi.createSession(sp);
            try (PackageInstaller.Session s = pi.openSession(id)) {
                File f = apkFile(c);
                try (InputStream in = new FileInputStream(f); OutputStream o = s.openWrite("atv.apk", 0, f.length())) {
                    byte[] buf = new byte[65536]; int n;
                    while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
                    s.fsync(o);
                }
                Intent cb = new Intent(c, Result.class);
                int fl = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
                s.commit(PendingIntent.getBroadcast(c, id, cb, fl).getIntentSender());
            }
            MainActivity.jlog("atualização: instalação pedida");
            return true;
        } catch (Throwable e) {
            MainActivity.jlog("atualização: falha ao instalar: " + e);
            return false;
        }
    }

    /* resposta do instalador: se o Android pedir confirmação, abre a tela dele */
    public static final class Result extends BroadcastReceiver {
        @Override public void onReceive(Context c, Intent i) {
            int st = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
            if (st == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                Intent confirm = i.getParcelableExtra(Intent.EXTRA_INTENT);
                if (confirm != null) { confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK); try { c.startActivity(confirm); } catch (Exception e) { } }
            } else if (st != PackageInstaller.STATUS_SUCCESS) {
                MainActivity.jlog("atualização: instalador respondeu " + st + " " + i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
            }
        }
    }
}
