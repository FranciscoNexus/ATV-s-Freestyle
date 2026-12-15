# ATV's Freestyle

Recompilação estática do jogo **PURE** (2008, PC) para rodar de forma nativa em
ARM64 (Android). O projeto **não contém nem distribui nenhum arquivo do jogo**:
o código é gerado na máquina de quem já tem a própria cópia do `Pure.exe`.

> Estado atual: **Fase 1 (protótipo no PC)**. O código recompilado inicia o
> runtime do C (MSVCR80), roda os construtores globais, cria as threads do
> jogo, procura o save em `userdata/`, cria a janela, cria o dispositivo gráfico num Direct3D 9 "nulo"
> (`runtime/d3d9_null.c`, aceita tudo sem desenhar), lê os primeiros arquivos de
> `Data/`, prepara a corrida `WY_R1` e para em `FMOD_EventSystem_Create` (áudio).
> Ainda não há imagem, áudio nem controles.

## Como funciona

1. `recomp/analyze.py` analisa o `Pure.exe` (angr) e descobre inícios de
   função e tabelas de salto. A saída tem só endereços.
2. `recomp/gen.py` refaz a descoberta de blocos por descida recursiva (o angr
   erra em código mutado), acha ponteiros para funções em tabelas e no código,
   e traduz cada função x86-32 para C. Cada instrução vira uma
   operação sobre o estado da CPU (`runtime/cpu.h`). A FPU x87 é traduzida
   pela codificação do opcode (`runtime/x86ops.h`).
3. `runtime/` é o "sistema operacional" do jogo: carrega o exe na memória,
   resolve as chamadas para DLLs do Windows e do CRT (`runtime/imports.c`) e
   despacha chamadas indiretas.

Na Fase 3, o APK vai gerar código ARM64 direto no aparelho, sem compilador
embutido, a partir da mesma análise.

## Compilar o protótipo (Linux)

Requisitos: Python 3.10+, `pip install angr pefile capstone unicorn`, gcc e make.

```sh
python recomp/analyze.py /caminho/Pure/Pure.exe build/analysis.json   # ~5 min
python recomp/gen.py /caminho/Pure/Pure.exe build/analysis.json build/gen
make -j4 GEN=build/gen                                                # ~3 min
./build/atv /caminho/Pure
```

Variáveis úteis: `ATV_TRACE=1` lista cada função importada chamada;
`ATV_TRACE_CALLS=1` lista as chamadas indiretas; `ATV_USER_DIR` define a pasta
de saves e configurações (padrão `./userdata`).

O executável esperado tem SHA-256
`32a186879efa1bbe45704cf274e8fadfeef20f78ccc27b3b36bf587c38a2e45a`.

## Decisões

- Só o modo campanha por enquanto: online e rede local ficam desativados.
- O código gerado em `build/` é derivado do jogo e **nunca** é versionado.
- Ícone do APK: `android/icon/`.
