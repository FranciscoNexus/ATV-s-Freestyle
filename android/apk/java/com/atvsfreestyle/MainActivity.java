package com.atvsfreestyle;

import android.os.Bundle;
import android.os.Environment;
import java.io.File;

import org.libsdl.app.SDLActivity;

/* Atividade do jogo: o SDL cria a superfície, lê toque e controles e chama
   SDL_main (o main do runtime) na libmain.so. A pasta do jogo vem da
   LauncherActivity (ATV_GAME_DIR); os logs vão para ATVsFreestyle/logs,
   onde o usuário consegue abrir pelo gerenciador de arquivos. */
public class MainActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        String dir = getSharedPreferences(LauncherActivity.PREFS, MODE_PRIVATE).getString(LauncherActivity.KEY_DIR, "");
        File logs = new File(Environment.getExternalStorageDirectory(), "ATVsFreestyle/logs");
        logs.mkdirs();
        File ext = getExternalFilesDir(null);
        if (ext != null) new File(ext, "userdata").mkdirs();
        try {
            android.system.Os.setenv("ATV_GAME_DIR", dir, true);
            if (logs.isDirectory() && logs.canWrite()) android.system.Os.setenv("ATV_LOG_DIR", logs.getAbsolutePath(), true);
        } catch (Exception e) { }
        super.onCreate(savedInstanceState);
        /* painel de desempenho no topo (CPU, GPU, RAM, W, °C, FPS, tempo de quadro) */
        try {
            addContentView(new HudOverlay(this), new android.widget.FrameLayout.LayoutParams(
                android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT,
                android.view.Gravity.TOP));
        } catch (Exception e) { }
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "dxvk_d3d9", "main" };
    }
}
