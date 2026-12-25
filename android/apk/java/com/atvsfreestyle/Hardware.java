package com.atvsfreestyle;

import android.app.ActivityManager;
import android.content.Context;
import android.content.SharedPreferences;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES20;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/* Nível do aparelho para os gráficos iniciais de um perfil novo do jogo:
   0 = fraco (qualidade baixa, 540p), 1 = intermediário (alta + sombras, 720p),
   2 = forte (alta + sombras, 1080p). Calculado uma vez pela GPU e pela RAM. */
final class Hardware {
    private Hardware() { }

    static String gpuName() {
        EGLDisplay d = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
        if (d == EGL14.EGL_NO_DISPLAY) return "";
        int[] v = new int[2];
        if (!EGL14.eglInitialize(d, v, 0, v, 1)) return "";
        String r = "";
        try {
            int[] attr = { EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT, EGL14.EGL_SURFACE_TYPE,
                EGL14.EGL_PBUFFER_BIT, EGL14.EGL_NONE };
            EGLConfig[] cfg = new EGLConfig[1]; int[] n = new int[1];
            if (!EGL14.eglChooseConfig(d, attr, 0, cfg, 0, 1, n, 0) || n[0] < 1) return "";
            EGLContext ctx = EGL14.eglCreateContext(d, cfg[0], EGL14.EGL_NO_CONTEXT,
                new int[] { EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE }, 0);
            EGLSurface s = EGL14.eglCreatePbufferSurface(d, cfg[0],
                new int[] { EGL14.EGL_WIDTH, 1, EGL14.EGL_HEIGHT, 1, EGL14.EGL_NONE }, 0);
            if (EGL14.eglMakeCurrent(d, s, s, ctx)) {
                String g = GLES20.glGetString(GLES20.GL_RENDERER);
                if (g != null) r = g;
                EGL14.eglMakeCurrent(d, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
            }
            EGL14.eglDestroySurface(d, s);
            EGL14.eglDestroyContext(d, ctx);
        } catch (Throwable t) {
        } finally {
            EGL14.eglTerminate(d);
        }
        return r;
    }

    static long ramGb(Context c) {
        ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
        ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
        am.getMemoryInfo(mi);
        return (mi.totalMem + (512L << 20)) >> 30;
    }

    static int classify(String gpu, long ram) {
        String g = gpu.toLowerCase();
        int t;
        Matcher m = Pattern.compile("adreno[^0-9]*([0-9]{3})").matcher(g);
        if (m.find()) {
            int n = Integer.parseInt(m.group(1));
            if (n >= 740) t = 2;            /* 740, 750, 8xx */
            else if (n >= 700) t = 1;       /* 710..735 (ex.: Poco F6) */
            else if (n >= 650) t = 1;       /* 650, 660 */
            else t = 0;
        } else if (g.contains("immortalis")) t = 2;
        else if (g.contains("xclipse")) t = 1;
        else if (g.contains("mali-g7") || (g.contains("mali-g6") && ram >= 8)) t = 1;
        else t = ram >= 12 ? 1 : 0;
        if (ram > 0 && ram < 4) t = 0;
        if (t == 2 && ram > 0 && ram < 8) t = 1;
        return t;
    }

    /* limite de FPS de uma instalação nova. Aparelho fraco: 40 só se a tela chegar a 120 Hz
       (3 voltas da tela por quadro); em 60 ou 90 Hz os quadros de 40 ficariam desiguais, e 30 cabe certo. */
    static int fpsLimit(int tier, float maxHz) { return tier > 0 ? 60 : maxHz >= 119 ? 40 : 30; }
    static float maxHz(android.view.Display d) {
        float m = d.getRefreshRate();
        for (android.view.Display.Mode x : d.getSupportedModes()) m = Math.max(m, x.getRefreshRate());
        return m;
    }

    /* nível guardado (calcula na primeira vez) */
    static int tier(Context c, SharedPreferences p) {
        if (p.contains("tier")) return p.getInt("tier", 1);
        String gpu = gpuName();
        long ram = ramGb(c);
        int t = classify(gpu, ram);
        p.edit().putInt("tier", t).putString("gpu", gpu).putLong("ram_gb", ram).apply();
        return t;
    }
}
