#!/usr/bin/env python3
"""Monta o pacote do narrador em português lido por runtime/voz.c.

Uso: python3 tools/voz.py <pasta das falas .wav> <mapa-das-falas.json> <saida.bin>

As falas (WAV mono de 16 bits, nome = chave do mapa) e o pacote não ficam no
repositório. Cada fala é levada ao volume médio do narrador original (-14,1 dB)
e gravada em IMA ADPCM, o mesmo formato das falas do jogo.
"""
import glob, json, os, struct, sys, wave
import numpy as np

ALVO, TETO = -14.1, 0.97
STEP = np.array([7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767], np.int32)
INDEX = np.array([-1, -1, -1, -1, 2, 4, 6, 8] * 2, np.int32)


def volume(x, taxa):
    """Volume médio só dos trechos com voz (janelas de 50 ms)."""
    n = taxa // 20
    e = (x[:len(x) // n * n].reshape(-1, n) ** 2).mean(1)
    e = e[e > 1e-5]
    return 10 * np.log10(e[e > e.mean() / 10].mean())


def nivelar(x, taxa):
    for _ in range(3):   # o limitador tira um pouco do volume; repete para chegar no alvo
        x = x * 10 ** ((ALVO - volume(x, taxa)) / 20)
        n = taxa // 200                                   # 5 ms
        pico = np.lib.stride_tricks.sliding_window_view(np.pad(np.abs(x), (n, n)), 2 * n + 1).max(1)
        g = np.minimum(1, TETO / np.maximum(pico, 1e-9))
        x = x * np.convolve(np.pad(g, (n // 2, n // 2), 'edge'), np.ones(n + 1 - n % 2) / (n + 1 - n % 2), 'same')[n // 2:n // 2 + len(x)]
    return np.clip(x, -1, 1)


def adpcm(x):
    """Blocos independentes de 64 amostras: valor inicial, índice do passo e 64 códigos de 4 bits."""
    x = np.concatenate([x, np.zeros(-len(x) % 64, x.dtype)]).astype(np.int32)
    b = x.reshape(-1, 64)
    ini = np.concatenate([[0], b[:-1, -1]]).astype(np.int32)
    d = np.abs(np.diff(np.concatenate([ini[:, None], b[:, :9]], 1), axis=1)).mean(1)
    base = np.searchsorted(STEP, d * 1.3)
    melhor = np.full(len(b), np.inf)
    cod = np.zeros(b.shape, np.uint8); idx = np.zeros(len(b), np.int32)
    for v in range(-12, 13, 3):
        i0 = np.clip(base + v, 0, 88)
        i, p, erro, c = i0.copy(), ini.copy(), np.zeros(len(b)), np.zeros(b.shape, np.uint8)
        for k in range(64):
            s = STEP[i]; dif = b[:, k] - p; neg = dif < 0; a = np.abs(dif)
            q = np.minimum(7, (a * 4) // s)                # passo inteiro, metade e um quarto
            som = (s >> 3) + np.where(q & 1, s >> 2, 0) + np.where(q & 2, s >> 1, 0) + np.where(q & 4, s, 0)
            p = np.clip(np.where(neg, p - som, p + som), -32768, 32767)
            i = np.clip(i + INDEX[q], 0, 88)
            c[:, k] = q | (neg * 8); erro += (b[:, k] - p).astype(float) ** 2
        m = erro < melhor
        melhor[m] = erro[m]; cod[m] = c[m]; idx[m] = i0[m]
    out = np.zeros((len(b), 36), np.uint8)
    out[:, 0] = ini & 255; out[:, 1] = (ini >> 8) & 255; out[:, 2] = idx
    out[:, 4:] = cod[:, 0::2] | cod[:, 1::2] << 4
    return out.tobytes()


def fala(arq):
    with wave.open(arq) as w:
        assert w.getnchannels() == 1 and w.getsampwidth() == 2, arq
        taxa = w.getframerate(); x = np.frombuffer(w.readframes(w.getnframes()), np.int16) / 32768
    y = nivelar(x, taxa)
    return taxa, len(y), adpcm(np.round(y * 32767).astype(np.int32))


def main():
    pasta, mapa, saida = sys.argv[1:4]
    onde = {os.path.basename(f)[:-4]: f for f in glob.glob(os.path.join(pasta, '**', '*.wav'), recursive=True)}
    nomes = {e['chave']: [os.path.splitext(a)[0] for a in e['arquivos']] for e in json.load(open(mapa))}
    for k in onde:
        nomes.setdefault(k, ['EN_' + k])
    falta = [k for k in nomes if k not in onde]
    if falta:
        sys.exit('faltam gravações: %s' % falta)
    chaves = sorted(nomes)
    from multiprocessing import Pool
    with Pool() as p:
        falas = p.map(fala, [onde[k] for k in chaves], 4)
    rec, dados = b'', []
    pos = 0
    for taxa, n, d in falas:
        d += b'\0' * (-len(d) % 32)
        rec += struct.pack('<4I', n, len(d), taxa, pos); pos += len(d); dados.append(d)
    # o FSB guarda só as 29 primeiras letras do nome do arquivo
    nm = b''.join(struct.pack('<32sI', (a + '.wav')[:29].encode(), i) for i, k in enumerate(chaves) for a in nomes[k])
    with open(saida, 'wb') as f:
        f.write(b'VOZ1' + struct.pack('<3I', len(chaves), len(nm) // 36, pos) + rec + nm); f.writelines(dados)
    print('%d gravações, %d falas, %.1f MB' % (len(chaves), len(nm) // 36, (16 + len(rec) + len(nm) + pos) / 1e6))


if __name__ == '__main__':
    main()
