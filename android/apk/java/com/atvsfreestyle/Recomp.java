package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.security.MessageDigest;

/* Versão final: o código do jogo é traduzido de x86 para ARM64 no próprio
   aparelho (recomp/a64, dentro da libmain.so), na primeira abertura e quando
   o app ou o Pure.exe mudam. O resultado fica num cache na pasta do app. */
final class Recomp {
    static native int nativePrepare(String gameDir, String analysisDir, String cacheDir);
    static native int nativeProgress();

    /* SHA-256 do Pure.exe testado (versão em inglês/multilíngue de 2008, sem patch) */
    static final String KNOWN_SHA = "32a186879efa1bbe45704cf274e8fadfeef20f78ccc27b3b36bf587c38a2e45a";
    private static final String[] AN = { "pure", "fmodex", "fmod_event", "binkw32" };

    /* APK da versão final (com tradutor) traz a análise em assets/xl */
    static boolean available(Context c) {
        try (InputStream in = c.getAssets().open("xl/pure_an.txt")) { return true; } catch (Exception e) { return false; }
    }
    static File dir(Context c) { return new File(c.getFilesDir(), "xl"); }

    private static boolean loaded;
    static synchronized void load() {
        if (loaded) return;
        System.loadLibrary("SDL2"); System.loadLibrary("dxvk_d3d9"); System.loadLibrary("main");
        loaded = true;
    }

    static int versionCode(Context c) {
        try { return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionCode; } catch (Exception e) { return 0; }
    }
    /* marca do que já foi traduzido: versão do app + arquivos do jogo */
    /* qualquer atualização mostra a tela "Recompilando o jogo", mesmo com o mesmo número de versão */
    private static long updated(Context c) {
        try { return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).lastUpdateTime; }
        catch (Exception e) { return 0; }
    }
    static String stamp(Context c, String gameDir) {
        StringBuilder s = new StringBuilder().append(versionCode(c)).append('|').append(updated(c)).append('|').append(gameDir);
        for (String f : new String[] { "Pure.exe", "fmodex.dll", "fmod_event.dll", "binkw32.dll" }) {
            File x = find(new File(gameDir), f);
            s.append('|').append(x != null ? x.length() + ":" + x.lastModified() : "-");
        }
        return s.toString();
    }
    static boolean ready(Context c, SharedPreferences p, String gameDir) {
        return stamp(c, gameDir).equals(p.getString("xl_stamp", ""));
    }
    static File find(File dir, String name) {
        String[] n = dir.list();
        if (n != null) for (String s : n) if (s.equalsIgnoreCase(name)) return new File(dir, s);
        return null;
    }

    static void copyAssets(Context c) throws Exception {
        File d = dir(c); d.mkdirs();
        for (String a : AN) {
            try (InputStream in = c.getAssets().open("xl/" + a + "_an.txt"); OutputStream out = new FileOutputStream(new File(d, a + "_an.txt"))) {
                byte[] buf = new byte[65536]; int r;
                while ((r = in.read(buf)) > 0) out.write(buf, 0, r);
            }
        }
    }

    static String sha256(File f) {
        try (InputStream in = new FileInputStream(f)) {
            MessageDigest md = MessageDigest.getInstance("SHA-256");
            byte[] buf = new byte[1 << 16]; int r;
            while ((r = in.read(buf)) > 0) md.update(buf, 0, r);
            StringBuilder s = new StringBuilder();
            for (byte b : md.digest()) s.append(String.format("%02x", b & 0xff));
            return s.toString();
        } catch (Exception e) { return ""; }
    }

    /* mensagem para um código de erro do nativePrepare (dezena = arquivo, unidade = etapa) */
    static String error(int r) {
        String[] f = { "Pure.exe", "fmodex.dll", "fmod_event.dll", "binkw32.dll" };
        int m = r / 10 - 1, e = r % 10;
        String name = m >= 0 && m < 4 ? f[m] : "?";
        switch (e) {
        case 1: return Lang.s("Não consegui ler o ", "Could not read ") + name + Lang.s(" na pasta do jogo.", " in the game folder.");
        case 2: return Lang.s("Faltou um arquivo do app (análise do ", "An app file is missing (analysis of ") + name + Lang.s("). Reinstale o app.", "). Reinstall the app.");
        case 3: return Lang.s("Não consegui gravar o código traduzido do ", "Could not write the translated code of ") + name + Lang.s(" (memória cheia?).", " (storage full?).");
        default: return Lang.s("A tradução do ", "The translation of ") + name + Lang.s(" falhou (erro ", " failed (error ") + r + ").";
        }
    }
}
