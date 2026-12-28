package com.atvsfreestyle;

import android.graphics.Path;
import java.io.File;
import java.io.RandomAccessFile;
import java.util.HashMap;

/* Letras do próprio jogo ("Etelka Medium Pro"), lidas de Data/UI/Fonts/Fonts_Latin.gfx na
   pasta do jogo: a etiqueta 75 (DefineFont3) do Flash traz o contorno de cada
   letra. Nada da fonte vai no app. */
final class GameFont {
    private static final float EM = 20480;   /* 1024 unidades x 20 */
    private byte[] b;
    private int tab, wide, codes, adv, count, pos;   /* pos: em bits */
    private final HashMap<Character, Integer> index = new HashMap<>();
    private final HashMap<Character, Path> done = new HashMap<>();

    /* null = arquivo ausente ou diferente do esperado */
    static GameFont load(File f, String name) {
        try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
            if (r.length() > 4 << 20) return null;
            GameFont g = new GameFont();
            g.b = new byte[(int) r.length()]; r.readFully(g.b);
            return g.find(name) ? g : null;
        } catch (Exception e) { return null; }
    }
    private int u8(int o) { return b[o] & 255; }
    private int u16(int o) { return u8(o) | u8(o + 1) << 8; }
    private int s16(int o) { return (short) u16(o); }
    private int u32(int o) { return u16(o) | u16(o + 2) << 16; }

    private boolean find(String name) {
        if (b[0] != 'G' || b[1] != 'F' || b[2] != 'X') return false;   /* comprimido ("CFX") não acontece neste jogo */
        int p = 8 + (5 + 4 * (u8(8) >> 3) + 7) / 8 + 4;
        while (p + 2 <= b.length) {
            int h = u16(p), tag = h >> 6, len = h & 63; p += 2;
            if (len == 63) { len = u32(p); p += 4; }
            if (tag == 0 || len < 0 || p + len > b.length) return false;
            if (tag == 75) {
                int n = u8(p + 4), q = p + 5 + n;
                if (new String(b, p + 5, n, java.nio.charset.StandardCharsets.ISO_8859_1).trim().equals(name)) {
                    count = u16(q); tab = q + 2; wide = (u8(p + 2) & 8) != 0 ? 4 : 2;
                    codes = tab + off(count); adv = codes + 2 * count + 6;
                    if (adv + 2 * count > p + len) return false;
                    for (int i = count - 1; i >= 0; i--) index.put((char) u16(codes + 2 * i), i);
                    return true;
                }
            }
            p += len;
        }
        return false;
    }
    private int off(int i) { return wide == 4 ? u32(tab + 4 * i) : u16(tab + 2 * i); }

    private int bits(int n) {
        int v = 0;
        for (; n > 0; n--, pos++) v = v << 1 | (b[pos >> 3] >> (7 - (pos & 7)) & 1);
        return v;
    }
    private int sbits(int n) { int v = bits(n); return n > 0 && (v >> (n - 1) & 1) != 0 ? v - (1 << n) : v; }

    /* contorno de uma letra, com altura 1 e a linha de base em 0 */
    private Path glyph(char c) {
        Path p = done.get(c);
        if (p != null) return p;
        p = new Path(); done.put(c, p);
        p.setFillType(Path.FillType.EVEN_ODD);
        Integer i = index.get(c);
        if (i == null) return p;
        pos = (tab + off(i)) * 8;
        int nf = bits(4), nl = bits(4), x = 0, y = 0;
        for (;;) {
            if (bits(1) != 0) {
                boolean line = bits(1) != 0; int n = bits(4) + 2;
                if (line) {
                    if (bits(1) != 0) { x += sbits(n); y += sbits(n); }
                    else if (bits(1) != 0) y += sbits(n);
                    else x += sbits(n);
                    p.lineTo(x / EM, y / EM);
                } else {
                    int cx = x + sbits(n), cy = y + sbits(n);
                    x = cx + sbits(n); y = cy + sbits(n);
                    p.quadTo(cx / EM, cy / EM, x / EM, y / EM);
                }
            } else {
                int f = bits(5);
                if (f == 0) break;
                if ((f & 1) != 0) { int n = bits(5); x = sbits(n); y = sbits(n); p.moveTo(x / EM, y / EM); }
                if ((f & 2) != 0) bits(nf);
                if ((f & 4) != 0) bits(nf);
                if ((f & 8) != 0) bits(nl);
            }
        }
        return p;
    }
    /* junta em out o texto com letra de tamanho 1, começando em 0; devolve a largura */
    float text(String s, Path out) {
        float x = 0;
        for (int k = 0; k < s.length(); k++) {
            char c = s.charAt(k);
            Integer i = index.get(c);
            if (i == null) { c = '?'; i = index.get(c); if (i == null) continue; }
            out.addPath(glyph(c), x, 0);
            x += s16(adv + 2 * i) / EM;
        }
        return x;
    }
}
