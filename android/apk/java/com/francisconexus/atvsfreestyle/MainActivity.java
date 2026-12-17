package com.francisconexus.atvsfreestyle;

import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import java.io.File;

import org.libsdl.app.SDLActivity;

/* Atividade do jogo: o SDL cria a superfície, lê toque e controles e chama
   SDL_main (o main do runtime) na libmain.so.
   A pasta do jogo pode ficar em Android/data/<pacote>/files/Pure ou em
   /sdcard/ATVsFreestyle/Pure; no segundo caso pedimos "acesso a todos os
   arquivos" na primeira abertura. */
public class MainActivity extends SDLActivity {
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        File ext = getExternalFilesDir(null);
        if (ext != null) new File(ext, "userdata").mkdirs();
        boolean inApp = ext != null && new File(ext, "Pure/Pure.exe").exists();
        if (!inApp && Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
            try {
                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                      Uri.parse("package:" + getPackageName()));
                startActivity(i);
            } catch (Exception e) {
                try { startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); }
                catch (Exception e2) { }
            }
        }
        super.onCreate(savedInstanceState);
    }

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "dxvk_d3d9", "main" };
    }
}
