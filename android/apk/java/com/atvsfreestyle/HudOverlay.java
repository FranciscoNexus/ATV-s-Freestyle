package com.atvsfreestyle;

import android.app.ActivityManager;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.os.BatteryManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.View;
import java.io.BufferedReader;
import java.io.FileReader;

/* Painel fixo no topo da tela (estilo HUD de desempenho): CPU, GPU, RAM,
   potência em W, temperatura da bateria, FPS e o gráfico do tempo de cada
   quadro. Os tempos de quadro vêm do runtime nativo (nativeFrameStats).
   Atualiza a cada 500 ms; não recebe toques. */
public class HudOverlay extends View {
    /* preenche out com os últimos tempos de quadro em ms (mais antigo
       primeiro) e devolve quantos são */
    static native int nativeFrameStats(float[] out);
    static native int nativeGpuLoad();
    private boolean gpuNativeOk = true;

    private final Handler h = new Handler(Looper.getMainLooper());
    private final Paint bg = new Paint(), txt = new Paint(), lbl = new Paint(), line = new Paint(), grid = new Paint();
    private final float[] ft = new float[120];
    private int nft;
    private String cpu = "--", gpu = "--", ram = "--", pwr = "--", temp = "--", fps = "--", ctemp = "--";
    private java.util.List<String> cpuZones;
    private long lastCpuTicks = -1, lastWall;
    private final int ncpu = Runtime.getRuntime().availableProcessors();
    private boolean nativeOk = true;
    private final float dp;

    public HudOverlay(Context c) {
        super(c);
        dp = c.getResources().getDisplayMetrics().density;
        bg.setColor(Color.argb(140, 30, 30, 30));
        txt.setColor(Color.WHITE); txt.setAntiAlias(true); txt.setTextSize(12 * dp);
        txt.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        lbl.setColor(Color.rgb(120, 200, 255)); lbl.setAntiAlias(true); lbl.setTextSize(12 * dp);
        lbl.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.BOLD));
        line.setColor(Color.rgb(40, 210, 40)); line.setStrokeWidth(1.5f * dp); line.setStyle(Paint.Style.STROKE); line.setAntiAlias(true);
        grid.setColor(Color.argb(110, 255, 255, 255)); grid.setStrokeWidth(1 * dp);
        setClickable(false); setFocusable(false);
        h.post(tick);
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() { update(); invalidate(); h.postDelayed(this, 500); }
    };

    private void update() {
        Context c = getContext();
        /* CPU: uso do processo do jogo em relação a todos os núcleos */
        try (BufferedReader r = new BufferedReader(new FileReader("/proc/self/stat"))) {
            String s = r.readLine();
            String[] f = s.substring(s.lastIndexOf(')') + 2).split(" ");
            long ticks = Long.parseLong(f[11]) + Long.parseLong(f[12]);
            long now = SystemClock.elapsedRealtime();
            if (lastCpuTicks >= 0 && now > lastWall) {
                double sec = (ticks - lastCpuTicks) / 100.0, wall = (now - lastWall) / 1000.0;
                cpu = Math.round(100.0 * sec / wall / ncpu) + "%";
            }
            lastCpuTicks = ticks; lastWall = now;
        } catch (Exception e) { cpu = "--"; }
        /* GPU (Adreno/kgsl): várias fontes; usa a primeira que já mostrou
           algum valor acima de zero (no HyperOS algumas ficam sempre em 0) */
        int gbest = -1;
        for (int k = 0; k < GPU_SRC.length; k++) {
            int v = gpuRead(k);
            if (v > 0) gpuSeen[k] = true;
            if (v >= 0 && (gbest < 0 || gpuSeen[k])) { gbest = v; if (gpuSeen[k]) break; }
        }
        /* o uso medido pelo DXVK vale mais que o do sistema (bloqueado no HyperOS) */
        int gn = -1;
        if (gpuNativeOk) { try { gn = nativeGpuLoad(); } catch (Throwable e) { gpuNativeOk = false; } }
        if (gn >= 0) gbest = gn;
        gpu = gbest >= 0 ? gbest + "%" : "--";
        /* RAM do aparelho */
        try {
            ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
            ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo();
            am.getMemoryInfo(mi);
            ram = Math.round(100.0 * (mi.totalMem - mi.availMem) / mi.totalMem) + "%";
        } catch (Exception e) { ram = "--"; }
        /* temperatura do CPU: a maior das zonas térmicas do CPU */
        if (cpuZones == null) {
            cpuZones = new java.util.ArrayList<>();
            for (int i = 0; i < 120; i++) {
                String t = readLine("/sys/class/thermal/thermal_zone" + i + "/type");
                if (t == null) continue;
                t = t.toLowerCase();
                if (t.startsWith("cpu") || t.contains("cpuss") || t.contains("cpu-") || t.startsWith("apc") || t.contains("soc_max"))
                    cpuZones.add("/sys/class/thermal/thermal_zone" + i + "/temp");
            }
        }
        double best = -1000;
        for (String z : cpuZones) {
            String v = readLine(z);
            if (v == null) continue;
            try { double d = Double.parseDouble(v.trim()); if (d > 1000) d /= 1000.0; if (d > 0 && d < 150 && d > best) best = d; } catch (Exception e) { }
        }
        ctemp = best > -1000 ? String.format("%.1f°C", best) : "--";
        /* bateria: potência e temperatura */
        try {
            Intent bi = c.registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            int mv = bi != null ? bi.getIntExtra(BatteryManager.EXTRA_VOLTAGE, 0) : 0;
            int t10 = bi != null ? bi.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, Integer.MIN_VALUE) : Integer.MIN_VALUE;
            if (t10 != Integer.MIN_VALUE) temp = String.format("%.1f°C", t10 / 10.0);
            BatteryManager bm = (BatteryManager) c.getSystemService(Context.BATTERY_SERVICE);
            long cur = Math.abs((long) bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW));
            double amps = cur > 20000 ? cur / 1e6 : cur / 1e3;   /* µA na maioria; alguns aparelhos dão mA */
            if (mv > 0 && cur != 0 && cur != Integer.MAX_VALUE) pwr = String.format("%.1fW", amps * mv / 1000.0);
        } catch (Exception e) { pwr = "--"; }
        /* FPS e tempos de quadro */
        if (nativeOk) {
            try { nft = nativeFrameStats(ft); } catch (Throwable e) { nativeOk = false; nft = 0; }
        }
        if (nft > 0) {
            float sum = 0; int n = 0;
            for (int i = nft - 1; i >= 0 && sum < 1000f; i--) { sum += ft[i]; n++; }
            fps = sum > 0 ? String.valueOf(Math.round(n * 1000f / sum)) : "--";
        }
    }

    private static final String[] GPU_SRC = {
        "/sys/class/kgsl/kgsl-3d0/gpubusy",
        "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage",
        "/sys/class/kgsl/kgsl-3d0/devfreq/gpu_load",
        "/sys/kernel/gpu/gpu_busy",
    };
    private final boolean[] gpuSeen = new boolean[GPU_SRC.length];
    private int gpuRead(int k) {
        String b = readLine(GPU_SRC[k]);
        if (b == null) return -1;
        try {
            if (k == 0) {
                String[] p = b.trim().split("\\s+");
                long busy = Long.parseLong(p[0]), tot = Long.parseLong(p[1]);
                return tot > 0 ? (int) Math.min(100, Math.round(100.0 * busy / tot)) : 0;
            }
            String d = b.replaceAll("[^0-9]", "");
            return d.isEmpty() ? -1 : Math.min(100, Integer.parseInt(d));
        } catch (Exception e) { return -1; }
    }

    private static String readLine(String path) {
        try (BufferedReader r = new BufferedReader(new FileReader(path))) { return r.readLine(); }
        catch (Exception e) { return null; }
    }

    /* layout: linha no topo (padrão) ou coluna no canto superior esquerdo */
    private boolean column;
    public void setColumn(boolean c) { column = c; requestLayout(); invalidate(); }
    public boolean isColumn() { return column; }
    private float rowH() { return 20 * dp; }

    @Override protected void onMeasure(int w, int hs) {
        if (column) {
            setMeasuredDimension((int) (150 * dp), (int) (8 * rowH() + 14 * dp));
        } else setMeasuredDimension(MeasureSpec.getSize(w), (int) (22 * dp));
    }

    private void drawColumn(Canvas cv, String[] lab, String[] val, int[] col) {
        float W = getWidth(), H = getHeight(), pad = 10 * dp, rh = rowH();
        cv.drawRoundRect(1 * dp, 1 * dp, W - 1 * dp, H - 1 * dp, 9 * dp, 9 * dp, bg);
        float y0 = 7 * dp;
        for (int i = 0; i < lab.length; i++) {
            float y = y0 + rh * i + rh / 2 - (txt.descent() + txt.ascent()) / 2;
            lbl.setColor(col[i]);
            cv.drawText(lab[i], pad, y, lbl);
            cv.drawText(val[i], pad + lbl.measureText(lab[i]), y, txt);
        }
        float gt = y0 + rh * lab.length + 3 * dp, gb = H - 6 * dp, gx = pad, gw = W - 2 * pad;
        if (nft > 1) {
            Path p = new Path();
            for (int i = 0; i < nft; i++) {
                float v = Math.min(ft[i], 50f);
                float px = gx + gw * i / (ft.length - 1), py = gb - (gb - gt) * v / 50f;
                if (i == 0) p.moveTo(px, py); else p.lineTo(px, py);
            }
            cv.drawPath(p, line);
        }
    }

    private static final int C_GPU = Color.rgb(90, 220, 90), C_CPU = Color.rgb(240, 160, 30), C_RAM = Color.rgb(70, 170, 240),
        C_PWR = Color.rgb(190, 120, 240), C_TMP = Color.rgb(235, 70, 70), C_FPS = Color.rgb(240, 230, 70);

    @Override protected void onDraw(Canvas cv) {
        float H = getHeight(), W = getWidth();
        float gw = 70 * dp;                        /* largura do gráfico */
        String[] lab = { "GPU ", "CPU ", "RAM ", "PWR ", "CPU ", "Bateria ", "FPS " };
        String[] val = { gpu, cpu, ram, pwr, ctemp, temp, fps };
        int[] col = { C_GPU, C_CPU, C_RAM, C_PWR, C_TMP, C_TMP, C_FPS };
        if (column) { drawColumn(cv, lab, val, col); return; }
        float gap = 7 * dp, total = 0;
        for (int i = 0; i < lab.length; i++) total += lbl.measureText(lab[i]) + txt.measureText(val[i]) + 2 * gap;
        total += gw;
        float x0 = (W - total) / 2, pad = 8 * dp;
        cv.drawRoundRect(x0 - pad, 1 * dp, x0 + total + pad, H - 1 * dp, 7 * dp, 7 * dp, bg);
        float y = H / 2 - (txt.descent() + txt.ascent()) / 2, x = x0;
        for (int i = 0; i < lab.length; i++) {
            lbl.setColor(col[i]);
            cv.drawText(lab[i], x, y, lbl); x += lbl.measureText(lab[i]);
            cv.drawText(val[i], x, y, txt); x += txt.measureText(val[i]) + gap;
            cv.drawLine(x, 5 * dp, x, H - 5 * dp, grid); x += gap;
        }
        /* gráfico do tempo de quadro: escala 0..50 ms */
        float gx = x, gt = 5 * dp, gb = H - 5 * dp;
        if (nft > 1) {
            Path p = new Path();
            for (int i = 0; i < nft; i++) {
                float v = Math.min(ft[i], 50f);
                float px = gx + gw * i / (ft.length - 1), py = gb - (gb - gt) * v / 50f;
                if (i == 0) p.moveTo(px, py); else p.lineTo(px, py);
            }
            cv.drawPath(p, line);
        }
    }
}
