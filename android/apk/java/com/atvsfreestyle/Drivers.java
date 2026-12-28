package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.json.JSONArray;
import org.json.JSONObject;

/* Drivers de vídeo importados pelo usuário (formato .zip dos emuladores e do
   Winlator: meta.json + o .so do driver Vulkan) e a pasta de efeitos.
   Os drivers ficam na pasta interna do app (o Android só carrega .so de lá),
   um por subpasta de files/drivers. Só um fica ligado; nenhum ligado = driver
   do sistema. O jogo carrega o driver com o libadrenotools (d3d9_dxvk.cpp). */
final class Drivers {
    static final class Info { String id, name, version, lib; }

    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences(LauncherActivity.PREFS, Context.MODE_PRIVATE); }
    static File root(Context c) { return new File(c.getFilesDir(), "drivers"); }

    static ArrayList<Info> list(Context c) {
        ArrayList<Info> out = new ArrayList<>();
        try {
            JSONArray a = new JSONArray(prefs(c).getString("drivers", "[]"));
            for (int i = 0; i < a.length(); i++) {
                JSONObject o = a.getJSONObject(i);
                Info d = new Info();
                d.id = o.getString("id"); d.name = o.optString("name"); d.version = o.optString("version"); d.lib = o.getString("lib");
                if (new File(new File(root(c), d.id), d.lib).isFile()) out.add(d);
            }
        } catch (Exception e) { }
        return out;
    }
    private static void save(Context c, ArrayList<Info> l) {
        JSONArray a = new JSONArray();
        try {
            for (Info d : l) {
                JSONObject o = new JSONObject();
                o.put("id", d.id); o.put("name", d.name); o.put("version", d.version); o.put("lib", d.lib);
                a.put(o);
            }
        } catch (Exception e) { }
        prefs(c).edit().putString("drivers", a.toString()).apply();
    }
    static String label(Info d) {
        String v = d.version == null ? "" : d.version.trim();
        return (d.name == null || d.name.isEmpty() ? d.lib : d.name) + (v.isEmpty() ? "" : " · " + v);
    }

    /* driver ligado, ou null (driver do sistema) */
    static Info active(Context c) {
        String id = prefs(c).getString("driver_ativo", "");
        if (id.isEmpty()) return null;
        for (Info d : list(c)) if (d.id.equals(id)) return d;
        return null;
    }
    static void setActive(Context c, String id) { prefs(c).edit().putString("driver_ativo", id == null ? "" : id).apply(); }

    static void remove(Context c, String id) {
        ArrayList<Info> l = list(c), keep = new ArrayList<>();
        for (Info d : l) if (!d.id.equals(id)) keep.add(d);
        save(c, keep);
        if (id.equals(prefs(c).getString("driver_ativo", ""))) setActive(c, null);
        deleteTree(new File(root(c), id));
    }

    /* importa um .zip; devolve o driver ou lança Exception com a mensagem para o usuário */
    static Info importZip(Context c, Uri uri) throws Exception {
        File tmp = new File(root(c), "tmp_" + System.currentTimeMillis());
        deleteTree(tmp); tmp.mkdirs();
        try (InputStream in = c.getContentResolver().openInputStream(uri); ZipInputStream z = new ZipInputStream(in)) {
            ZipEntry e; byte[] buf = new byte[1 << 16]; long total = 0;
            while ((e = z.getNextEntry()) != null) {
                if (e.isDirectory()) continue;
                String n = new File(e.getName()).getName();   /* sem subpastas: nada de "../" */
                if (n.isEmpty()) continue;
                try (OutputStream out = new FileOutputStream(new File(tmp, n))) {
                    int r; while ((r = z.read(buf)) > 0) { out.write(buf, 0, r); total += r; if (total > 400L << 20) throw new Exception(Lang.s("O arquivo é grande demais para um driver.", "The file is too large to be a driver.")); }
                }
            }
        } catch (Exception ex) { deleteTree(tmp); throw ex.getMessage() != null && (ex.getMessage().startsWith("O ") || ex.getMessage().startsWith("The ")) ? ex : new Exception(Lang.s("Esse arquivo não é um .zip válido.", "That file is not a valid .zip.")); }
        File meta = new File(tmp, "meta.json");
        Info d = new Info();
        try {
            JSONObject o = new JSONObject(readAll(meta));
            d.lib = o.getString("libraryName");
            d.name = o.optString("name", "");
            String dv = o.optString("driverVersion", ""), pv = o.optString("packageVersion", "");
            d.version = !dv.isEmpty() ? dv : pv;
        } catch (Exception ex) { deleteTree(tmp); throw new Exception(Lang.s("Esse .zip não é um driver de vídeo: falta o meta.json (o formato usado pelos emuladores e pelo Winlator).", "That .zip is not a video driver: meta.json is missing (the format used by emulators and Winlator).")); }
        if (d.lib == null || d.lib.contains("/") || !new File(tmp, d.lib).isFile()) { deleteTree(tmp); throw new Exception(Lang.s("O meta.json aponta para ", "meta.json points to ") + d.lib + Lang.s(", que não está dentro do .zip.", ", which is not inside the .zip.")); }
        String base = (d.name.isEmpty() ? d.lib : d.name).replaceAll("[^A-Za-z0-9._-]+", "_");
        d.id = base + "_" + System.currentTimeMillis();
        File dst = new File(root(c), d.id);
        if (!tmp.renameTo(dst)) { deleteTree(tmp); throw new Exception(Lang.s("Não consegui guardar o driver na pasta do app.", "Could not store the driver in the app folder.")); }
        ArrayList<Info> l = list(c); l.add(d); save(c, l);
        return d;
    }

    /* ---------- proteção contra driver ruim ----------
       Antes de abrir o jogo, grava driver_teste (id do importado ou "sistema") e
       apaga driver_ok; o jogo grava driver_ok depois de 300 quadros. Se na
       próxima abertura houver driver_teste sem driver_ok, o jogo fechou cedo. */
    static File okFile(Context c) { return new File(c.getFilesDir(), "driver_ok"); }
    static File tryFile(Context c) { return new File(c.getFilesDir(), "driver_teste"); }
    static String crashedId(Context c) {
        File t = tryFile(c);
        if (!t.isFile() || okFile(c).isFile()) return null;
        try { return readAll(t).trim(); } catch (Exception e) { return null; }
    }
    static void clearTry(Context c) {
        /* abriu com o driver do sistema: a versão do Vulkan que ele declara não importa mais */
        try { if (okFile(c).isFile() && readAll(tryFile(c)).trim().equals(SYSTEM)) prefs(c).edit().putBoolean("vulkan_ok", true).apply(); } catch (Exception e) { }
        tryFile(c).delete();
    }
    /* a pessoa saiu do jogo sem ele ter fechado sozinho. Com um driver importado continua
       valendo como tentativa: um driver ruim pode deixar a tela preta sem fechar o app. */
    static void left(Context c) { if (active(c) == null) clearTry(c); }

    /* Vulkan que o driver do sistema declara, 0 se não declarar (o jogo precisa do 1.3) */
    static final int VK_1_3 = 1 << 22 | 3 << 12;
    static int systemVulkan(Context c) {
        android.content.pm.FeatureInfo[] l = c.getPackageManager().getSystemAvailableFeatures();
        if (l != null) for (android.content.pm.FeatureInfo f : l)
            if (android.content.pm.PackageManager.FEATURE_VULKAN_HARDWARE_VERSION.equals(f.name)) return f.version;
        return 0;
    }
    static String vulkanText(int v) { return (v >>> 22) + "." + (v >>> 12 & 0x3FF); }
    static final String SYSTEM = "sistema";   /* no driver_teste, quando nenhum importado está ligado */
    static void markTry(Context c, Info d) {
        okFile(c).delete();
        try (OutputStream o = new FileOutputStream(tryFile(c))) { o.write((d != null ? d.id : SYSTEM).getBytes("UTF-8")); } catch (Exception e) { }
    }

    /* ---------- pasta de efeitos (arquivo de efeitos guardados da DXVK) ---------- */
    static File fxDir(Context c) {
        String s = prefs(c).getString("pasta_efeitos", null);
        return s != null ? new File(s) : null;
    }
    /* quantos efeitos há nos arquivos .dxvk-cache da pasta (cabeçalho "DXVK",
       versão, tamanho; depois entradas {cabeçalho de 4 bytes, sha1[20], dados}:
       versão 16 ou mais = tipo:1|máscara:5|tamanho:26; antes = máscara:8|tamanho:24) */
    static int fxCount(File dir) {
        File[] fs = dir != null ? dir.listFiles() : null;
        int n = 0;
        if (fs != null) for (File f : fs) if (f.getName().endsWith(".dxvk-cache")) n += fxCountFile(f);
        return n;
    }
    static int fxCountFile(File f) {
        int n = 0;
        try (InputStream in = new java.io.BufferedInputStream(new FileInputStream(f))) {
            byte[] h = new byte[12];
            if (!readFully(in, h) || h[0] != 'D' || h[1] != 'X' || h[2] != 'V' || h[3] != 'K') return 0;
            int ver = (h[4] & 0xFF) | (h[5] & 0xFF) << 8;
            byte[] eh = new byte[24];
            while (readFully(in, eh)) {
                int w = (eh[0] & 0xFF) | (eh[1] & 0xFF) << 8 | (eh[2] & 0xFF) << 16 | (eh[3] & 0xFF) << 24;
                long size = ver >= 16 ? (w >>> 6) & 0x3FFFFFFL : (w >>> 8) & 0xFFFFFFL;
                if (!skipFully(in, size)) break;
                n++;
            }
        } catch (Exception e) { }
        return n;
    }
    private static boolean skipFully(InputStream in, long n) throws java.io.IOException {
        while (n > 0) { long k = in.skip(n); if (k <= 0) { if (in.read() < 0) return false; k = 1; } n -= k; } return true;
    }
    private static boolean readFully(InputStream in, byte[] b) throws java.io.IOException {
        int o = 0; while (o < b.length) { int r = in.read(b, o, b.length - o); if (r <= 0) return false; o += r; } return true;
    }

    static String readAll(File f) throws Exception {
        try (InputStream in = new FileInputStream(f)) {
            java.io.ByteArrayOutputStream b = new java.io.ByteArrayOutputStream();
            byte[] buf = new byte[8192]; int r;
            while ((r = in.read(buf)) > 0) b.write(buf, 0, r);
            return b.toString("UTF-8");
        }
    }
    static void deleteTree(File f) {
        if (f == null || !f.exists()) return;
        File[] l = f.listFiles();
        if (l != null) for (File x : l) deleteTree(x);
        f.delete();
    }
}
