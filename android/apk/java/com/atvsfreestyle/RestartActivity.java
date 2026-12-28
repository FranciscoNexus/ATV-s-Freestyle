package com.atvsfreestyle;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;

/* "Reabrir agora": roda num processo só dela (:reabrir), encerra o processo do
   jogo e abre o app de novo. O driver de vídeo só troca num processo novo. */
public class RestartActivity extends Activity {
    static void go(Activity a) {
        Drivers.left(a);
        a.startActivity(new Intent(a, RestartActivity.class).putExtra("pid", android.os.Process.myPid()).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }
    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        final int pid = getIntent().getIntExtra("pid", 0);
        Handler h = new Handler(Looper.getMainLooper());
        h.postDelayed(() -> { if (pid > 0) android.os.Process.killProcess(pid); }, 500);
        h.postDelayed(() -> {
            startActivity(new Intent(this, LauncherActivity.class).setAction(Intent.ACTION_MAIN)
                .addCategory(Intent.CATEGORY_LAUNCHER).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK));
            finishAndRemoveTask();
        }, 900);
        h.postDelayed(() -> android.os.Process.killProcess(android.os.Process.myPid()), 2500);
    }
}
