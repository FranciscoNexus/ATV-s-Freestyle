package com.atvsfreestyle;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.Settings;
import java.io.File;

/* Tela de entrada: pede a permissão de arquivos, deixa o usuário escolher a
   pasta do jogo (a que tem o Pure.exe) e então abre o jogo (MainActivity).
   A pasta escolhida fica salva; "Trocar pasta do jogo" (atalho do ícone) pede de novo. */
public class LauncherActivity extends Activity {
    static final String PREFS = "atv", KEY_DIR = "pasta_jogo";
    static final int REQ_PICK = 1;
    private boolean askedPermission, picking;

    static boolean hasExe(File dir) {
        if (dir == null || !dir.isDirectory()) return false;
        String[] names = dir.list();
        if (names == null) return false;
        for (String n : names) if (n.equalsIgnoreCase("Pure.exe")) return true;
        return false;
    }

    private boolean hasPermission() {
        return Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (picking) return;
        if (!hasPermission()) {
            if (askedPermission) { showPermissionDialog(); return; }
            askedPermission = true;
            showPermissionDialog();
            return;
        }
        SharedPreferences p = getSharedPreferences(PREFS, MODE_PRIVATE);
        String act = getIntent() != null ? getIntent().getAction() : null;
        boolean change = act != null && act.endsWith("TROCAR_PASTA");
        String dir = p.getString(KEY_DIR, null);
        if (!change && dir == null) {
            /* lugares padrão, se o usuário já copiou para lá */
            File[] guesses = { new File(Environment.getExternalStorageDirectory(), "ATVsFreestyle/Pure"),
                               new File(getExternalFilesDir(null), "Pure") };
            for (File g : guesses) if (hasExe(g)) { dir = g.getAbsolutePath(); p.edit().putString(KEY_DIR, dir).apply(); break; }
        }
        if (!change && dir != null && hasExe(new File(dir))) { startGame(); return; }
        showPickDialog(dir != null && !change);
    }

    private void showPermissionDialog() {
        new AlertDialog.Builder(this)
            .setTitle("ATV's Freestyle")
            .setMessage("Para ler os arquivos do seu jogo, permita o acesso a todos os arquivos na próxima tela e depois volte para o app.")
            .setCancelable(false)
            .setPositiveButton("Abrir permissão", (d, w) -> {
                try {
                    startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                             Uri.parse("package:" + getPackageName())));
                } catch (Exception e) {
                    try { startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)); } catch (Exception e2) { }
                }
            })
            .setNegativeButton("Sair", (d, w) -> finish())
            .show();
    }

    private void showPickDialog(boolean invalid) {
        new AlertDialog.Builder(this)
            .setTitle("Pasta do jogo")
            .setMessage((invalid ? "A pasta salva não tem mais o Pure.exe.\n\n" : "") +
                        "Escolha a pasta onde está o seu jogo (a que contém o Pure.exe e a pasta Data).")
            .setCancelable(false)
            .setPositiveButton("Escolher pasta", (d, w) -> {
                picking = true;
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                startActivityForResult(i, REQ_PICK);
            })
            .setNegativeButton("Sair", (d, w) -> finish())
            .show();
    }

    /* content://...tree/primary%3AATVsFreestyle%2FPure -> /storage/emulated/0/ATVsFreestyle/Pure */
    static String treeToPath(Uri uri) {
        try {
            String id = DocumentsContract.getTreeDocumentId(uri);
            int c = id.indexOf(':');
            String vol = c >= 0 ? id.substring(0, c) : id, rel = c >= 0 ? id.substring(c + 1) : "";
            String base = "primary".equalsIgnoreCase(vol) ? Environment.getExternalStorageDirectory().getAbsolutePath()
                                                          : "/storage/" + vol;
            return rel.isEmpty() ? base : base + "/" + rel;
        } catch (Exception e) { return null; }
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != REQ_PICK) return;
        picking = false;
        if (res != RESULT_OK || data == null || data.getData() == null) return; /* onResume mostra o diálogo de novo */
        String path = treeToPath(data.getData());
        File dir = path == null ? null : new File(path);
        if (dir != null && !hasExe(dir) && hasExe(new File(dir, "Pure"))) dir = new File(dir, "Pure");
        if (dir != null && hasExe(dir)) {
            getSharedPreferences(PREFS, MODE_PRIVATE).edit().putString(KEY_DIR, dir.getAbsolutePath()).apply();
            setIntent(new Intent(Intent.ACTION_MAIN));
        } else {
            android.widget.Toast.makeText(this, "Essa pasta não tem o Pure.exe. Escolha outra.", android.widget.Toast.LENGTH_LONG).show();
        }
    }

    private void startGame() {
        Intent i = new Intent(this, MainActivity.class);
        i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        startActivity(i);
        finish();
    }
}
