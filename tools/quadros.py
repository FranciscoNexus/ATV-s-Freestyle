#!/usr/bin/env python3
# Lê logs/quadros.bin (um registro por quadro) e, se existir, logs/hud.csv.
# Uso: quadros.py quadros.bin [hud.csv]
# Mostra, por trecho de estado da corrida, FPS médio, 1% mais lentos,
# variação do frametime, quadros longos e esperas; e o painel no mesmo tempo.
import struct, sys, statistics
d = open(sys.argv[1], 'rb').read()
assert d[:4] == b'ATVQ', 'não é quadros.bin'
rs = d[5]; R = []
for i in range(8, len(d) - rs + 1, rs):
    t, ft, pr, wt, sl, st, fl = struct.unpack_from('<IHHHHBB', d, i)
    R.append((t / 1000, ft / 100, pr / 100, wt / 100, sl / 100, st, fl))
hud = []
if len(sys.argv) > 2:
    L = open(sys.argv[2]).read().split('\n'); H = L[0].split(';')
    for l in L[1:]:
        p = l.split(';')
        if len(p) == len(H): hud.append(dict(zip(H, p)))
def hud_at(a, b):
    v = [h for h in hud if a <= float(h['tempo_s']) <= b]
    if not v: return ''
    def avg(k):
        x = [float(h[k]) for h in v if h.get(k)]
        return '%.0f' % (sum(x) / len(x)) if x else '-'
    def mx(k):
        x = [float(h[k]) for h in v if h.get(k)]
        return '%.0f' % max(x) if x else '-'
    cols = ' | gpu %s%% cpu %s%% %sW cpu %s°C (máx %s) bat %s°C tela %sHz' % (avg('gpu_pct'), avg('cpu_pct'), avg('watts'), avg('cpu_temp'), mx('cpu_temp'), avg('bat_temp'), avg('tela_hz'))
    fk = [k for k in v[0] if k.startswith('mhz_')]
    return cols + ' | ' + ' '.join('%s %s' % (k[4:], avg(k)) for k in fk)
segs = []; cur = None
for r in R:
    key = (r[5], r[6] & 1)
    if not cur or cur[0] != key: cur = [key, []]; segs.append(cur)
    cur[1].append(r)
print('quadros: %d, de %.1f s a %.1f s' % (len(R), R[0][0], R[-1][0]))
for (st, fr), rr in segs:
    if len(rr) < 30 or fr: continue
    ft = sorted(x[1] for x in rr); n = len(ft); dur = rr[-1][0] - rr[0][0]
    low = ft[int(n * 0.99)]; mean = sum(ft) / n
    sd = statistics.pstdev(ft); longs = sum(1 for x in ft if x > 1.5 * mean)
    w = lambda k: sum(x[k] for x in rr) / n
    print('%7.1f–%7.1f s estado %3s: %5.1f fps, 1%% lento %5.1f ms, desvio %4.1f ms, %d quadros longos | tela %.1f esperas %.1f limite %.1f ms%s'
          % (rr[0][0], rr[-1][0], st if st != 255 else '-', n / dur if dur > 0 else 0, low, sd, longs, w(2), w(3), w(4), hud_at(rr[0][0], rr[-1][0])))
