#!/usr/bin/env python3
"""Monta o pacote do narrador em português lido por runtime/voz.c.

Uso: python3 tools/voz.py <pasta das falas .wav> <mapa-das-falas.json> <saida.bin> [mapa-dos-videos.json]

As falas (WAV mono de 16 bits, nome = chave do mapa) e o pacote não ficam no
repositório. Cada fala é levada ao volume médio do narrador original (-14,1 dB)
e gravada em Opus (libopus 1.5.2; LIBOPUS aponta outra cópia). O app a transforma
no formato das falas do jogo enquanto toca.
As falas dos vídeos entram no fim, com o vídeo e o início delas; o volume de cada
vídeo é o do narrador original dele ("volume", no mapa).
"""
import ctypes, ctypes.util, glob, json, math, os, struct, sys, wave
import numpy as np
from scipy.signal import resample_poly

ALVO, TETO = -14.1, 0.97
TAXA = int(os.environ.get('VOZ_TAXA', 64000))   # bits por segundo; a versão publicada usa VOZ_TAXA=256000


def volume(x, taxa):
    """Volume médio só dos trechos com voz (janelas de 50 ms)."""
    n = taxa // 20
    e = (x[:len(x) // n * n].reshape(-1, n) ** 2).mean(1)
    e = e[e > 1e-5]
    return 10 * np.log10(e[e > e.mean() / 10].mean())


def nivelar(x, taxa, alvo=ALVO):
    for _ in range(3):   # o limitador tira um pouco do volume; repete para chegar no alvo
        x = x * 10 ** ((alvo - volume(x, taxa)) / 20)
        n = taxa // 200                                   # 5 ms
        pico = np.lib.stride_tricks.sliding_window_view(np.pad(np.abs(x), (n, n)), 2 * n + 1).max(1)
        g = np.minimum(1, TETO / np.maximum(pico, 1e-9))
        x = x * np.convolve(np.pad(g, (n // 2, n // 2), 'edge'), np.ones(n + 1 - n % 2) / (n + 1 - n % 2), 'same')[n // 2:n // 2 + len(x)]
    return np.clip(x, -1, 1)


def opus(x):
    """Pacotes de 20 ms, cada um com o tamanho (2 bytes) na frente; e quantas amostras pular no começo."""
    L = ctypes.CDLL(os.environ.get('LIBOPUS') or ctypes.util.find_library('opus'))
    L.opus_encoder_create.restype = ctypes.c_void_p
    e = ctypes.c_int(); enc = ctypes.c_void_p(L.opus_encoder_create(48000, 1, 2049, ctypes.byref(e)))   # 2049: áudio
    assert enc and not e.value
    for req, v in ((4002, TAXA), (4006, 1), (4010, 10), (4024, 3002), (4036, 16)):  # taxa, VBR, esforço máximo, 16 bits; 3002 (música) porque o modo de voz muda o timbre entre 4 e 8 kHz
        assert L.opus_encoder_ctl(enc, req, ctypes.c_int(v)) == 0
    pular = ctypes.c_int(); L.opus_encoder_ctl(enc, 4027, ctypes.byref(pular)); pular = pular.value
    y = np.concatenate([x, np.zeros(pular, np.int16)]); y = np.concatenate([y, np.zeros(-len(y) % 960, np.int16)]).astype(np.int16)
    buf = ctypes.create_string_buffer(4000); out = []
    for i in range(0, len(y), 960):
        q = y[i:i + 960].copy()
        n = L.opus_encode(enc, q.ctypes.data_as(ctypes.c_void_p), 960, buf, 4000); assert n > 0
        out.append(struct.pack('<H', n) + buf.raw[:n])
    L.opus_encoder_destroy(enc)
    return b''.join(out), pular


def fala(arq, alvo=ALVO):
    with wave.open(arq) as w:
        assert w.getnchannels() == 1 and w.getsampwidth() == 2, arq
        taxa = w.getframerate(); x = np.frombuffer(w.readframes(w.getnframes()), np.int16) / 32768
    y = nivelar(x, taxa, alvo)
    if taxa != 48000:
        d = math.gcd(48000, taxa); y = np.clip(resample_poly(y, 48000 // d, taxa // d), -1, 1)
    return len(y), *opus(np.round(y * 32767).astype(np.int16))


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
    videos = json.load(open(sys.argv[4])) if len(sys.argv) > 4 else []
    base = os.path.dirname(sys.argv[4]) if videos else ''
    from multiprocessing import Pool
    with Pool() as p:
        falas = p.starmap(fala, [(onde[k],) for k in chaves] + [(os.path.join(base, v['wav']), v['volume']) for v in videos], 4)
    rec, dados = b'', []
    pos = 0
    for n, d, pular in falas:
        b = (n + 63) // 64 * 36; b += -b % 32              # tamanho no formato do jogo
        rec += struct.pack('<5I', n, b, len(d), pos, pular); pos += len(d); dados.append(d)
    # o FSB guarda só as 29 primeiras letras do nome do arquivo
    nm = b''.join(struct.pack('<32sI', (a + '.wav')[:29].encode(), i) for i, k in enumerate(chaves) for a in nomes[k])
    nm += b''.join(struct.pack('<32sI', ('@%s %d' % (v['video'], round(v['inicio'] * 1000))).encode(), len(chaves) + i) for i, v in enumerate(videos))
    with open(saida, 'wb') as f:
        f.write(b'VOZ2' + struct.pack('<3I', len(falas), len(nm) // 36, pos) + rec + nm); f.writelines(dados)
    print('%d gravações, %d falas (%d de vídeos), %.1f MB' % (len(falas), len(nm) // 36, len(videos), (16 + len(rec) + len(nm) + pos) / 1e6))


if __name__ == '__main__':
    main()
