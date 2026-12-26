package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/* Leva save, logs e efeitos para a pasta que a pessoa escolheu depois.
   Escolher a pasta só anota de onde os arquivos vêm ("mov_<chave>"); a mudança
   acontece antes do jogo abrir, num processo em que ele ainda não rodou, porque
   com o jogo aberto esses arquivos estão em uso.
   Tudo é copiado e comparado com o original, e só então o original é apagado.
   Se algo falhar, nada é apagado; se o app fechar no meio, recomeça na próxima
   abertura. */
final class Mover {
    static final String FX = "pasta_efeitos";
    private static final String[] KEYS = { LauncherActivity.KEY_SAVE, LauncherActivity.KEY_LOGS, FX };

    private static File current(Context c, String key) {
        if (key.equals(LauncherActivity.KEY_SAVE)) return LauncherActivity.saveDir(c);
        if (key.equals(LauncherActivity.KEY_LOGS)) return LauncherActivity.logsDir(c);
        File f = Drivers.fxDir(c);
        return f != null ? f : c.getExternalFilesDir(null);
    }
    /* onde os arquivos estão de verdade agora: uma troca anotada e ainda não feita vale mais */
    static File source(Context c, SharedPreferences p, String key) {
        String s = p.getString("mov_" + key, null);
        return s != null ? new File(s) : current(c, key);
    }
    /* a pasta nova passa a valer; move: os arquivos vão junto */
    static void choose(Context c, SharedPreferences p, String key, File dst, boolean move) {
        File src = source(c, p, key);
        SharedPreferences.Editor e = p.edit().putString(key, dst.getAbsolutePath());
        if (move && !same(src, dst)) e.putString("mov_" + key, src.getAbsolutePath()); else e.remove("mov_" + key);
        e.commit();
    }
    /* desvinculou a pasta de efeitos: se escolher outra em seguida, eles saem da antiga */
    static void unlinkFx(Context c, SharedPreferences p) {
        p.edit().putString("mov_" + FX, source(c, p, FX).getAbsolutePath()).remove(FX).commit();
    }
    static boolean pending(SharedPreferences p) {
        for (String k : KEYS) if (p.contains("mov_" + k)) return true;
        return false;
    }
    static boolean same(File a, File b) { return path(a).equals(path(b)); }
    /* uma pasta dentro da outra: mover daria uma cópia sem fim */
    static boolean nested(File a, File b) { return (path(a) + "/").startsWith(path(b) + "/") || (path(b) + "/").startsWith(path(a) + "/"); }
    private static String path(File f) { try { return f.getCanonicalPath(); } catch (IOException e) { return f.getAbsolutePath(); } }

    /* há um save de verdade na pasta (o gfxcache é só cache) */
    static boolean hasSave(File d) {
        String[] n = d.list();
        if (n != null) for (String s : n) if (!s.equals("gfxcache")) return true;
        return false;
    }

    /* Faz as mudanças anotadas. Devolve o aviso para a pessoa, ou null. Fora da thread da tela. */
    static String run(Context c, SharedPreferences p) {
        StringBuilder bad = new StringBuilder();
        for (String k : KEYS) {
            String s = p.getString("mov_" + k, null);
            if (s == null) continue;
            File src = new File(s);
            /* desvinculada e deixada assim: os arquivos ficam onde estão */
            if (p.getString(k, null) != null) {
                File dst = current(c, k);
                String what = k.equals(FX) ? Lang.s("os efeitos", "the effects") : k.equals(LauncherActivity.KEY_LOGS) ? Lang.s("os logs", "the logs") : Lang.s("o save", "the save");
                try {
                    if (!same(src, dst) && !nested(src, dst)) {
                        if (k.equals(FX)) moveFx(src, dst);
                        else if (k.equals(LauncherActivity.KEY_LOGS)) moveLogs(src, dst);
                        else moveSave(src, dst);
                    }
                } catch (Exception e) {
                    if (bad.length() > 0) bad.append('\n');
                    bad.append(Lang.s("Não consegui mover ", "Could not move ")).append(what).append(Lang.s(". Nada foi apagado: os arquivos continuam em ", ". Nothing was deleted: the files are still in ")).append(src.getAbsolutePath()).append('.');
                    /* sem o save na pasta nova o progresso pareceria perdido: volta para a antiga */
                    if (k.equals(LauncherActivity.KEY_SAVE)) p.edit().putString(k, src.getAbsolutePath()).commit();
                }
            }
            p.edit().remove("mov_" + k).commit();
        }
        return bad.length() > 0 ? bad.toString() : null;
    }

    private static void moveSave(File src, File dst) throws IOException {
        List<File[]> l = new ArrayList<>();
        File[] fs = src.listFiles();
        if (fs != null) for (File f : fs) if (!f.getName().equals("gfxcache")) plan(f, new File(dst, f.getName()), l);
        move(l);
        Drivers.deleteTree(new File(src, "gfxcache"));   /* o jogo refaz */
        prune(src);
    }
    /* os logs soltos viram uma pasta com data em "Anteriores", como a cada abertura do jogo */
    private static void moveLogs(File src, File dst) throws IOException {
        MainActivity.keepOldLogs(src);
        File from = new File(src, "Anteriores"), to = new File(dst, "Anteriores");
        List<File[]> l = new ArrayList<>();
        File[] fs = from.listFiles(File::isDirectory);
        if (fs != null) for (File f : fs) plan(f, new File(to, f.getName()), l);
        move(l);
        prune(from);
        src.delete();   /* só sai se ficou vazia */
    }
    /* só os arquivos de efeitos: a pasta interna tem outras coisas do app */
    private static void moveFx(File src, File dst) throws IOException {
        List<File[]> l = new ArrayList<>();
        File[] fs = src.listFiles();
        if (fs != null) for (File f : fs) {
            if (!f.isFile() || !f.getName().endsWith(".dxvk-cache")) continue;
            File t = new File(dst, f.getName());
            if (t.exists() && !equal(f, t)) {
                /* a pasta já tem o seu: fica valendo o que tem mais efeitos, e o outro é guardado */
                if (Drivers.fxCountFile(t) >= Drivers.fxCountFile(f)) t = free(t);
                else if (!t.renameTo(free(t))) throw new IOException("renomear " + t);
            }
            l.add(new File[] { f, t });
        }
        move(l);
    }
    private static File free(File f) {
        File o = new File(f.getPath() + ".antigo");
        for (int k = 2; o.exists(); k++) o = new File(f.getPath() + ".antigo" + k);
        return o;
    }

    private static void plan(File f, File t, List<File[]> l) throws IOException {
        if (!f.isDirectory()) { l.add(new File[] { f, t }); return; }
        File[] fs = f.listFiles();
        if (fs == null) throw new IOException("ler " + f);
        for (File x : fs) plan(x, new File(t, x.getName()), l);
    }
    /* copia tudo, compara tudo e só depois apaga os originais */
    private static void move(List<File[]> l) throws IOException {
        List<File> made = new ArrayList<>();
        try {
            for (File[] m : l) {
                if (m[1].exists() && equal(m[0], m[1])) continue;   /* já copiado antes de o app fechar */
                File dir = m[1].getParentFile();
                if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("criar " + dir);
                /* com outro nome até terminar: um arquivo com o nome certo está sempre inteiro */
                File tmp = new File(m[1].getPath() + ".mov");
                made.add(tmp);
                try (InputStream in = new FileInputStream(m[0]); FileOutputStream out = new FileOutputStream(tmp)) {
                    byte[] b = new byte[65536]; int r;
                    while ((r = in.read(b)) > 0) out.write(b, 0, r);
                    out.getFD().sync();
                }
                tmp.setLastModified(m[0].lastModified());
                if (m[1].exists() && !m[1].renameTo(free(m[1]))) throw new IOException("renomear " + m[1]);
                if (!tmp.renameTo(m[1])) throw new IOException("renomear " + tmp);
                made.set(made.size() - 1, m[1]);
            }
            for (File[] m : l) if (!equal(m[0], m[1])) throw new IOException("cópia diferente: " + m[1]);
        } catch (IOException | RuntimeException e) {
            for (File f : made) f.delete();
            throw e;
        }
        for (File[] m : l) m[0].delete();
    }
    private static boolean equal(File a, File b) throws IOException {
        if (a.length() != b.length()) return false;
        try (InputStream x = new BufferedInputStream(new FileInputStream(a), 65536); InputStream y = new BufferedInputStream(new FileInputStream(b), 65536)) {
            for (int v; (v = x.read()) >= 0; ) if (v != y.read()) return false;
            return y.read() < 0;
        }
    }
    /* apaga só as pastas que ficaram vazias */
    private static void prune(File d) {
        File[] fs = d.listFiles(File::isDirectory);
        if (fs != null) for (File f : fs) prune(f);
        d.delete();
    }
}
