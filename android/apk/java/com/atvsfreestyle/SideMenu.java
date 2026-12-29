package com.atvsfreestyle;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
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

/* Menu lateral (visual da 0.47): fundo de lama, título numa linha com as cores
   do logotipo do jogo, faixa de pneu no item escolhido e seções que abrem e
   fecham, uma por vez. Tudo tem uma linha de explicação e nada passa da borda
   da terra (EDGE). As medidas são de uma tela de 1220 px de altura.
   Controle: ▲▼ muda de linha e fica na mesma coluna; ▶ no título abre a seção
   e entra nela, nas opções vai para a coluna da direita; ◀ vai para a esquerda,
   depois para o título, e no título fecha a seção; LB e RB pulam de seção em
   seção; A escolhe; B fecha a seção e depois o menu. */
final class SideMenu {
    interface Host {
        void close();
        void quit();
        void photo();                 /* modo foto (só aparece durante a corrida) */
        void editTouch();
        void changed(String key);     /* uma opção mudou: a atividade aplica na hora */
        void extra(String what);      /* update, bug, credits, driver_import */
        void section(String key);     /* seção aberta agora, ou null */
        void confirm(String title, String msg, String yes, String no, Runnable r);
        void restart();
    }

    static final int C_CREAM = Color.rgb(240, 228, 206), C_AMBER = Color.rgb(236, 184, 104);
    static final int C_ON = Color.rgb(95, 203, 58), C_OFF = Color.rgb(92, 82, 72);
    private static final int C_HDESC = Color.rgb(214, 200, 178), C_DESC = Color.rgb(201, 186, 163);
    private static final int X = 110;      /* afasta tudo da câmera frontal, que fica na borda esquerda */
    private static final int EDGE = 862;   /* a terra é mais estreita em 865 px */

    private final Context ctx;
    private final SharedPreferences prefs;
    private final Host host;
    private final float s;                 /* escala: altura da tela / 1220 */
    final FrameLayout root;
    private final ScrollView scroll;
    private final LinearLayout list;
    private final Bitmap strip;
    private final int bgW;
    /* linhas por onde o foco anda; cada linha tem uma ou mais colunas */
    private final ArrayList<ArrayList<View>> nav = new ArrayList<>();
    private int row, col, wantCol;
    private String open;                    /* seção aberta, ou null */
    private String focusKey = "ctrl";  /* para manter o foco ao reconstruir */

    /* nome, chave da linha (SAIR = ação direta; as outras são seções) e explicação */
    private static final String SAIR = "sair";
    private static String[][] rows() { return new String[][] {
        { Lang.s("Controles", "Controls"), "ctrl", Lang.s("Botões na tela: estilo, posição e vibração", "Button style, position and vibration") },
        { Lang.s("Painel de desempenho", "Performance overlay"), "painel", Lang.s("Medidor de FPS, temperatura e consumo", "FPS, temperature and power meter") },
        { Lang.s("Gráficos", "Graphics"), "gfx", Lang.s("Limite de FPS, nitidez e sombra", "FPS limit, sharpness and shadow") },
        { "Driver", "drv", Lang.s("Troca o driver da placa de vídeo", "Changes the graphics card driver") },
        { Lang.s("Localização", "Localization"), "loc", Lang.s("Idioma, tradução, legendas e dublagem", "Language of the app and the game") },
        { Lang.s("Avançado", "Advanced"), "adv", Lang.s("Ajustes técnicos e testes", "Technical settings and tests") },
        { "Extras", "extras", Lang.s("Atualização, relato de erros e créditos", "Updates, bug reports and credits") },
        { Lang.s("Sair do jogo", "Quit game"), SAIR, Lang.s("Fecha o jogo; a corrida atual é perdida", "Closes the game; the current race is lost") } }; }

    SideMenu(Context c, SharedPreferences p, int screenH, Host h) {
        ctx = c; prefs = p; host = h;
        s = screenH / 1220f;
        strip = bmp("menu_strip");
        root = new FrameLayout(c);
        root.setClickable(true);   /* toques no menu não chegam ao jogo */
        Bitmap bg = bmp("menu_bg");
        bgW = (bg != null ? (int) (bg.getWidth() * s) : px(1016)) + px(X * 1.16f);   /* a terra alarga junto e o limite EDGE continua valendo */
        ImageView iv = new ImageView(c);
        iv.setImageBitmap(bg);
        iv.setScaleType(ImageView.ScaleType.FIT_XY);
        root.addView(iv, new FrameLayout.LayoutParams(bgW, ViewGroup.LayoutParams.MATCH_PARENT));
        scroll = new ScrollView(c);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.setOverScrollMode(View.OVER_SCROLL_NEVER);
        list = new LinearLayout(c);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding(0, 0, 0, px(30));
        scroll.addView(list, new ScrollView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(scroll, new FrameLayout.LayoutParams(bgW, ViewGroup.LayoutParams.MATCH_PARENT));
        rebuild();
    }

    int width() { return bgW; }
    int px(float v) { return Math.round(v * s); }

    private Bitmap bmp(String name) { return bmp(ctx, name); }
    static Bitmap bmp(Context ctx, String name) {
        int id = ctx.getResources().getIdentifier(name, "drawable", ctx.getPackageName());
        if (id == 0) return null;
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inScaled = false;
        return BitmapFactory.decodeResource(ctx.getResources(), id, o);
    }

    /* ---------- ao abrir ---------- */
    private boolean race;                   /* há corrida para fotografar */
    private static final String FOTO = "foto";
    void onOpen(boolean race) {
        this.race = race;
        /* na corrida o menu abre com a câmera escolhida: Select e A já entram no modo foto */
        open = null; focusKey = race ? FOTO : "ctrl";
        rebuild();
        scroll.scrollTo(0, 0);
    }
    void refresh() { rebuild(); }

    private void setOpen(String key) {
        open = key;
        rebuild();
        host.section(key);
        /* a seção aberta sobe até o título dela ficar no alto da tela */
        if (key != null) {
            View h = byTag(key);
            if (h != null) scroll.post(() -> scroll.smoothScrollTo(0, Math.max(0, h.getTop() - px(20))));
        }
    }
    private View byTag(String t) {
        for (ArrayList<View> r : nav) for (View v : r) if (t.equals(v.getTag())) return v;
        return null;
    }

    /* ---------- construção ---------- */
    private void rebuild() {
        list.removeAllViews();
        nav.clear();
        Bitmap tb = bmp("menu_title");
        if (tb != null) {
            ImageView t = new ImageView(ctx);
            t.setImageBitmap(tb);
            t.setScaleType(ImageView.ScaleType.FIT_XY);
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(px(tb.getWidth()), px(tb.getHeight()));
            lp.leftMargin = px(X + 30); lp.topMargin = px(20); lp.bottomMargin = px(14);
            LinearLayout top = new LinearLayout(ctx);
            top.setOrientation(LinearLayout.HORIZONTAL);
            top.addView(t, lp);
            if (race) {   /* vão entre o título e a borda da terra: não empurra nenhuma linha */
                View p = new Photo(ctx);
                p.setTag(FOTO); p.setClickable(true); p.setContentDescription(Lang.s("Modo foto", "Photo mode"));
                p.setOnClickListener(v -> host.photo());
                int h = px(20) + px(tb.getHeight()) + px(14);
                LinearLayout.LayoutParams pl = new LinearLayout.LayoutParams(px(112), h);
                pl.leftMargin = px(4);
                top.addView(p, pl);
                addRow(p);
            }
            list.addView(top);
        }
        for (String[] r : rows()) {
            header(r[0], r[1], r[2]);
            if (r[1].equals(open)) section(r[1]);
        }
        int fr = 0, fc = 0;
        for (int i = 0; i < nav.size(); i++) for (int j = 0; j < nav.get(i).size(); j++)
            if (focusKey.equals(nav.get(i).get(j).getTag())) { fr = i; fc = j; }
        focus(fr, fc, false);
    }
    private void addRow(View v) { ArrayList<View> r = new ArrayList<>(); r.add(v); nav.add(r); }

    private void header(String label, String id, String desc) {
        final String key = id.equals(SAIR) ? null : id;
        LinearLayout h = new LinearLayout(ctx);
        h.setOrientation(LinearLayout.HORIZONTAL);
        h.setGravity(Gravity.CENTER_VERTICAL);
        h.setTag(id);
        TextView mark = text("❯", 60, C_CREAM, true);
        mark.setVisibility(View.INVISIBLE);
        h.addView(mark, new LinearLayout.LayoutParams(px(58), ViewGroup.LayoutParams.WRAP_CONTENT));
        LinearLayout t = new LinearLayout(ctx);
        t.setOrientation(LinearLayout.VERTICAL);
        int max = (key != null ? 735 : EDGE) - 78;
        t.addView(fit(text(label, 60, C_CREAM, true), 60, max));
        TextView d = fit(text(desc, 34, C_HDESC, false), 34, EDGE - 78 - (key != null ? 72 : 0));
        d.setPadding(0, px(4), 0, 0);
        t.addView(d);
        h.addView(t, new LinearLayout.LayoutParams(px((key != null ? 750 : EDGE) - 78), ViewGroup.LayoutParams.WRAP_CONTENT));
        if (key != null) h.addView(new Arrow(ctx, key.equals(open)), new LinearLayout.LayoutParams(px(50), px(50)));
        h.setPadding(px(X + 20), 0, 0, 0);
        h.setClickable(true);
        h.setOnClickListener(v -> {
            focusKey = id;
            if (key == null) {
                host.confirm(Lang.s("Sair do jogo?", "Quit the game?"), Lang.s("Você quer mesmo sair? A corrida em andamento é perdida.", "Do you really want to quit? The current race is lost."), Lang.s("Sim", "Yes"), Lang.s("Não", "No"), host::quit);
                return;
            }
            setOpen(key.equals(open) ? null : key);
        });
        list.addView(h, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, px(130)));
        addRow(h);
    }

    private void sub(String t) {
        TextView v = fit(text(t, 42, C_AMBER, true), 42, EDGE - 90);
        v.setPadding(px(X + 90), px(4), 0, px(8));
        list.addView(v);
    }
    private void note(String t) {
        TextView v = text(t, 34, C_DESC, false);
        v.setPadding(px(X + 93), 0, 0, px(10));
        v.setLineSpacing(px(4), 1);
        list.addView(v, new LinearLayout.LayoutParams(px(X + EDGE), ViewGroup.LayoutParams.WRAP_CONTENT));
    }
    private void gap(int h) { list.addView(new View(ctx), new LinearLayout.LayoutParams(1, px(h))); }

    /* uma opção com o interruptor logo ao lado do nome */
    private final class Opt {
        final String id, label; final boolean on; final int min; final View.OnClickListener l; String desc; View art; boolean title;
        Opt(String id, String label, int min, boolean on, View.OnClickListener l) { this.id = id; this.label = label; this.min = min; this.on = on; this.l = l; }
        Opt desc(String d) { desc = d; return this; }
        Opt art(View a) { art = a; return this; }
    }
    private void row(Opt... os) {
        LinearLayout r = new LinearLayout(ctx);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setPadding(px(X + 80), 0, 0, 0);
        ArrayList<View> cols = new ArrayList<>();
        float used = 80;
        for (Opt o : os) {
            LinearLayout c = new LinearLayout(ctx);
            c.setOrientation(LinearLayout.HORIZONTAL);
            c.setGravity(Gravity.CENTER_VERTICAL);
            c.setPadding(px(13), 0, px(12), 0);
            c.setTag(o.id);
            TextView t = o.title ? text(o.label, 42, C_AMBER, true) : text(o.label, 45, C_CREAM, false);
            t.setMinWidth(px(o.min));
            c.addView(t);
            LinearLayout.LayoutParams sl = new LinearLayout.LayoutParams(px(110), px(66));
            sl.leftMargin = px(22);
            c.addView(new Switch(ctx, o.on), sl);
            if (o.desc != null) {
                float w = 13 + Math.max(o.min, t.getPaint().measureText(o.label) / s) + 22 + 110 + 20 + 14;
                TextView d = fit(text(o.desc, 34, C_DESC, false), 34, EDGE - 80 - w);
                d.setPadding(px(20), 0, 0, 0);
                c.addView(d);
            }
            if (o.art != null) {
                LinearLayout.LayoutParams al = new LinearLayout.LayoutParams(px(o.art instanceof FlagView ? 87 : o.art instanceof Art && ((Art) o.art).kind == 2 ? 396 : 280), px(o.art instanceof FlagView ? 58 : 66));
                al.leftMargin = px(20);
                c.addView(o.art, al);
            }
            c.setClickable(true);
            c.setOnClickListener(v -> { focusKey = o.id; o.l.onClick(v); rebuild(); });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT);
            if (!cols.isEmpty()) lp.leftMargin = px(44);
            r.addView(c, lp);
            cols.add(c);
        }
        /* letra do sistema mais larga que a Roboto: encolhe a linha para caber na terra */
        r.measure(0, 0);
        float w = r.getMeasuredWidth() / s - X;
        if (w > EDGE) {
            float k = (EDGE - 80) / (w - 80);
            for (View v : cols) for (int i = 0; i < ((LinearLayout) v).getChildCount(); i++) {
                View q = ((LinearLayout) v).getChildAt(i);
                if (q instanceof TextView) { TextView t = (TextView) q; t.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, t.getTextSize() * k * 0.97f); t.setMinWidth(0); }
            }
        }
        list.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, px(88)));
        nav.add(cols);
    }

    /* linha de um driver: nome (rola se for comprido), interruptor e lixeira */
    private void driverRow(Drivers.Info d, boolean on) {
        LinearLayout r = new LinearLayout(ctx);
        r.setOrientation(LinearLayout.HORIZONTAL);
        r.setPadding(px(X + 80), 0, 0, 0);
        LinearLayout sw = new LinearLayout(ctx);
        sw.setGravity(Gravity.CENTER_VERTICAL);
        sw.setPadding(px(13), 0, px(12), 0);
        sw.setTag("drv:" + d.id);
        TextView n = text(Drivers.label(d), 45, C_CREAM, false);
        n.setSingleLine(true);
        n.setMaxWidth(px(EDGE - 80 - 13 - 22 - 110 - 12 - 8 - 86));
        n.setEllipsize(android.text.TextUtils.TruncateAt.MARQUEE);
        n.setMarqueeRepeatLimit(-1);
        n.setHorizontallyScrolling(true);
        n.setSelected(true);
        sw.addView(n);
        LinearLayout.LayoutParams sl = new LinearLayout.LayoutParams(px(110), px(66));
        sl.leftMargin = px(22);
        sw.addView(new Switch(ctx, on), sl);
        sw.setClickable(true);
        sw.setOnClickListener(v -> { focusKey = "drv:" + d.id; Drivers.setActive(ctx, on ? null : d.id); host.changed("driver"); rebuild(); });
        r.addView(sw, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.MATCH_PARENT));
        View t = new Trash(ctx);
        t.setTag("drvdel:" + d.id);
        t.setClickable(true);
        t.setOnClickListener(v -> {
            focusKey = "drvdel:" + d.id;
            host.confirm(Lang.s("Remover driver?", "Remove driver?"), Drivers.label(d) + Lang.s(" sai do app. O arquivo .zip original não é apagado.", " will be removed from the app. The original .zip file is not deleted."), Lang.s("Sim", "Yes"), Lang.s("Não", "No"),
                () -> { Drivers.remove(ctx, d.id); focusKey = "drv"; host.changed("driver"); rebuild(); });
        });
        LinearLayout.LayoutParams tl = new LinearLayout.LayoutParams(px(86), ViewGroup.LayoutParams.MATCH_PARENT);
        tl.leftMargin = px(8);
        r.addView(t, tl);
        list.addView(r, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, px(88)));
        ArrayList<View> cols = new ArrayList<>(); cols.add(sw); cols.add(t);
        nav.add(cols);
    }

    private void link(String id, String t, String desc, View.OnClickListener l) {
        LinearLayout v = new LinearLayout(ctx);
        v.setOrientation(LinearLayout.VERTICAL);
        v.setPadding(px(13), px(8), px(16), px(10));
        v.setTag(id);
        v.addView(fit(text(t + "  ›", 42, C_CREAM, false), 42, EDGE - 110));
        TextView d = fit(text(desc, 34, C_DESC, false), 34, EDGE - 110);
        d.setPadding(0, px(6), 0, 0);
        v.addView(d);
        v.setClickable(true);
        v.setOnClickListener(x -> { focusKey = id; focusTag(id); l.onClick(x); });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = px(X + 80); lp.bottomMargin = px(8);
        list.addView(v, lp);
        addRow(v);
    }
    private void button(String id, String t, View.OnClickListener l) {
        FrameLayout f = new FrameLayout(ctx);
        f.setPadding(px(6), px(6), px(6), px(6));
        f.setTag(id);
        TextView v = text(t, 44, Color.rgb(20, 33, 13), true);
        v.setShadowLayer(0, 0, 0, 0);
        v.setPadding(px(34), px(14), px(34), px(14));
        GradientDrawable g = new GradientDrawable(); g.setColor(C_ON); g.setCornerRadius(px(14));
        v.setBackground(g);
        f.addView(v);
        f.setClickable(true);
        f.setOnClickListener(x -> { focusTag(id); l.onClick(x); });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = px(X + 84); lp.topMargin = px(4); lp.bottomMargin = px(8);
        list.addView(f, lp);
        addRow(f);
    }

    private Opt choice(String id, String label, int min, String key, int val, int cur) {
        return new Opt(id, label, min, cur == val, v -> { prefs.edit().putInt(key, val).apply(); host.changed(key); });
    }
    /* original, suave ou sem o efeito */
    private void fx3(String key, String last) {
        int v = prefs.getInt(key, 0);
        row(choice(key + "0", "Original", 200, key, 0, v), choice(key + "1", Lang.s("Suave", "Soft"), 0, key, 1, v));
        row(choice(key + "2", last, 200, key, 2, v));
        gap(12);
    }
    private void toggle(String key, boolean def, String label) {
        boolean on = prefs.getBoolean(key, def);
        row(new Opt(key, label != null ? label : on ? Lang.s("Ligado", "On") : Lang.s("Desligado", "Off"), 0, on, v -> {
            prefs.edit().putBoolean(key, !prefs.getBoolean(key, def)).apply(); host.changed(key); }));
        gap(12);
    }

    /* subtítulo com o interruptor na mesma linha; a explicação vem embaixo */
    private void subToggle(String t, String key, boolean def) {
        Opt o = new Opt(key, t, 0, prefs.getBoolean(key, def), v -> {
            prefs.edit().putBoolean(key, !prefs.getBoolean(key, def)).apply(); host.changed(key); });
        o.title = true;
        row(o);
    }

    /* o que o jogo desenha e o que a tela recebe, lidos do que está rodando */
    private int gameW, gameH, scrW, scrH;
    void setRes(int gw, int gh, int sw, int sh) { gameW = gw; gameH = gh; scrW = sw; scrH = sh; }
    static String resText(int gw, int gh, int sw, int sh, boolean on) {
        if (gw <= 0 || sw <= 0) return Lang.s("Jogo desenha: aguardando o jogo abrir", "Game renders: waiting for the game to open");
        return Lang.s("Jogo desenha: ", "Game renders: ") + gw + "×" + gh + Lang.s("\nTela recebe: ", "\nScreen gets: ") + sw + "×" + sh
            + (gh >= sh ? on ? Lang.s(" (SGSR 1 sem efeito)", " (SGSR 1 has no effect)") : "" : on ? Lang.s(" (com SGSR 1)", " (with SGSR 1)") : Lang.s(" (ampliação simples)", " (simple upscaling)"));
    }

    private void section(String key) {
        switch (key) {
            case "painel": {
                sub(Lang.s("O que mostrar", "What to show"));
                String[] n = { "GPU", "CPU", "RAM", "PWR", Lang.s("CPU °C", "CPU °F"), Lang.s("BAT °C", "BAT °F"), "FPS", "1% low", "Frame Time", "RES" },
                    d = { Lang.s("uso da placa de vídeo", "graphics card usage"), Lang.s("uso do processador", "processor usage"), Lang.s("memória ocupada", "memory in use"), Lang.s("consumo em watts", "power draw in watts"), Lang.s("calor do processador", "processor temperature"), Lang.s("calor da bateria", "battery temperature"), Lang.s("quadros por segundo", "frames per second"), Lang.s("FPS nos piores momentos", "FPS at the worst moments"), Lang.s("tempo de cada quadro", "time of each frame"), Lang.s("resolução do jogo e da tela", "game and screen resolution") };
                int[] b = { 0, 1, 2, 3, 4, 5, 6, 9, 7, 8 };   /* bit de cada item em hud_mask */
                int m = prefs.getInt("hud_mask", 0);
                for (int i = 0; i < n.length; i++) {
                    final int bit = 1 << b[i];
                    row(new Opt("hud" + b[i], n[i], 246, (m & bit) != 0, v -> {
                        prefs.edit().putInt("hud_mask", prefs.getInt("hud_mask", 0) ^ bit).apply(); host.changed("hud"); }).desc(d[i]));
                }
                gap(12);
                sub(Lang.s("Formato", "Layout"));
                note(Lang.s("Linha: medidor deitado. Coluna: medidor em pé.", "Row: horizontal overlay. Column: vertical overlay."));
                boolean c = prefs.getBoolean("hud_col", false);
                row(new Opt("hudlin", Lang.s("Linha", "Row"), 0, !c, v -> { prefs.edit().putBoolean("hud_col", false).apply(); host.changed("hud"); }),
                    new Opt("hudcol", Lang.s("Coluna", "Column"), 0, c, v -> { prefs.edit().putBoolean("hud_col", true).apply(); host.changed("hud"); }));
                gap(12);
                sub(Lang.s("Emoji de temperatura", "Temperature emoji"));
                note(Lang.s("Mostra o quanto o celular está quente.", "Shows how hot your phone is."));
                note(Lang.s("🥶 menos de 30°   🙂 30° a 37°   😥 37° a 40°", "🥶 below 86°F   🙂 86° to 99°F   😥 99° to 104°F"));
                note(Lang.s("🥵 40° a 43°   🔥 acima de 43°", "🥵 104° to 109°F   🔥 above 109°F"));
                int e = prefs.getInt("heat_pos", HeatView.PADRAO);
                String[] en = { Lang.s("Desligado", "Off"), Lang.s("Topo esquerdo", "Top left"), Lang.s("Topo centro", "Top center"), Lang.s("Topo direito", "Top right"), Lang.s("Baixo esquerdo", "Bottom left"), Lang.s("Baixo centro", "Bottom center"), Lang.s("Baixo direito", "Bottom right") };
                for (int i = 0; i < en.length; i++) row(choice("heat" + i, en[i], 320, "heat_pos", i, e));
                gap(12);
                break; }
            case "ctrl": {
                sub(Lang.s("Controles de toque", "Touch controls"));
                note(Lang.s("Botões na tela. Somem quando você usa um controle.", "On-screen buttons. They hide when you use a controller."));
                toggle("tc_on", true, Lang.s("Mostrar na tela", "Show on screen"));
                sub(Lang.s("Estilo dos botões", "Button style"));
                note(Lang.s("Desenho dos botões na tela e nos menus do jogo.", "How buttons look on screen and in the game menus."));
                String cur = prefs.getString("pad_style", "auto");
                String[] v0 = { "xbox", "ps", "pc", "auto" }, n = { "XBX", "PS", "PC", "AUTO" };
                for (int i = 0; i < 4; i++) {
                    final String val = v0[i];
                    Opt o = new Opt("pad" + val, n[i], 120, cur.equals(val), v -> { prefs.edit().putString("pad_style", val).apply(); host.changed("pad_style"); });
                    row(i < 3 ? o.art(new Art(ctx, i)) : o.desc(Lang.s("pelo controle conectado; sem controle, PC", "follows your controller; PC without one")));
                }
                gap(12);
                sub(Lang.s("Editar controles", "Edit controls"));
                link("edit", Lang.s("Mudar posição e tamanho", "Change position and size"), Lang.s("Arraste cada botão para onde quiser na tela.", "Drag each button wherever you want on the screen."), v -> host.editTouch());
                sub(Lang.s("Retorno tátil", "Haptic feedback"));
                note(Lang.s("Vibração curta a cada toque nos botões.", "A short vibration each time you touch a button."));
                toggle("tc_haptic", true, Lang.s("Vibrar ao tocar", "Vibrate on touch"));
                break; }
            case "gfx": {
                sub(Lang.s("Limite de FPS", "FPS limit"));
                note(Lang.s("24 tem ar de cinema. 30 e 40 esquentam menos o celular. 120 é o mais fluido. Sem limite vai ao máximo. Os menus do jogo ficam em até 60.", "24 feels like cinema. 30 and 40 keep the phone cooler. 120 is the smoothest. Unlimited goes as high as it can. The game menus stay at up to 60."));
                int f = prefs.getInt("fps_lim", 60);
                row(choice("fps24", "24 FPS", 146, "fps_lim", 24, f), choice("fps60", "60 FPS", 172, "fps_lim", 60, f));
                row(choice("fps30", "30 FPS", 146, "fps_lim", 30, f), choice("fps120", "120 FPS", 172, "fps_lim", 120, f));
                row(choice("fps40", "40 FPS", 146, "fps_lim", 40, f), choice("fps0", Lang.s("Sem limite", "Unlimited"), 172, "fps_lim", 0, f));
                gap(12);
                sub(Lang.s("Realce na sombra", "Shadow boost"));
                note(Lang.s("Clareia o piloto e o quadriciclo quando estão contra o sol.", "Brightens the rider and the ATV when they are against the sun."));
                int k = prefs.getInt("sombra", 0);
                row(choice("sombra0", Lang.s("Desligado", "Off"), 200, "sombra", 0, k), choice("sombra1", Lang.s("Leve", "Light"), 0, "sombra", 1, k));
                row(choice("sombra2", Lang.s("Forte", "Strong"), 200, "sombra", 2, k));
                gap(12);
                sub(Lang.s("Cor da imagem", "Image color"));
                note(Lang.s("O jogo original tem um filtro amarelado em todas as pistas. Suave tira metade, Neutro tira tudo. O brilho não muda.", "The original game has a yellowish filter on every track. Soft removes half of it, Neutral removes all of it. Brightness stays the same."));
                fx3("fx_cor", Lang.s("Neutro", "Neutral"));
                sub(Lang.s("Bloom (brilho das luzes)", "Bloom (light glow)"));
                note(Lang.s("O clarão em volta do céu e das partes claras.", "The glow around the sky and bright areas."));
                fx3("fx_bloom", Lang.s("Desligado", "Off"));
                sub(Lang.s("Desfoque de movimento", "Motion blur"));
                note(Lang.s("O borrão da velocidade, mais forte no nitro.", "The speed blur, stronger with nitro."));
                fx3("fx_desfoque", Lang.s("Desligado", "Off"));
                sub(Lang.s("Imagem mais nítida (SGSR 1)", "Sharper image (SGSR 1)"));
                note(Lang.s("Amplia a imagem até a tela com contornos mais nítidos. Usa um pouco mais da placa de vídeo.", "Upscales the image to the screen with sharper edges. Uses the graphics card a little more."));
                toggle("sgsr", false, null);
                note(resText(gameW, gameH, scrW, scrH, prefs.getBoolean("sgsr", false)));
                gap(12);
                break; }
            case "drv": {
                sub(Lang.s("Drivers importados", "Imported drivers"));
                note(Lang.s("Todos desligados: usa o driver do celular.\nSó um pode ficar ligado.", "All off: uses your phone's own driver.\nOnly one can be on."));
                Drivers.Info act = Drivers.active(ctx);
                for (Drivers.Info d : Drivers.list(ctx)) driverRow(d, act != null && act.id.equals(d.id));
                gap(12);
                link("drvadd", Lang.s("+  Importar driver", "+  Import driver"), Lang.s("Escolha o arquivo .zip do driver no celular.", "Choose the driver .zip file on your phone."), v -> host.extra("driver_import"));
                sub(Lang.s("Aplicar o driver", "Apply the driver"));
                note(Lang.s("O driver só troca quando o jogo abre. Toque para reabrir agora, ou jogue e ele vale na próxima vez.", "The driver only changes when the game opens. Tap to reopen now, or keep playing and it applies next time."));
                button("reabrir", Lang.s("Reabrir agora", "Reopen now"), v -> host.confirm(Lang.s("Reiniciar?", "Restart?"), Lang.s("O jogo fecha e abre de novo com o driver escolhido. A corrida em andamento é perdida.", "The game closes and opens again with the chosen driver. The current race is lost."), Lang.s("Sim", "Yes"), Lang.s("Não", "No"), host::restart));
                note(Lang.s("A corrida em andamento é perdida.", "The current race is lost."));
                break; }
            case "loc":
                sub(Lang.s("Idioma do aplicativo", "App language"));
                note(Lang.s("Muda os textos do aplicativo. Em inglês, o jogo volta ao idioma original.", "Changes the app text. In Portuguese, the game is also translated and dubbed. The current screen may need to be reopened."));
                row(new Opt("lang_pt", "Português", 220, !Lang.en, v -> { Lang.set(prefs, false); host.changed(Lang.KEY); }).art(new FlagView(ctx, false)));
                row(new Opt("lang_en", "English", 220, Lang.en, v -> { Lang.set(prefs, true); host.changed(Lang.KEY); }).art(new FlagView(ctx, true)));
                gap(12);
                if (!Lang.en) {   /* em inglês o jogo fica no original e estas opções somem (Lang) */
                    subToggle("Tradução", "textos_pt", true);
                    note("Menus, dicas e mensagens do jogo em português do Brasil.");
                    gap(12);
                    subToggle("Legendas em vídeos", "legenda_video", false);
                    note("Texto e fundo cinza nos vídeos com narração. Desligado, fica só a voz. Vale a partir do próximo vídeo.");
                    gap(12);
                    if (MainActivity.dubOffset(ctx) >= 0) subToggle("Dublagem", "dublagem", true);
                    else { sub("Dublagem"); note("Esta versão do app foi montada sem as vozes."); }
                    note("Narrador em português, com uma voz gerada por I.A. A voz original não foi clonada. Os pilotos continuam em inglês.");
                    gap(12);
                    note("Tradução e dublagem valem na hora. A tela aberta pode precisar ser reaberta.");
                }
                break;
            case "adv":
                sub(Lang.s("Medir uso do processador", "Measure processor usage"));
                note(Lang.s("Grava nos logs onde o jogo gasta tempo, para achar lentidão. Deixa o jogo mais lento.", "Writes to the logs where the game spends its time, to track down slowness. Makes the game slower."));
                toggle("prof", false, null);
                sub(Lang.s("Ritmo estável dos quadros", "Steady frame pacing"));
                note(Lang.s("Tenta manter o mesmo tempo entre os quadros.", "Tries to keep the same time between frames."));
                toggle("pacing", false, null);
                sub(Lang.s("DXVK assíncrono (gplasync)", "Asynchronous DXVK (gplasync)"));
                note(Lang.s("Menos engasgos com efeitos novos, mas eles podem aparecer com atraso.", "Fewer stutters with new effects, but they may show up late."));
                toggle("dxvk_async", false, null);
                sub(Lang.s("Liberar pistas, eventos e vagas da garagem", "Unlock all tracks, events and garage slots"));
                note(Lang.s("Abre tudo para jogar. Seu progresso não muda, e os quadriciclos que você montar ficam.", "Opens everything to play. Your progress does not change, and the ATVs you build are kept."));
                toggle("liberar_tudo", false, null);
                break;
            case "extras":
                link("upd", Lang.s("Procurar atualização", "Check for updates"), Lang.s("Verifica se saiu uma versão nova do jogo.", "Checks whether a new version is out."), v -> host.extra("update"));
                link("bug", Lang.s("Enviar logs e reportar um bug", "Send logs and report a bug"), Lang.s("Junta os registros e abre a página de relato.", "Packs the logs and opens the report page."), v -> host.extra("bug"));
                link("cred", Lang.s("Créditos", "Credits"), Lang.s("Quem fez e o que foi usado no projeto.", "Who made it and what the project uses."), v -> host.extra("credits"));
                gap(12);
                break;
        }
    }

    private TextView text(String t, int size, int color, boolean bold) { return text(ctx, s, t, size, color, bold); }
    static TextView text(Context ctx, float s, String t, int size, int color, boolean bold) {
        TextView v = new TextView(ctx);
        v.setText(t);
        v.setTextColor(color);
        v.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, size * s);
        v.setTypeface(Typeface.create(bold ? "sans-serif" : "sans-serif-medium", bold ? Typeface.BOLD : Typeface.NORMAL));
        v.setShadowLayer(3 * s, 3 * s, 3 * s, Color.argb(200, 0, 0, 0));
        v.setIncludeFontPadding(false);
        return v;
    }
    /* uma linha só: se a letra do sistema for larga demais, diminui até caber */
    private TextView fit(TextView v, int size, float max) {
        v.setSingleLine(true);
        float w = v.getPaint().measureText(v.getText().toString()) / s;
        if (w > max) v.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, size * s * max / w * 0.99f);
        return v;
    }

    /* ---------- foco ---------- */
    private void focusTag(String t) {
        for (int i = 0; i < nav.size(); i++) for (int j = 0; j < nav.get(i).size(); j++)
            if (t.equals(nav.get(i).get(j).getTag())) { wantCol = j; focus(i, j, false); return; }
    }
    private void focus(int r, int c, boolean scrollTo) {
        if (nav.isEmpty()) return;
        row = (r + nav.size()) % nav.size();
        col = Math.max(0, Math.min(c, nav.get(row).size() - 1));
        for (int i = 0; i < nav.size(); i++) for (int j = 0; j < nav.get(i).size(); j++) mark(nav.get(i).get(j), i == row && j == col);
        View v = nav.get(row).get(col);
        focusKey = String.valueOf(v.getTag());
        if (scrollTo) ensureVisible(v);
    }
    private static boolean isHeader(View v) {
        if (v instanceof Photo) return false;
        if (!(v instanceof LinearLayout) || ((LinearLayout) v).getChildCount() == 0) return false;
        View k = ((LinearLayout) v).getChildAt(0);
        return k instanceof TextView && "❯".contentEquals(((TextView) k).getText());
    }
    private void mark(View v, boolean on) {
        if (v instanceof Photo) { ((Photo) v).on = on; v.invalidate(); }
        else if (isHeader(v)) {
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
            if (p == null) return;   /* o menu foi refeito neste meio tempo */
            int m = px(110), bot = top + v.getHeight(), sy = scroll.getScrollY(), h = scroll.getHeight();   /* margem: mostra também o título e a explicação */
            if (top < sy + m) scroll.smoothScrollTo(0, Math.max(0, top - m));
            else if (bot > sy + h - m) scroll.smoothScrollTo(0, bot - h + m);
        });
    }

    /* direcional: dx, dy = -1, 0 ou 1 */
    void step(int dx, int dy) {
        if (nav.isEmpty()) return;
        View cur = nav.get(row).get(col);
        boolean head = isHeader(cur);
        if (dy != 0) { if (head) wantCol = 0; focus(row + dy, wantCol, true); return; }
        if (cur instanceof Photo) return;
        String key = head && !focusKey.equals(SAIR) ? focusKey : null;
        if (dx > 0) {
            if (head) {
                if (key == null) return;
                if (!key.equals(open)) setOpen(key);
                wantCol = 0;
                focusTag(key);
                focus(row + 1, 0, false);   /* setOpen já rolou até o título da seção */
            } else if (col + 1 < nav.get(row).size()) { wantCol = col + 1; focus(row, wantCol, true); }
        } else {
            if (head) { if (key != null && key.equals(open)) setOpen(null); }
            else if (col > 0) { wantCol = col - 1; focus(row, wantCol, true); }
            else { wantCol = 0; focusTag(open != null ? open : "ctrl"); ensureVisible(nav.get(row).get(0)); }
        }
    }
    /* LB e RB: título anterior ou seguinte */
    private void jump(int d) {
        int i = row;
        do i = (i + d + nav.size()) % nav.size(); while (!isHeader(nav.get(i).get(0)));
        wantCol = 0;
        focus(i, 0, true);
    }

    /* teclas do controle com o menu aberto */
    boolean key(int k, boolean down, int rep) {
        switch (k) {
            case KeyEvent.KEYCODE_BUTTON_B:
                if (down && rep == 0) {
                    if (open != null) { focusKey = open; setOpen(null); }
                    else host.close();
                }
                break;
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_BUTTON_START: case KeyEvent.KEYCODE_DPAD_CENTER: case KeyEvent.KEYCODE_ENTER:
                if (down && rep == 0 && row < nav.size()) nav.get(row).get(col).performClick();
                break;
            case KeyEvent.KEYCODE_DPAD_UP: if (down) step(0, -1); break;
            case KeyEvent.KEYCODE_DPAD_DOWN: if (down) step(0, 1); break;
            case KeyEvent.KEYCODE_DPAD_LEFT: if (down) step(-1, 0); break;
            case KeyEvent.KEYCODE_DPAD_RIGHT: if (down) step(1, 0); break;
            case KeyEvent.KEYCODE_BUTTON_L1: if (down) jump(-1); break;
            case KeyEvent.KEYCODE_BUTTON_R1: if (down) jump(1); break;
        }
        return true;
    }

    /* ---------- desenhos ---------- */
    private static void shadow(Paint p, float s) { p.setShadowLayer(3 * s, 3 * s, 3 * s, Color.argb(200, 0, 0, 0)); }

    /* botão do modo foto, ao lado do título; escolhido pelo controle, ganha um aro âmbar */
    private static final class Photo extends View {
        boolean on; private final Paint pt = new Paint(Paint.ANTI_ALIAS_FLAG);
        Photo(Context c) { super(c); }
        @Override protected void onDraw(Canvas c) {
            float x = getWidth() / 2f, y = getHeight() / 2f, r = Math.min(x, y) * 0.84f;
            TouchControls.photoButton(c, x, y, r, isPressed());
            pt.setStyle(Paint.Style.STROKE); pt.setStrokeWidth(r * 0.1f); pt.setColor(on ? C_AMBER : Color.argb(120, 240, 228, 206));
            c.drawCircle(x, y, r * 1.06f, pt);
        }
        @Override protected void drawableStateChanged() { super.drawableStateChanged(); invalidate(); }
    }
    /* seta do título: direita = fechada, baixo = aberta */
    private final class Arrow extends View {
        private final boolean down; private final Paint pt = new Paint(Paint.ANTI_ALIAS_FLAG);
        Arrow(Context c, boolean down) { super(c); this.down = down; pt.setColor(C_AMBER); shadow(pt, s); }
        @Override protected void onDraw(Canvas c) {
            float w = getWidth(), r = w * 0.36f, m = w / 2;
            Path q = new Path();
            if (down) { q.moveTo(m - r, m - r * .8f); q.lineTo(m + r, m - r * .8f); q.lineTo(m, m + r * .8f); }
            else { q.moveTo(m - r * .8f, m - r); q.lineTo(m - r * .8f, m + r); q.lineTo(m + r * .8f, m); }
            q.close();
            c.drawPath(q, pt);
        }
    }
    private final class Trash extends View {
        private final Paint pt = new Paint(Paint.ANTI_ALIAS_FLAG);
        Trash(Context c) { super(c); }
        @Override protected void onDraw(Canvas c) {
            c.translate((getWidth() - 46 * s) / 2, (getHeight() - 52 * s) / 2); c.scale(s, s);
            pt.setStyle(Paint.Style.STROKE); pt.setStrokeWidth(5); pt.setStrokeCap(Paint.Cap.ROUND); pt.setStrokeJoin(Paint.Join.ROUND); pt.setColor(C_CREAM); shadow(pt, 1);
            Path q = new Path();
            q.moveTo(4, 12); q.lineTo(42, 12); q.moveTo(16, 12); q.lineTo(16, 5); q.lineTo(30, 5); q.lineTo(30, 12);
            q.moveTo(9, 12); q.lineTo(12, 47); q.lineTo(34, 47); q.lineTo(37, 12); q.moveTo(18, 21); q.lineTo(18, 38); q.moveTo(28, 21); q.lineTo(28, 38);
            c.drawPath(q, pt);
        }
    }
    /* amostra do estilo, com os mesmos desenhos dos botões na tela: 0 = XBX, 1 = PS, 2 = teclas do PC */
    private final class Art extends View {
        private final int kind; private final Paint pt = new Paint(Paint.ANTI_ALIAS_FLAG);
        Art(Context c, int kind) { super(c); this.kind = kind; pt.setTypeface(Typeface.create("sans-serif", Typeface.BOLD)); }
        @Override protected void onDraw(Canvas c) {
            c.scale(s, s);
            int[] m = { TouchControls.B_A, TouchControls.B_B, TouchControls.B_X, TouchControls.B_Y };
            if (kind < 2) {
                for (int i = 0; i < 4; i++) TouchControls.gameButton(c, m[i], kind == 1, 33 + i * 70, 33, 31, false, 1);
                return;
            }
            float x = 2;
            for (int i = 0; i < 4; i++) {
                float w = i == 0 ? 56 : 40;
                TouchControls.keyCap(c, pt, TouchControls.PCK[i], x + w, 33, w, 28, 28, 1, TouchControls.keyColor(m[i]), false, 1);
                x += 2 * w + 12;
            }
        }
    }

    /* faixa de pneu: escala pela altura, presa à esquerda, cortada na largura */
    private static final class StripDrawable extends Drawable {
        private final Bitmap b; private final Paint p = new Paint(Paint.FILTER_BITMAP_FLAG);
        StripDrawable(Bitmap b) { this.b = b; }
        @Override public void draw(Canvas c) {
            android.graphics.Rect r = getBounds();
            float k = r.height() / (float) b.getHeight();
            c.drawBitmap(b, null, new RectF(r.left, r.top, Math.max(r.right, r.left + b.getWidth() * k), r.bottom), p);
        }
        @Override public void setAlpha(int a) { p.setAlpha(a); }
        @Override public void setColorFilter(android.graphics.ColorFilter f) { p.setColorFilter(f); }
        @Override public int getOpacity() { return android.graphics.PixelFormat.TRANSLUCENT; }
    }

    /* interruptor desenhado (verde ligado, marrom desligado) */
    private final class Switch extends View {
        private final boolean on;
        private final Paint pt = new Paint(Paint.ANTI_ALIAS_FLAG);
        Switch(Context c, boolean on) { super(c); this.on = on; }
        @Override protected void onDraw(Canvas c) {
            c.scale(s, s);
            float w = 108, h = 58, y = 3;
            pt.setStyle(Paint.Style.FILL);
            pt.setColor(Color.argb(110, 0, 0, 0)); c.drawRoundRect(2, y + 4, w + 2, y + h + 4, h / 2, h / 2, pt);
            pt.setColor(on ? C_ON : C_OFF); c.drawRoundRect(0, y, w, y + h, h / 2, h / 2, pt);
            pt.setStyle(Paint.Style.STROKE); pt.setStrokeWidth(2); pt.setColor(Color.rgb(30, 22, 16));
            c.drawRoundRect(1, y + 1, w - 1, y + h - 1, h / 2, h / 2, pt);
            pt.setStyle(Paint.Style.FILL);
            float cx = on ? w - h / 2 : h / 2, cy = y + h / 2;
            pt.setColor(Color.argb(90, 0, 0, 0)); c.drawCircle(cx + 1, cy + 3, 23, pt);
            pt.setColor(Color.rgb(250, 248, 242)); c.drawCircle(cx, cy, 23, pt);
        }
    }
}
