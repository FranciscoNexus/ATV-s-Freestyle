/* Fase 3: carrega um PE32 (o .exe/.dll do jogo, lido no aparelho) numa
   imagem plana, como o pefile.get_memory_mapped_image(). mem fica indexado
   pelo endereço virtual (mem[va]). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xl.h"

static uint32_t r32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t r16(const uint8_t *p) { return p[0] | p[1] << 8; }

int xl_pe_load_at(const char *path, uint32_t want, XlImage *im, uint8_t **alloc) {
    memset(im, 0, sizeof *im);
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long fl = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *fb = malloc(fl);
    if (fread(fb, 1, fl, f) != (size_t)fl) { fclose(f); free(fb); return -1; }
    fclose(f);
    if (fl < 0x40 || r16(fb) != 0x5a4d) { free(fb); return -2; }
    uint32_t pe = r32(fb + 0x3c);
    if (pe + 0xf8 > (uint32_t)fl || r32(fb + pe) != 0x4550) { free(fb); return -2; }
    const uint8_t *fh = fb + pe + 4, *oh = fh + 20;
    int nsec = r16(fh + 2), ohs = r16(fh + 16);
    uint32_t pref = r32(oh + 28), isize = r32(oh + 56), hsize = r32(oh + 60);
    uint32_t base = want ? want : pref;
    im->base = base; im->size = isize; im->entry = base + r32(oh + 16);
    uint8_t *m = calloc(isize, 1);
    memcpy(m, fb, hsize < (uint32_t)fl ? hsize : (uint32_t)fl);
    const uint8_t *sh = oh + ohs;
    for (int i = 0; i < nsec && i < 16; i++, sh += 40) {
        XlSec *s = &im->sec[im->nsec++];
        memcpy(s->name, sh, 8); s->name[8] = 0;
        s->vsize = r32(sh + 8); s->va = base + r32(sh + 12);
        uint32_t raw = r32(sh + 16), ptr = r32(sh + 20);
        s->flags = r32(sh + 36);
        uint32_t n = raw; if (ptr + n > (uint32_t)fl) n = ptr < (uint32_t)fl ? fl - ptr : 0;
        uint32_t rva = r32(sh + 12); if (rva + n > isize) n = rva < isize ? isize - rva : 0;
        s->rawsize = n;
        memcpy(m + rva, fb + ptr, n);
    }
    /* exportações */
    uint32_t erva = r32(oh + 96), esz = r32(oh + 100);
    if (erva && erva + 40 <= isize) {
        const uint8_t *ed = m + erva;
        uint32_t nf = r32(ed + 20), af = r32(ed + 28);
        if (af + 4 * (uint64_t)nf <= isize) {
            im->exp = malloc(4 * (nf + 1));
            for (uint32_t i = 0; i < nf; i++) {
                uint32_t a = r32(m + af + 4 * i);
                if (!a || (a >= erva && a < erva + esz)) continue;   /* vazio ou forwarder */
                im->exp[im->nexp++] = base + a;
            }
        }
    }
    /* DLL fora do endereço preferido: aplica as realocações (só HIGHLOW em PE32) */
    uint32_t rrva = r32(oh + 136), rsz = r32(oh + 140);
    if (base != pref && rrva && rrva + rsz <= isize) {
        uint32_t d = base - pref, p = rrva;
        while (p + 8 <= rrva + rsz) {
            uint32_t page = r32(m + p), bs = r32(m + p + 4);
            if (bs < 8 || p + bs > rrva + rsz) break;
            for (uint32_t k = 8; k + 2 <= bs; k += 2) {
                uint16_t e = r16(m + p + k);
                uint32_t at = page + (e & 0xfff);
                if (e >> 12 == 3 && at + 4 <= isize) { uint32_t v = r32(m + at) + d; memcpy(m + at, &v, 4); }
            }
            p += bs;
        }
    }
    free(fb);
    *alloc = m;
    im->mem = m - base;
    return 0;
}
int xl_pe_load(const char *path, XlImage *im, uint8_t **alloc) { return xl_pe_load_at(path, 0, im, alloc); }
