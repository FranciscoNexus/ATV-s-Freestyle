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
        if (v != null) en = v.equals("en");
        else en = !p.getBoolean(LauncherActivity.KEY_SETUP, false) && !systemPt(c);
    }
    /* qualquer português do mundo abre em português; todos os outros idiomas, em inglês */
    static boolean systemPt(Context c) { return "pt".equals(c.getResources().getConfiguration().getLocales().get(0).getLanguage()); }

    /* As legendas dos vídeos acompanham o idioma: em inglês ficam sempre ligadas (há
       instruções do tutorial sem voz) e a opção some do menu; ao passar para o português
       a opção volta a aparecer, desligada. */
    static void set(SharedPreferences p, boolean english) {
        SharedPreferences.Editor e = p.edit().putString(KEY, english ? "en" : "pt");
        if (english) e.putBoolean("legenda_video", true);
        else if (en) e.putBoolean("legenda_video", false);
        e.apply();
        en = english;
    }
    /* escolha da primeira tela: em inglês o jogo começa no idioma original, sem dublagem */
    static void choose(SharedPreferences p, boolean english) {
        if (!(english ? "en" : "pt").equals(p.getString(KEY, null)))
            p.edit().putBoolean("textos_pt", !english).putBoolean("dublagem", !english).putBoolean("legenda_video", english).apply();
        set(p, english);
    }
}
