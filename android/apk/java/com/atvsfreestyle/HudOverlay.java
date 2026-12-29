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
import android.os.HandlerThread;
import android.os.SystemClock;
import android.view.View;

/* Painel fixo no topo da tela (estilo HUD de desempenho): CPU, GPU, RAM,
   potência em W, temperatura da bateria, FPS e o gráfico do tempo de cada
   quadro. Os tempos de quadro vêm do runtime nativo (nativeFrameStats).
   Atualiza a cada 500 ms (temperatura, RAM e bateria a cada 2 s). Os sensores
   são lidos numa thread de segundo plano, que roda nos núcleos pequenos: até a
   0.52 isso ocupava a thread da tela, a mesma que recebe toque e controle.
   Toque rápido troca linha/coluna; arrastar move. */
public class HudOverlay extends View {
    /* preenche out com os últimos tempos de quadro em ms (mais antigo
       primeiro) e devolve quantos são */
    static native int nativeFrameStats(float[] out);
    static native int nativeGpuLoad();
    static native float nativeLow1();   /* FPS do 1% de quadros mais lentos; 0 = ainda sem amostra */
    static native double nativeNow();
    static native void nativePresentSize(int[] out);   /* o que o jogo desenha (l, a) e o que a tela recebe (l, a) */
    static native void nativeWarn(String t);   /* aviso no diag.log */

    /* ---------- gravador do painel (logs/hud.csv) ----------
       A cada segundo grava uma linha com tudo o que ele mostra, mais a
       frequência de cada grupo de núcleos e da GPU, no mesmo relógio do diag.log. Funciona com o painel escondido também.
       Os sensores do sistema só mudam algumas vezes por segundo; o tempo de
       cada quadro fica no quadros.bin, gravado pelo jogo. */
    static String logDir;
    private java.io.Writer rec;
    private boolean recFailed;
    private String[] freqPaths;
    private String clean(String v) { return v == null ? "" : v.replace("°C", "").replace("%", "").replace("W", "").replace("--", "").replace(',', '.'); }
    private void record() {
        if (recFailed || logDir == null) return;
        try {
            if (rec == null) {
                rec = new java.io.BufferedWriter(new java.io.FileWriter(new java.io.File(logDir, "hud.csv"), false), 8192);
                java.util.List<String> fp = new java.util.ArrayList<>();
                StringBuilder hdr = new StringBuilder("tempo_s;fps;gpu_pct;cpu_pct;ram_pct;watts;cpu_temp;bat_temp;tela_hz");
                java.io.File[] pol = new java.io.File("/sys/devices/system/cpu/cpufreq").listFiles();
                if (pol != null) {
                    java.util.Arrays.sort(pol);
                    for (java.io.File f : pol) if (f.getName().startsWith("policy")) { fp.add(f.getPath() + "/scaling_cur_freq"); hdr.append(";mhz_").append(f.getName()); }
                }
                fp.add("/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq"); hdr.append(";mhz_gpu");
                freqPaths = fp.toArray(new String[0]);
                rec.write(hdr.append('\n').toString());
            }
            double t = 0;
            try { t = nativeNow(); } catch (Throwable e) { }
            float hz = 0;
            try { hz = ((android.view.WindowManager) getContext().getSystemService(Context.WINDOW_SERVICE)).getDefaultDisplay().getRefreshRate(); } catch (Throwable e) { }
            StringBuilder b = new StringBuilder();
            b.append(String.format(java.util.Locale.US, "%.2f", t)).append(';').append(clean(fps)).append(';').append(clean(gpu)).append(';')
             .append(clean(cpu)).append(';').append(clean(ram)).append(';').append(clean(pwr)).append(';').append(clean(ctemp)).append(';')
             .append(clean(temp)).append(';').append(Math.round(hz));
            for (String fpth : freqPaths) {
                String v = readLine(fpth); long mhz = -1;
                try { long x = Long.parseLong(v.trim()); mhz = x > 10000000 ? x / 1000000 : x > 10000 ? x / 1000 : x; } catch (Exception e) { }
                b.append(';'); if (mhz >= 0) b.append(mhz);
            }
            rec.write(b.append('\n').toString());
            if (++recLines % 10 == 0) rec.flush();
            if (recLines > 40000) { rec.close(); recFailed = true; }
        } catch (Exception e) { recFailed = true; }
    }
    private int recLines;
    private boolean gpuNativeOk = true;

    private final Handler h;
    private final Paint bg = new Paint(), txt = new Paint(), lbl = new Paint(), line = new Paint(), grid = new Paint(), tiny = new Paint();
    private final float[] ft = new float[120], ftRead = new float[120];   /* ft: o que o desenho usa (synchronized) */
    private int nft;
    private volatile String cpu = "--", gpu = "--", ram = "--", pwr = "--", temp = "--", fps = "--", ctemp = "--";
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
        tiny.setColor(Color.argb(240, 255, 255, 255)); tiny.setAntiAlias(true); tiny.setTextSize(10.5f * dp);
        tiny.setTypeface(Typeface.create(Typeface.MONOSPACE, Typeface.NORMAL));
        setFocusable(false);
        HandlerThread th = new HandlerThread("atv-painel", android.os.Process.THREAD_PRIORITY_BACKGROUND);
        th.start();
        h = new Handler(th.getLooper());
        h.post(tick);
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            /* a tela do app parou por mais de 1 s: guarda quando foi e quanto durou */
            long now = SystemClock.uptimeMillis(), late = lastTick == 0 ? 0 : now - lastTick - 500;
            lastTick = now;
            if (late > 1000 && warns++ < 100) try { nativeWarn(String.format(java.util.Locale.US, "AVISO: o painel ficou parado por %.1f s", (late + 500) / 1000.0)); } catch (Throwable e) { }
            update(ticks % 4 == 0);
            if (ticks++ % 2 == 0) record();
            if (getVisibility() == VISIBLE) { postInvalidate(); post(fit); }
            long took = SystemClock.uptimeMillis() - now;
            if (took > 1000 && warns++ < 100) try { nativeWarn(String.format(java.util.Locale.US, "AVISO: ler os sensores do painel levou %.1f s", took / 1000.0)); } catch (Throwable e) { }
            lastTick += took;
            h.postDelayed(this, 500);
        }
    };
    @Override protected void onDetachedFromWindow() { super.onDetachedFromWindow(); h.getLooper().quitSafely(); }
    private long lastTick;
    private int warns, ticks;

    private void update(boolean slow) {
        Context c = getContext();
        /* CPU: uso do processo do jogo em relação a todos os núcleos */
        try {
            String s = readLine("/proc/self/stat");
            String[] f = s.substring(s.lastIndexOf(')') + 2).split(" ");
            long ticks = Long.parseLong(f[11]) + Long.parseLong(f[12]);
            long now = SystemClock.elapsedRealtime();
            if (lastCpuTicks >= 0 && now > lastWall) {
                double sec = (ticks - lastCpuTicks) / 100.0, wall = (now - lastWall) / 1000.0;
                cpu = Math.round(100.0 * sec / wall / ncpu) + "%";
            }
            lastCpuTicks = ticks; lastWall = now;
        } catch (Exception e) { cpu = "--"; }
        /* GPU: o uso medido pelo DXVK; sem ele, os arquivos do sistema (Adreno/kgsl),
           usando o primeiro que já mostrou algum valor acima de zero (no HyperOS
           alguns ficam sempre em 0) */
        int gbest = -1;
        if (gpuNativeOk) { try { gbest = nativeGpuLoad(); } catch (Throwable e) { gpuNativeOk = false; } }
        for (int k = 0; gbest < 0 && k < GPU_SRC.length; k++) {
            int v = gpuRead(k);
            if (v > 0) gpuSeen[k] = true;
            if (v >= 0 && gpuSeen[k]) gbest = v;
        }
        gpu = gbest >= 0 ? gbest + "%" : "--";
        if (slow) updateSlow(c);
        if (on(8)) updateRes();
        if (slow && on(9)) try { float l = nativeLow1(); low = l > 0 ? String.valueOf(Math.round(l)) : "--"; } catch (Throwable e) { }
        /* FPS e tempos de quadro */
        if (nativeOk) {
            int n = 0;
            try { n = nativeFrameStats(ftRead); } catch (Throwable e) { nativeOk = false; }
            synchronized (ft) { System.arraycopy(ftRead, 0, ft, 0, n); nft = n; }
            float sum = 0; int k = 0;
            for (int i = n - 1; i >= 0 && sum < 1000f; i--) { sum += ftRead[i]; k++; }
            if (n > 0) fps = sum > 0 ? String.valueOf(Math.round(k * 1000f / sum)) : "--";
            sum = 0; k = 0;
            for (int i = n - 1; i >= 0 && sum < 500f; i--) { sum += ftRead[i]; k++; }
            if (k > 0) ms = sum / k < 100 ? num(String.format("%.1f ms", sum / k)) : Math.round(sum / k) + " ms";
        }
    }

    /* o que muda devagar ou custa caro (cada um é um pedido a outro processo ou
       dezenas de sensores) */
    private void updateSlow(Context c) {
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
                String t = readOnce("/sys/class/thermal/thermal_zone" + i + "/type");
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
            if (t10 != Integer.MIN_VALUE) {
                temp = String.format("%.1f°C", t10 / 10.0);
                Heat ht = heat;
                if (ht != null) ht.temp(t10 / 10f);
            }
            BatteryManager bm = (BatteryManager) c.getSystemService(Context.BATTERY_SERVICE);
            long cur = Math.abs((long) bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW));
            double amps = cur > 20000 ? cur / 1e6 : cur / 1e3;   /* µA na maioria; alguns aparelhos dão mA */
            if (mv > 0 && cur != 0 && cur != Integer.MAX_VALUE) pwr = String.format("%.1fW", amps * mv / 1000.0);
        } catch (Exception e) { pwr = "--"; }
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

    /* Arquivos de /proc e /sys lidos sempre ficam abertos e são relidos do
       começo: uma chamada por leitura, em vez de abrir e fechar. O que falhar 3
       vezes seguidas (bloqueado pelo Android) não é mais tentado. Só a thread do painel usa. */
    private final java.util.HashMap<String, java.io.RandomAccessFile> open = new java.util.HashMap<>();
    private final java.util.HashMap<String, Integer> fails = new java.util.HashMap<>();
    private final byte[] buf = new byte[1024];
    private String readLine(String path) {
        Integer bad = fails.get(path);
        if (bad != null && bad >= 3) return null;
        java.io.RandomAccessFile f = open.get(path);
        try {
            if (f == null) { f = new java.io.RandomAccessFile(path, "r"); open.put(path, f); }
            else f.seek(0);
            String s = firstLine(f);
            if (s != null) { if (bad != null) fails.remove(path); return s; }
        } catch (Exception e) { }
        if (f != null) { open.remove(path); try { f.close(); } catch (Exception e) { } }
        fails.put(path, bad == null ? 1 : bad + 1);
        return null;
    }
    private String readOnce(String path) {
        try (java.io.RandomAccessFile f = new java.io.RandomAccessFile(path, "r")) { return firstLine(f); }
        catch (Exception e) { return null; }
    }
    private String firstLine(java.io.RandomAccessFile f) throws java.io.IOException {
        int n = f.read(buf), k = 0;
        while (k < n && buf[k] != '\n') k++;
        return n <= 0 ? null : new String(buf, 0, k, java.nio.charset.StandardCharsets.ISO_8859_1);
    }

    /* formato: linha ou coluna. Um toque rápido troca o formato; tocar,
       segurar e arrastar move o painel, que fica onde for solto. Formato e
       posição ficam salvos. */
    private boolean column;
    public void setColumn(boolean c) { column = c; resize(); }
    public boolean isColumn() { return column; }
    private float rowH() { return 20 * dp; }

    /* o que mostrar (menu lateral, 0.43): bits 0..6 = GPU, CPU, RAM, PWR,
       CPU °C, BAT °C, FPS; bit 7 = gráfico do tempo de quadro (FT); bit 8 = resolução (RES); bit 9 = 1% low */
    private int mask = 0xFF;
    public void setMask(int m) { mask = m; resize(); }
    private boolean on(int i) { return (mask & (1 << i)) != 0; }
    private boolean item(int i) { return on(i < 7 ? i : i == 7 ? 9 : 8); }   /* linhas de texto: 0..6, 1% low e RES */
    private volatile String low = "--", res = "--";
    static volatile boolean sgsr;            /* SGSR 1 ligado no menu */
    private final int[] size = new int[4];
    private int resKey;
    private void updateRes() {
        try { nativePresentSize(size); } catch (Throwable e) { return; }
        boolean on = sgsr && size[1] < size[3];
        int k = size[1] * 31 + size[3] * 2 + (on ? 1 : 0);
        if (k == resKey || size[1] <= 0) return;
        resKey = k;
        res = size[1] + "→" + size[3] + (on ? " SGSR" : "");
    }
    /* temperatura da bateria para o emoji, a cada 2 s, com o painel escondido também */
    interface Heat { void temp(float t); }
    volatile Heat heat;
    private int nRows() { int n = 0; for (int i = 0; i < 9; i++) if (item(i)) n++; return n; }

    private static final String[] LAB_PT = { "GPU ", "CPU ", "RAM ", "PWR ", "CPU ", "Bateria ", "FPS ", "1% LOW ", "RES " },
        LAB_EN = { "GPU ", "CPU ", "RAM ", "PWR ", "CPU ", "Battery ", "FPS ", "1% LOW ", "RES " };
    private static String[] lab() { return Lang.en ? LAB_EN : LAB_PT; }
    private String[] vals() { return new String[] { gpu, cpu, ram, num(pwr), deg(ctemp), deg(temp), fps, low, res }; }
    /* com o app em inglês: temperaturas em Fahrenheit e ponto no lugar da vírgula. Só na tela: o hud.csv continua em Celsius */
    static String num(String v) { return Lang.en ? v.replace(',', '.') : v; }
    static String deg(String v) {
        if (!Lang.en || !v.endsWith("°C")) return v;
        try { return String.format(java.util.Locale.US, "%.1f°F", Float.parseFloat(v.substring(0, v.length() - 2).replace(',', '.')) * 1.8f + 32); } catch (NumberFormatException e) { return v; }
    }
    private float graphW() { return 60 * dp; }

    /* a barra tem o tamanho do que está escrito nela */
    private float wantW() {
        String[] v = vals();
        float gap = 5 * dp, pad = 7 * dp, sum = 0, max = 0;
        for (int i = 0; i < lab().length; i++) if (item(i)) {
            float w = lbl.measureText(lab()[i]) + txt.measureText(v[i]);
            sum += w + 2 * gap; max = Math.max(max, w);
        }
        float g = on(7) ? graphW() + msW() : 0;
        if (column) return Math.max(max, g) + 2 * (pad + dp);
        return Math.max(0, sum - (on(7) ? 0 : 2 * gap)) + g + 2 * pad;
    }

    /* A largura acompanha o texto: cresce na hora e só encolhe depois de 5 s
       sobrando, para a barra não ficar pulsando. O centro fica no lugar. */
    private int fitW;
    private long wideSince;
    private float cx = -1, topY;        /* onde o painel foi deixado: centro e topo */
    private final Runnable fit = () -> {
        int w = (int) Math.ceil(wantW());
        long now = SystemClock.uptimeMillis();
        if (w >= fitW) wideSince = 0;
        else if (wideSince == 0) wideSince = now;
        if (w > fitW || (wideSince != 0 && now - wideSince > 5000)) resize();
    };
    private void resize() { fitW = 0; wideSince = 0; requestLayout(); invalidate(); }
    @Override protected void onSizeChanged(int w, int h, int ow, int oh) {
        super.onSizeChanged(w, h, ow, oh);
        if (cx >= 0 && !locked && !dragging) post(() -> { if (!locked && !dragging) { place(); if (listener != null) listener.onHudMoved(); } });
    }
    private void place() { clampTo(cx - getWidth() / 2f, topY); }
    void putAt(float centerX, float y) { cx = centerX; topY = y; locked = false; setScaleX(1); setScaleY(1); place(); }
    float centerX() { return getX() + getWidth() / 2f; }
    /* até a 0.54 a barra tinha largura fixa e sobrava espaço: acha o centro dela na posição salva */
    float oldCenter(float x) {
        String[] tpl = { "100%", "100%", "100%", "99,9W", Lang.en ? "199.9°F" : "99,9°C", Lang.en ? "199.9°F" : "99,9°C", "120", "", "1080→1220 SGSR" };
        if (column) return x + getWidth() / 2f;
        float w = (on(7) ? 70 * dp : 0) + 16 * dp;
        for (int i = 0; i < lab().length; i++) if (i != 7 && item(i)) w += lbl.measureText(lab()[i]) + txt.measureText(tpl[i]) + 14 * dp;
        return x + w / 2;
    }

    @Override protected void onMeasure(int w, int hs) {
        if (fitW == 0) fitW = (int) Math.ceil(wantW());
        int fit = fitW;
        if (column) setMeasuredDimension(fit, (int) (nRows() * rowH() + (on(7) ? rowH() : 0) + 10 * dp));
        else setMeasuredDimension(fit, (int) (22 * dp));
    }

    /* ---------- toque: arrastar ou trocar o formato ---------- */
    public interface Listener {
        void onHudChanged(boolean column, float centerX, float y);   /* o jogador mexeu: salvar */
        default void onHudMoved() { }                                /* só mudou de largura */
    }
    private Listener listener;
    public void setListener(Listener l) { listener = l; setClickable(true); }
    private float downX, downY, startX, startY;
    private long downT;
    private boolean dragging;

    /* mantém o painel inteiro dentro da tela */
    public void clampTo(float x, float y) {
        View p = (View) getParent();
        if (p == null) { setX(x); setY(y); return; }
        float mw = Math.max(0, p.getWidth() - getWidth()), mh = Math.max(0, p.getHeight() - getHeight());
        setX(Math.max(0, Math.min(x, mw)));
        setY(Math.max(0, Math.min(y, mh)));
    }

    /* com o menu lateral aberto o painel fica à direita dele, menor se não couber */
    private boolean locked;
    public void besideMenu(int menuW) {
        View p = (View) getParent();
        if (p == null || getWidth() == 0) return;
        locked = true;
        float room = p.getWidth() - menuW - 12 * dp, k = Math.min(1, room / getWidth());
        setPivotX(0); setPivotY(0); setScaleX(k); setScaleY(k);
        setX(menuW + (room - getWidth() * k) / 2); setY(6 * dp);
    }

    @Override public boolean onTouchEvent(android.view.MotionEvent e) {
        if (listener == null || locked) return false;
        switch (e.getActionMasked()) {
        case android.view.MotionEvent.ACTION_DOWN:
            downX = e.getRawX(); downY = e.getRawY(); startX = getX(); startY = getY();
            downT = SystemClock.uptimeMillis(); dragging = false;
            return true;
        case android.view.MotionEvent.ACTION_MOVE: {
            float dx = e.getRawX() - downX, dy = e.getRawY() - downY;
            if (!dragging && Math.hypot(dx, dy) > 10 * dp) dragging = true;
            if (dragging) clampTo(startX + dx, startY + dy);
            return true;
        }
        case android.view.MotionEvent.ACTION_UP:
            if (!dragging && SystemClock.uptimeMillis() - downT < 350) {
                setColumn(!column);
                /* depois do novo tamanho, ajusta para não sair da tela */
                post(() -> { place(); listener.onHudChanged(column, cx, topY); });
            } else {
                dragging = false; cx = centerX(); topY = getY();
                listener.onHudChanged(column, cx, topY);
            }
            return true;
        case android.view.MotionEvent.ACTION_CANCEL:
            dragging = false;
            return true;
        }
        return true;
    }

    /* número discreto no fim do gráfico: tempo médio dos quadros do último meio segundo */
    private volatile String ms = "-- ms";
    private float msW() { return tiny.measureText(ms) + 4 * dp; }

    /* gráfico do tempo de quadro: escala 0..50 ms */
    private void graph(Canvas cv, float gx, float gt, float gw, float gb) {
        if (!on(7)) return;
        Path p = new Path();
        synchronized (ft) {
          if (nft < 2) return;
          for (int i = 0; i < nft; i++) {
            float px = gx + gw * i / (ft.length - 1), py = gb - (gb - gt) * Math.min(ft[i], 50f) / 50f;
            if (i == 0) p.moveTo(px, py); else p.lineTo(px, py);
          }
        }
        cv.drawPath(p, line);
        cv.drawText(ms, gx + gw + 4 * dp, (gt + gb) / 2 - (tiny.descent() + tiny.ascent()) / 2, tiny);
    }

    private void drawColumn(Canvas cv, String[] lab, String[] val, int[] col) {
        float W = getWidth(), H = getHeight(), pad = 8 * dp, rh = rowH();
        cv.drawRoundRect(1 * dp, 1 * dp, W - 1 * dp, H - 1 * dp, 9 * dp, 9 * dp, bg);
        float y0 = 5 * dp; int r = 0;
        for (int i = 0; i < lab.length; i++) {
            if (!item(i)) continue;
            float y = y0 + rh * r++ + rh / 2 - (txt.descent() + txt.ascent()) / 2;
            lbl.setColor(col[i]);
            cv.drawText(lab[i], pad, y, lbl);
            cv.drawText(val[i], pad + lbl.measureText(lab[i]), y, txt);
        }
        float gt = y0 + rh * r + 3 * dp, gb = H - 5 * dp, gx = pad, gw = graphW();
        graph(cv, gx, gt, gw, gb);
    }

    private static final int C_GPU = Color.rgb(90, 220, 90), C_CPU = Color.rgb(240, 160, 30), C_RAM = Color.rgb(70, 170, 240),
        C_PWR = Color.rgb(190, 120, 240), C_TMP = Color.rgb(235, 70, 70), C_FPS = Color.rgb(240, 230, 70), C_RES = Color.rgb(80, 215, 205), C_LOW = Color.rgb(255, 170, 110);

    @Override protected void onDraw(Canvas cv) {
        float H = getHeight(), W = getWidth();
        float gw = graphW();                       /* largura do gráfico */
        String[] lab = lab(), val = vals();
        int[] col = { C_GPU, C_CPU, C_RAM, C_PWR, C_TMP, C_TMP, C_FPS, C_LOW, C_RES };
        if (column) { drawColumn(cv, lab, val, col); return; }
        float gap = 5 * dp, pad = 7 * dp, x0 = pad;
        cv.drawRoundRect(1 * dp, 1 * dp, W - 1 * dp, H - 1 * dp, 7 * dp, 7 * dp, bg);
        float y = H / 2 - (txt.descent() + txt.ascent()) / 2, x = x0;
        int last = on(7) ? lab.length : 0;   /* sem o gráfico, o último item não tem risco depois dele */
        if (!on(7)) for (int i = 0; i < lab.length; i++) if (item(i)) last = i;
        for (int i = 0; i < lab.length; i++) {
            if (!item(i)) continue;
            lbl.setColor(col[i]);
            cv.drawText(lab[i], x, y, lbl); x += lbl.measureText(lab[i]);
            cv.drawText(val[i], x, y, txt); x += txt.measureText(val[i]) + gap;
            if (i < last) { cv.drawLine(x, 5 * dp, x, H - 5 * dp, grid); x += gap; }
        }
        float gx = x, gt = 5 * dp, gb = H - 5 * dp;
        graph(cv, gx, gt, gw, gb);
    }
}
