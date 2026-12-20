package com.atvsfreestyle;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Bundle;
import android.text.InputType;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.Toast;
import java.io.InputStream;

/* "Criar atalho" (tocar e segurar no ícone, ou no menu lateral do jogo):
   o usuário escolhe uma imagem e um nome, e o app pede ao launcher um atalho
   fixo na tela inicial que abre o jogo direto. */
public class ShortcutActivity extends Activity {
    private static final int REQ_IMG = 7;
    private Bitmap icon;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        new AlertDialog.Builder(this)
            .setTitle("Criar Atalho")
            .setMessage("Escolha a imagem do atalho na tela inicial.")
            .setPositiveButton("Escolher imagem", (d, w) -> {
                Intent i = new Intent(Intent.ACTION_GET_CONTENT);
                i.setType("image/*");
                i.addCategory(Intent.CATEGORY_OPENABLE);
                try { startActivityForResult(Intent.createChooser(i, "Imagem do atalho"), REQ_IMG); }
                catch (Exception e) { askName(); }
            })
            .setNeutralButton("Usar o capacete", (d, w) -> askName())
            .setNegativeButton("Cancelar", (d, w) -> finish())
            .setOnCancelListener(d -> finish())
            .show();
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != REQ_IMG) return;
        if (res == RESULT_OK && data != null && data.getData() != null) icon = loadSquare(data.getData(), 256);
        if (icon == null && res == RESULT_OK) Toast.makeText(this, "Não consegui abrir essa imagem; vou usar o capacete.", Toast.LENGTH_LONG).show();
        if (res != RESULT_OK) { finish(); return; }
        askName();
    }

    private Bitmap loadSquare(Uri uri, int size) {
        try (InputStream in = getContentResolver().openInputStream(uri)) {
            Bitmap src = BitmapFactory.decodeStream(in);
            if (src == null) return null;
            int s = Math.min(src.getWidth(), src.getHeight());
            Rect from = new Rect((src.getWidth() - s) / 2, (src.getHeight() - s) / 2, (src.getWidth() + s) / 2, (src.getHeight() + s) / 2);
            Bitmap out = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
            new Canvas(out).drawBitmap(src, from, new Rect(0, 0, size, size), null);
            return out;
        } catch (Exception e) { return null; }
    }

    private void askName() {
        EditText et = new EditText(this);
        et.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_WORDS);
        et.setText("ATV's Freestyle");
        et.setSelectAllOnFocus(true);
        LinearLayout box = new LinearLayout(this);
        int pad = (int) (20 * getResources().getDisplayMetrics().density);
        box.setPadding(pad, pad / 2, pad, 0);
        box.addView(et, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        new AlertDialog.Builder(this)
            .setTitle("Nome do atalho")
            .setView(box)
            .setPositiveButton("Criar", (d, w) -> pin(et.getText().toString().trim()))
            .setNegativeButton("Cancelar", (d, w) -> finish())
            .setOnCancelListener(d -> finish())
            .show();
    }

    private void pin(String name) {
        if (name.isEmpty()) name = "ATV's Freestyle";
        try {
            ShortcutManager sm = getSystemService(ShortcutManager.class);
            if (sm == null || !sm.isRequestPinShortcutSupported()) {
                Toast.makeText(this, "Este launcher não aceita atalhos criados por apps.", Toast.LENGTH_LONG).show();
                finish(); return;
            }
            Intent open = new Intent(Intent.ACTION_MAIN);
            open.setClassName(getPackageName(), LauncherActivity.class.getName());
            open.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            Icon ic = icon != null ? Icon.createWithBitmap(icon) : Icon.createWithResource(this, getApplicationInfo().icon);
            ShortcutInfo si = new ShortcutInfo.Builder(this, "atalho_" + System.currentTimeMillis())
                .setShortLabel(name).setLongLabel(name).setIcon(ic).setIntent(open).build();
            sm.requestPinShortcut(si, null);
        } catch (Exception e) {
            Toast.makeText(this, "Não consegui criar o atalho: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        finish();
    }
}
