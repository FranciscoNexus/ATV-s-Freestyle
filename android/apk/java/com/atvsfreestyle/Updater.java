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

/* Atualização pela Release mais nova do GitHub (0.43).
   - Ao abrir: 1 tentativa em segundo plano, sem nada na tela. Se houver
     versão nova, baixa o APK e guarda; a instalação fica para quando o
     jogador sair do jogo (ou para a próxima abertura, antes do jogo), para
     nunca fechar o jogo no meio de uma corrida.
   - Extras > Procurar atualização: procura, baixa e instala na hora, com
     avisos curtos na tela.
   O Android mostra a confirmação de instalação, a não ser que o próprio app
   tenha instalado a versão atual (Android 12+). */
final class Updater {
    static final String API = "https://api.github.com/repos/FranciscoNexus/ATV-s-Freestyle/releases/latest";
    private static boolean checkedThisRun;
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

    /* uma tentativa por abertura do app, em segundo plano */
    static void checkOnce(Context c) {
        if (checkedThisRun || !official(c)) return;
        checkedThisRun = true;
        check(c.getApplicationContext(), null);
    }

    static void check(final Context c, final Done done) {
        new Thread(() -> {
            int code = -1; String ver = null;
            try {
                HttpURLConnection h = (HttpURLConnection) new URL(API).openConnection();
                h.setConnectTimeout(8000); h.setReadTimeout(8000);
                h.setRequestProperty("Accept", "application/vnd.github+json");
                h.setRequestProperty("User-Agent", "ATVsFreestyle-app");
                if (h.getResponseCode() == 200) {
                    String body = readAll(h.getInputStream());
                    org.json.JSONObject j = new org.json.JSONObject(body);
                    ver = j.optString("tag_name", "");
                    String url = null;
                    org.json.JSONArray as = j.optJSONArray("assets");
                    for (int i = 0; as != null && i < as.length(); i++) {
                        org.json.JSONObject a = as.getJSONObject(i);
                        if (a.optString("name", "").toLowerCase(java.util.Locale.ROOT).endsWith(".apk")) { url = a.optString("browser_download_url"); break; }
                    }
                    if (url == null || versionNum(ver) <= versionNum(installedVersion(c))) code = 0;
                    else if (ver.equals(ready(c))) code = 1;
                    else {
                        File tmp = new File(c.getCacheDir(), "atualizacao.part");
                        download(url, tmp);
                        File f = apkFile(c);
                        f.delete();
                        if (tmp.renameTo(f)) {
                            c.getSharedPreferences(LauncherActivity.PREFS, Context.MODE_PRIVATE).edit().putString("upd_ver", ver).apply();
                            code = 1;
                        }
                    }
                } else if (h.getResponseCode() == 404) code = 0;   /* ainda sem Release */
                h.disconnect();
            } catch (Throwable e) { code = -1; }
            MainActivity.jlog("atualização: resultado " + code + (ver != null ? " (" + ver + ")" : ""));
            if (done != null) { final int fc = code; final String fv = ver; new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> done.result(fc, fv)); }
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
            if (rc != 200) throw new Exception("http " + rc);
            try (InputStream in = h.getInputStream(); OutputStream o = new FileOutputStream(out)) {
                byte[] buf = new byte[65536]; int n;
                while ((n = in.read(buf)) > 0) o.write(buf, 0, n);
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
