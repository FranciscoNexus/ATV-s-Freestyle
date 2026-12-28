package com.atvsfreestyle;

import android.content.Context;
import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

/* Confere se a pasta do jogo tem todos os arquivos, pela lista de nomes
   assets/arquivos.txt (tools/lista_jogo.py). Só olha os nomes: não lê conteúdo.
   Um arquivo que falta, mas tem um idêntico em outro lugar da pasta, não conta:
   o jogo abre o idêntico (runtime/gemeos.c). */
final class Arquivos {
    final List<String> essential = new ArrayList<>(), other = new ArrayList<>();
    int count() { return essential.size() + other.size(); }

    static Arquivos check(Context c, File game) throws IOException {
        try (BufferedReader r = new BufferedReader(new InputStreamReader(c.getAssets().open("arquivos.txt"), "UTF-8"))) { return check(r, game); }
    }
    static Arquivos check(BufferedReader list, File game) throws IOException {
        Arquivos a = new Arquivos();
        Map<String, Map<String, String>> dirs = new HashMap<>();
        Set<String> twins = new HashSet<>();
        List<String[]> lost = new ArrayList<>();   /* caminho, grupo de idênticos ou null, "!" ou null */
        for (String l; (l = list.readLine()) != null; ) {
            boolean must = l.startsWith("!");
            int bar = l.indexOf('|');
            String group = bar > 0 ? l.substring(must ? 1 : 0, bar) : null, path = l.substring(bar > 0 ? bar + 1 : must ? 1 : 0);
            if (path.isEmpty()) continue;
            int s = path.lastIndexOf('/');
            if (dir(game, s < 0 ? "" : path.substring(0, s), dirs).containsKey(low(path.substring(s + 1)))) { if (group != null) twins.add(group); }
            else lost.add(new String[] { path, group, must ? "!" : null });
        }
        for (String[] f : lost) if (f[1] == null || !twins.contains(f[1])) (f[2] != null ? a.essential : a.other).add(f[0]);
        return a;
    }
    /* o que há numa pasta do jogo: nome em minúsculas -> nome de verdade; vazio se ela não existe */
    private static Map<String, String> dir(File game, String rel, Map<String, Map<String, String>> dirs) {
        Map<String, String> m = dirs.get(low(rel));
        if (m != null) return m;
        m = new HashMap<>();
        File d = real(game, rel, dirs);
        String[] n = d != null ? d.list() : null;
        if (n != null) for (String x : n) m.put(low(x), x);
        dirs.put(low(rel), m);
        return m;
    }
    private static File real(File game, String rel, Map<String, Map<String, String>> dirs) {
        if (rel.isEmpty()) return game;
        int s = rel.lastIndexOf('/');
        String up = s < 0 ? "" : rel.substring(0, s), name = dir(game, up, dirs).get(low(rel.substring(s + 1)));
        File p = name != null ? real(game, up, dirs) : null;
        return p != null ? new File(p, name) : null;
    }
    private static String low(String s) { return s.toLowerCase(Locale.ROOT); }
}
