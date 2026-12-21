package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;

/* Menu lateral (0.43): fundo de lama do design do Francisco, faixa de pneu
   marcando o item escolhido e seções que abrem e fecham (Painel de
   desempenho, Controles, Gráficos, Avançado). Só uma seção aberta por vez.
   Controle: direcional move, A escolhe ou liga/desliga, B fecha a seção
   aberta (ou o menu, se nenhuma estiver aberta). As medidas seguem a
   altura da tela: tudo foi desenhado para 1220 px de altura. */
final class SideMenu {
    interface Host {
        void close();
        void quit();
        void editTouch();
        void changed(String key);   /* uma opção mudou: a atividade aplica */
        void extra(String what);    /* Extras: update, bug, credits */
    }

    static final int C_CREAM = Color.rgb(240, 228, 206), C_AMBER = Color.rgb(236, 184, 104), C_GRAY = Color.rgb(150, 138, 122);
    static final int C_ON = Color.rgb(95, 203, 58), C_OFF = Color.rgb(92, 82, 72);

    private final Context ctx;
    private final SharedPreferences prefs;
    private final Host host;
    private final float s;                 /* escala: altura da tela / 1220 */
    final FrameLayout root;
    private final ScrollView scroll;
    private final LinearLayout list;
    private final Bitmap strip;
    private final ArrayList<View> nav = new ArrayList<>();
    private int sel;
    private String open;                    /* seção aberta, ou null */
    private String focusKey = "Continuar";  /* para manter o foco ao reconstruir */

    SideMenu(Context c, SharedPreferences p, int screenH, Host h) {
        ctx = c; prefs = p; host = h;
        s = screenH / 1220f;
        strip = bmp("menu_strip");
        root = new FrameLayout(c);
        root.setClickable(true);   /* toques no menu não chegam ao jogo */
        Bitmap bg = bmp("menu_bg");
        int bw = bgW = bg != null ? (int) (bg.getWidth() * s) : px(1016);
        ImageView iv = new ImageView(c);
        iv.setImageBitmap(bg);
        iv.setScaleType(ImageView.ScaleType.FIT_XY);
        root.addView(iv, new FrameLayout.LayoutParams(bw, ViewGroup.LayoutParams.MATCH_PARENT));
        scroll = new ScrollView(c);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setOverScrollMode(View.OVER_SCROLL_NEVER);
        list = new LinearLayout(c);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(0, 0, 0, px(40));
        scroll.addView(list, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(scroll, new FrameLayout.LayoutParams(px(930), ViewGroup.LayoutParams.MATCH_PARENT));
        rebuild();
    }

    private int bgW;
    int width() { return bgW; }
    int px(float v) { return Math.round(v * s); }

    private Bitmap bmp(String name) {
        int id = ctx.getResources().getIdentifier(name, "drawable", ctx.getPackageName());
        if (id == 0) return null;
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inScaled = false;
        return BitmapFactory.decodeResource(ctx.getResources(), id, o);
    }

    /* ---------- ao abrir ---------- */
    void onOpen() {
        open = null; focusKey = "Continuar";
        rebuild();
        scroll.scrollTo(0, 0);
    }

    /* ---------- construção ---------- */
    private void rebuild() {
        list.removeAllViews();
        nav.clear();
        int keep = -1;
        Bitmap tb = bmp("menu_title");
        if (tb != null) {
            ImageView t = new ImageView(ctx);
            t.setImageBitmap(tb);
            t.setScaleType(ImageView.ScaleType.FIT_XY);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(px(tb.getWidth()), px(tb.getHeight()));
            lp.leftMargin = px(34); lp.topMargin = px(18); lp.bottomMargin = px(14);
            list.addView(t, lp);
        }
        String[][] rows = { { "Continuar", null }, { "Painel de desempenho", "painel" }, { "Controles", "ctrl" },
            { "Gráficos", "gfx" }, { "Driver", "drv" }, { "Avançado", "adv" }, { "Extras", "extras" }, { "Sair do jogo", null } };
        for (String[] r : rows) {
            final String label = r[0], key = r[1];
            View h = header(label, key);
            if (label.equals(focusKey)) keep = nav.size();
            addNav(h);
            if (key != null && key.equals(open)) section(key);
        }
        for (int i = 0; i < nav.size(); i++) if (focusKey.equals(nav.get(i).getTag())) keep = i;
        focus(keep >= 0 ? keep : 0, false);
    }

    private void addNav(View v) { nav.add(v); }

    private View header(String label, String key) {
        LinearLayout h = new LinearLayout(ctx);
        h.setOrientation(LinearLayout.HORIZONTAL);
        h.setGravity(Gravity.CENTER_VERTICAL);
        h.setTag(label);
        TextView mark = text("❯", 50, C_CREAM, true);
        mark.setVisibility(View.INVISIBLE);
        h.addView(mark, new LinearLayout.LayoutParams(px(58), ViewGroup.LayoutParams.WRAP_CONTENT));
        h.addView(text(label, 52, C_CREAM, true), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        if (key != null) {
            TextView a = text(key.equals(open) ? "▾" : "▸", 44, C_AMBER, true);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lp.rightMargin = px(110);
            h.addView(a, lp);
        }
        h.setPadding(px(20), 0, 0, 0);
        h.setClickable(true);
        h.setOnClickListener(v -> {
            focusKey = label;
            if (label.equals("Continuar")) { host.close(); return; }
            if (label.equals("Sair do jogo")) { host.quit(); return; }
            open = key.equals(open) ? null : key;
            rebuild();
        });
        list.addView(h, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(104)));
        return h;
    }

    private void sub(String t) {
        TextView v = text(t, 36, C_AMBER, true);
        v.setPadding(px(106), px(4), 0, px(8));
        list.addView(v);
    }

    private void note(String t, int color, int size) {
        TextView v = text(t, size, color, false);
        v.setPadding(px(106), 0, 0, px(14));
        list.addView(v);
    }

    /* grade de interruptores em 2 colunas */
    private LinearLayout gridRow;
    private void cell(String id, String label, boolean on, boolean enabled, int cols, View.OnClickListener l) {
        if (gridRow == null || gridRow.getChildCount() >= cols) {
            gridRow = new LinearLayout(ctx);
            gridRow.setOrientation(LinearLayout.HORIZONTAL);
            gridRow.setPadding(px(96), 0, px(40), 0);
            list.addView(gridRow, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(78)));
        }
        LinearLayout c = new LinearLayout(ctx);
        c.setOrientation(LinearLayout.HORIZONTAL);
        c.setGravity(Gravity.CENTER_VERTICAL);
        c.setPadding(px(10), 0, px(14), 0);
        c.setTag(id);
        c.addView(text(label, 38, enabled ? C_CREAM : C_GRAY, false), new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        c.addView(new Switch(ctx, on, enabled), new LinearLayout.LayoutParams(px(108), px(62)));
        if (enabled) {
            c.setClickable(true);
            c.setOnClickListener(v -> { focusKey = id; l.onClick(v); rebuild(); });
            addNav(c);
        }
        gridRow.addView(c, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1));
    }
    /* linha de um driver: nome rolando devagar, chave e lixeira */
    private void driverRow(Drivers.Info d, boolean on) {
        LinearLayout r = new LinearLayout(ctx);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setGravity(Gravity.CENTER_VERTICAL);
        r.setPadding(px(106), 0, px(40), 0);
        TextView n = text(Drivers.label(d), 38, C_CREAM, false);
        n.setSingleLine(true);
        n.setEllipsize(android.text.TextUtils.TruncateAt.MARQUEE);
        n.setMarqueeRepeatLimit(-1);
        n.setHorizontallyScrolling(true);
        n.setSelected(true);
        r.addView(n, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1));
        LinearLayout sw = new LinearLayout(ctx);
        sw.setGravity(Gravity.CENTER_VERTICAL);
        sw.setPadding(px(10), 0, px(10), 0);
        sw.setTag("drv:" + d.id);
        sw.addView(new Switch(ctx, on, true), new LinearLayout.LayoutParams(px(108), px(62)));
        sw.setClickable(true);
        sw.setOnClickListener(v -> { focusKey = "drv:" + d.id; Drivers.setActive(ctx, on ? null : d.id); host.changed("driver"); rebuild(); });
        addNav(sw);
        r.addView(sw, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, px(78)));
        TextView t = text("🗑", 40, C_CREAM, false);
        t.setGravity(Gravity.CENTER);
        t.setPadding(px(16), 0, px(16), 0);
        t.setTag("drvdel:" + d.id);
        t.setClickable(true);
        t.setOnClickListener(v -> {
            new android.app.AlertDialog.Builder(ctx)
                .setTitle("Desvincular driver")
                .setMessage("Remover " + Drivers.label(d) + " do app? O arquivo .zip original não é apagado.")
                .setPositiveButton("Remover", (dl, w) -> { Drivers.remove(ctx, d.id); focusKey = "Driver"; host.changed("driver"); rebuild(); })
                .setNegativeButton("Cancelar", null).show();
        });
        addNav(t);
        r.addView(t, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, px(78)));
        list.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(84)));
    }
    void refresh() { rebuild(); }

    private void endGrid(int cols) {
        if (gridRow != null) while (gridRow.getChildCount() < cols) gridRow.addView(new View(ctx), new LinearLayout.LayoutParams(0, 1, 1));
        gridRow = null;
        View sp = new View(ctx);
        list.addView(sp, new LinearLayout.LayoutParams(1, px(12)));
    }

    private void link(String id, String t, View.OnClickListener l) {
        TextView v = text(t + "  ›", 36, C_CREAM, false);
        v.setPadding(px(106), px(6), px(20), px(6));
        v.setTag(id);
        v.setClickable(true);
        v.setOnClickListener(x -> { focusKey = id; l.onClick(x); });
        list.addView(v, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(66)));
        v.setGravity(Gravity.CENTER_VERTICAL);
        addNav(v);
    }

    private void section(String key) {
        SharedPreferences.Editor ed;
        if (key.equals("painel")) {
            sub("O que mostrar");
            String[] n = { "GPU", "CPU", "RAM", "PWR", "CPU °C", "BAT °C", "FPS", "FT" };
            final int m = prefs.getInt("hud_mask", 0xFF);
            for (int i = 0; i < n.length; i++) {
                final int bit = 1 << i;
                cell("hud" + i, n[i], (m & bit) != 0, true, 2, v -> {
                    prefs.edit().putInt("hud_mask", prefs.getInt("hud_mask", 0xFF) ^ bit).apply();
                    host.changed("hud");
                });
            }
            endGrid(2);
            sub("Formato");
            boolean col = prefs.getBoolean("hud_col", false);
            cell("hudlin", "Linha", !col, true, 2, v -> { prefs.edit().putBoolean("hud_col", false).apply(); host.changed("hud"); });
            cell("hudcol", "Coluna", col, true, 2, v -> { prefs.edit().putBoolean("hud_col", true).apply(); host.changed("hud"); });
            endGrid(2);
        } else if (key.equals("ctrl")) {
            sub("Controles de toque");
            cell("tc", "Mostrar na tela", prefs.getBoolean("tc_on", true), true, 1, v -> {
                prefs.edit().putBoolean("tc_on", !prefs.getBoolean("tc_on", true)).apply(); host.changed("tc_on");
            });
            endGrid(1);
            sub("Botões na tela");
            String[] st = { "xbox", "ps", "pc", "auto" }, sn = { "XBX", "PS", "PC", "AUTO" };
            String cur = prefs.getString("pad_style", "auto");
            for (int i = 0; i < st.length; i++) {
                final String v0 = st[i];
                cell("pad" + v0, sn[i], cur.equals(v0), true, 2, v -> { prefs.edit().putString("pad_style", v0).apply(); host.changed("pad_style"); });
            }
            endGrid(2);
            sub("Layout dos botões na tela");
            int lay = prefs.getInt("tc_layout", 0);
            int[] lv = { 1, 2, 0 }; String[] ln = { "Corrida", "Menus", "Auto" };
            for (int i = 0; i < lv.length; i++) {
                final int v0 = lv[i];
                cell("lay" + v0, ln[i], lay == v0, true, 2, v -> { prefs.edit().putInt("tc_layout", v0).apply(); host.changed("tc_layout"); });
            }
            endGrid(2);
            sub("Editar controles");
            link("edit", "Mudar posição e tamanho dos botões", v -> host.editTouch());
            View sp = new View(ctx); list.addView(sp, new LinearLayout.LayoutParams(1, px(10)));
            sub("Retorno tátil");
            cell("hap", "Vibrar ao tocar", prefs.getBoolean("tc_haptic", true), true, 1, v -> {
                prefs.edit().putBoolean("tc_haptic", !prefs.getBoolean("tc_haptic", true)).apply(); host.changed("tc_haptic");
            });
            endGrid(1);
        } else if (key.equals("gfx")) {
            sub("Limite de FPS");
            int f = prefs.getInt("fps_lim", 120);
            int[] fv = { 24, 30, 60, 120, 0 }; String[] fn = { "24 cinema", "30", "60", "120", "Sem limite" };
            for (int i = 0; i < fv.length; i++) {
                final int v0 = fv[i];
                cell("fps" + v0, fn[i], f == v0, true, 2, v -> { prefs.edit().putInt("fps_lim", v0).apply(); host.changed("fps_lim"); });
            }
            endGrid(2);
            sub("Realce na sombra");
            int k = prefs.getInt("sombra", 0);
            String[] kn = { "Desligado", "Leve", "Forte" };
            for (int i = 0; i < 3; i++) {
                final int v0 = i;
                cell("sombra" + i, kn[i], k == i, true, 2, v -> { prefs.edit().putInt("sombra", v0).apply(); host.changed("sombra"); });
            }
            endGrid(2);
            sub("Filtro de cor");
            note("Em breve", C_GRAY, 36);
        } else if (key.equals("drv")) {
            /* drivers importados: chave liga/desliga (só um ligado; nenhum = do sistema),
               lixeira para desvincular e + para importar */
            sub("Drivers importados");
            note("Todos desligados: driver do sistema. Vale ao reabrir o jogo.", C_GRAY, 30);
            Drivers.Info act = Drivers.active(ctx);
            for (Drivers.Info d : Drivers.list(ctx)) driverRow(d, act != null && act.id.equals(d.id));
            link("drvadd", "+  Importar driver", v -> host.extra("driver_import"));
            View sp = new View(ctx); list.addView(sp, new LinearLayout.LayoutParams(1, px(12)));
        } else if (key.equals("extras")) {
            link("upd", "Procurar atualização", v -> host.extra("update"));
            link("bug", "Enviar logs e reportar um bug", v -> host.extra("bug"));
            link("cred", "Créditos", v -> host.extra("credits"));
            View sp = new View(ctx); list.addView(sp, new LinearLayout.LayoutParams(1, px(12)));
        } else if (key.equals("adv")) {
            sub("Medir uso do processador");
            boolean pr = prefs.getBoolean("prof", false);
            cell("prof", pr ? "Ligado" : "Desligado", pr, true, 1, v -> prefs.edit().putBoolean("prof", !prefs.getBoolean("prof", false)).apply());
            endGrid(1);
            note("vale ao reabrir o jogo", C_GRAY, 30);
            sub("Ritmo estável dos quadros");
            boolean pc = prefs.getBoolean("pacing", false);
            cell("pacing", pc ? "Ligado" : "Desligado", pc, true, 1, v -> prefs.edit().putBoolean("pacing", !prefs.getBoolean("pacing", false)).apply());
            endGrid(1);
            note("vale ao reabrir o jogo", C_GRAY, 30);
            sub("DXVK assíncrono (gplasync)");
            boolean as = prefs.getBoolean("dxvk_async", true);
            cell("dxvk_async", as ? "Ligado" : "Desligado", as, true, 1, v -> prefs.edit().putBoolean("dxvk_async", !prefs.getBoolean("dxvk_async", true)).apply());
            endGrid(1);
            note("menos engasgos com efeitos novos; vale ao reabrir o jogo", C_GRAY, 30);
            sub("Liberar todas as pistas e eventos");
            boolean ul = prefs.getBoolean("liberar_tudo", false);
            cell("liberar_tudo", ul ? "Ligado" : "Desligado", ul, true, 1, v -> prefs.edit().putBoolean("liberar_tudo", !prefs.getBoolean("liberar_tudo", false)).apply());
            endGrid(1);
            note("para montar a pasta de efeitos; seu save não muda; vale ao reabrir o jogo", C_GRAY, 30);
        }
    }

    private TextView text(String t, int size, int color, boolean bold) {
        TextView v = new TextView(ctx);
        v.setText(t);
        v.setTextColor(color);
        v.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, size * s);
        v.setTypeface(Typeface.create(bold ? "sans-serif" : "sans-serif-medium", bold ? Typeface.BOLD : Typeface.NORMAL));
        v.setShadowLayer(3 * s, 3 * s, 3 * s, Color.argb(200, 0, 0, 0));
        v.setIncludeFontPadding(false);
        return v;
    }

    /* ---------- foco ---------- */
    private void focus(int i, boolean scrollTo) {
        if (nav.isEmpty()) return;
        if (i < 0) i = nav.size() - 1;
        if (i >= nav.size()) i = 0;
        sel = i;
        for (int j = 0; j < nav.size(); j++) mark(nav.get(j), j == i);
        Object tag = nav.get(i).getTag();
        if (tag != null) focusKey = tag.toString();
        if (scrollTo) ensureVisible(nav.get(i));
    }

    private void mark(View v, boolean on) {
        boolean head = v instanceof LinearLayout && ((LinearLayout) v).getChildCount() > 0
            && ((LinearLayout) v).getChildAt(0) instanceof TextView && "❯".contentEquals(((TextView) ((LinearLayout) v).getChildAt(0)).getText());
        if (head) {
            ((LinearLayout) v).getChildAt(0).setVisibility(on ? View.VISIBLE : View.INVISIBLE);
            v.setBackground(on && strip != null ? new StripDrawable(strip) : null);
        } else if (on) {
            GradientDrawable g = new GradientDrawable();
            g.setCornerRadius(px(14));
            g.setColor(Color.argb(60, 240, 228, 206));
            g.setStroke(Math.max(2, px(3)), C_AMBER);
            v.setBackground(g);
        } else v.setBackground(null);
    }

    private void ensureVisible(View v) {
        scroll.post(() -> {
            int top = 0; View p = v;
            while (p != null && p != list) { top += p.getTop(); p = (View) p.getParent(); }
            int bot = top + v.getHeight(), sy = scroll.getScrollY(), h = scroll.getHeight();
            if (top < sy + px(20)) scroll.smoothScrollTo(0, Math.max(0, top - px(20)));
            else if (bot > sy + h - px(20)) scroll.smoothScrollTo(0, bot - h + px(20));
        });
    }

    void step(int d) { focus(sel + d, true); }

    /* teclas do controle com o menu aberto; true = tratada */
    boolean key(int k, boolean down, int rep) {
        if (k == KeyEvent.KEYCODE_BUTTON_B) {
            if (down && rep == 0) {
                if (open != null) { focusKey = headerOf(open); open = null; rebuild(); }
                else host.close();
            }
            return true;
        }
        if (k == KeyEvent.KEYCODE_BUTTON_A || k == KeyEvent.KEYCODE_BUTTON_START || k == KeyEvent.KEYCODE_DPAD_CENTER || k == KeyEvent.KEYCODE_ENTER) {
            if (down && rep == 0 && sel < nav.size()) nav.get(sel).performClick();
            return true;
        }
        if (k == KeyEvent.KEYCODE_DPAD_UP || k == KeyEvent.KEYCODE_DPAD_LEFT) { if (down) step(-1); return true; }
        if (k == KeyEvent.KEYCODE_DPAD_DOWN || k == KeyEvent.KEYCODE_DPAD_RIGHT) { if (down) step(1); return true; }
        return true;
    }

    private static String headerOf(String key) {
        switch (key) {
            case "painel": return "Painel de desempenho";
            case "ctrl": return "Controles";
            case "gfx": return "Gráficos";
            case "drv": return "Driver";
            case "extras": return "Extras";
            default: return "Avançado";
        }
    }

    /* faixa de pneu: escala pela altura, presa à esquerda, cortada na largura */
    private static final class StripDrawable extends Drawable {
        private final Bitmap b; private final Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        StripDrawable(Bitmap b) { this.b = b; }
        @Override public void draw(Canvas c) {
            android.graphics.Rect r = getBounds();
            float k = r.height() / (float) b.getHeight();
            c.drawBitmap(b, null, new RectF(r.left, r.top, r.left + b.getWidth() * k, r.bottom), p);
        }
        @Override public void setAlpha(int a) { p.setAlpha(a); }
        @Override public void setColorFilter(android.graphics.ColorFilter f) { p.setColorFilter(f); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
    }

    /* interruptor desenhado (verde ligado, marrom desligado) */
    private final class Switch extends View {
        private final boolean on, en;
        private final Paint pt = new Paint(Paint.ANTI_ALIAS_FLAG);
        Switch(Context c, boolean on, boolean en) { super(c); this.on = on; this.en = en; }
        @Override protected void onDraw(Canvas c) {
            float w = px(104), h = px(56), x = 0, y = (getHeight() - h) / 2f;
            pt.setStyle(Paint.Style.FILL);
            pt.setColor(Color.argb(110, 0, 0, 0));
            c.drawRoundRect(x + px(2), y + px(4), x + w + px(2), y + h + px(4), h / 2, h / 2, pt);
            pt.setColor(!en ? Color.rgb(70, 64, 58) : on ? C_ON : C_OFF);
            c.drawRoundRect(x, y, x + w, y + h, h / 2, h / 2, pt);
            pt.setStyle(Paint.Style.STROKE); pt.setStrokeWidth(Math.max(1, px(2))); pt.setColor(Color.rgb(30, 22, 16));
            c.drawRoundRect(x, y, x + w, y + h, h / 2, h / 2, pt);
            pt.setStyle(Paint.Style.FILL);
            float r = h / 2 - px(5), cx = on ? x + w - h / 2 : x + h / 2, cy = y + h / 2;
            pt.setColor(Color.argb(90, 0, 0, 0)); c.drawCircle(cx + px(1), cy + px(3), r, pt);
            pt.setColor(en ? Color.rgb(250, 248, 242) : Color.rgb(150, 145, 138)); c.drawCircle(cx, cy, r, pt);
        }
    }
}
