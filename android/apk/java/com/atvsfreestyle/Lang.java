package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;

/* Idioma do aplicativo (1.1): português do Brasil ou inglês. Vale para as telas de
   instalação, o menu lateral, os avisos e os botões de toque. Os textos e a voz do
   jogo têm opções próprias (textos_pt, legenda_video, dublagem). Cada texto fica no
   lugar em que é usado, com as duas versões: Lang.s("português", "english"). */
final class Lang {
    static final String KEY = "idioma_app";
    static boolean en;

    static String s(String pt, String en) { return Lang.en ? en : pt; }

    /* já escolhido, ou já instalado antes da 1.1 (só havia português) */
    static boolean chosen(SharedPreferences p) { return p.contains(KEY) || p.getBoolean(LauncherActivity.KEY_SETUP, false); }

    static void load(Context c, SharedPreferences p) {
        String v = p.getString(KEY, null);
        if (v != null) { en = v.equals("en"); if (en) defaults(p, true); }
        else en = !p.getBoolean(LauncherActivity.KEY_SETUP, false) && !systemPt(c);
    }
    /* qualquer português do mundo abre em português; todos os outros idiomas, em inglês */
    static boolean systemPt(Context c) { return "pt".equals(c.getResources().getConfiguration().getLocales().get(0).getLanguage()); }

    /* As opções de Localização acompanham o idioma. Em inglês o jogo fica no original,
       com as legendas dos vídeos ligadas (há instruções do tutorial sem voz), e as três
       opções somem do menu. Em português elas aparecem: tradução e dublagem ligadas,
       legendas desligadas. */
    private static void defaults(SharedPreferences p, boolean english) {
        p.edit().putBoolean("textos_pt", !english).putBoolean("dublagem", !english).putBoolean("legenda_video", english).apply();
    }
    /* menu lateral: tocar no idioma que já está em uso não desfaz as escolhas da pessoa */
    static void set(SharedPreferences p, boolean english) {
        if (english != en) defaults(p, english);
        en = english;
        p.edit().putString(KEY, english ? "en" : "pt").apply();
    }
    /* primeira tela: voltar a ela e seguir no mesmo idioma também mantém as escolhas */
    static void choose(SharedPreferences p, boolean english) {
        if (!(english ? "en" : "pt").equals(p.getString(KEY, null))) defaults(p, english);
        en = english;
        p.edit().putString(KEY, english ? "en" : "pt").apply();
    }
}
