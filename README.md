# ATV's Freestyle

**Port nativo ARM64 (Android) do jogo PURE (2008, PC), feito por recompilação
estática.** O projeto **não contém nem distribui nenhum arquivo do jogo**: o APK
usa a cópia do próprio usuário, e as telas do jogo que precisam de ajuste são
convertidas no aparelho.

## Importante: não apague a pasta do jogo

O APK recompila **apenas o executável do jogo (`Pure.exe`) e as DLLs**
(`fmodex.dll`, `fmod_event.dll`, `binkw32.dll`). O código traduzido fica
guardado dentro do app (por isso ele ocupa só algumas dezenas de MB).

**Todo o resto** (texturas, pistas, modelos, sons, músicas e vídeos da pasta
`Data`) **é lido da pasta original do jogo** enquanto você joga, e o
`Pure.exe` também é aberto dessa pasta a cada início. Nada disso é copiado
para dentro do app.

Por isso **não apague a pasta do jogo** depois de instalar ou de recompilar:
sem ela o jogo não abre. Saves e configurações ficam guardados no app e
continuam valendo nas atualizações.

## O que é (e o que não é)

- **Recompilação estática:** antes de gerar o APK, o recompilador lê o código
  x86 do `Pure.exe` e das DLLs (FMOD e Bink) e transforma cada função em C. O
  compilador do Android gera código ARM64 a partir desse C. No celular nada é
  traduzido enquanto o jogo roda.
- **Não é recompilação dinâmica** (tradução durante o jogo, como Box64/FEX):
  não há JIT.
- **Não é emulador:** não há interpretador nem CPU virtual. Se faltar alguma
  função na recompilação, o jogo fecha com erro em vez de cair num modo
  emulado.
- **O que tem em volta:** o jogo foi feito para Windows e DirectX 9. Por isso
  o APK traz uma camada própria que substitui as funções do Windows (arquivos,
  threads, som, controle), e o DirectX 9 vira Vulkan pelo DXVK (tradução de
  chamadas gráficas, não emulação).

O código gerado ainda guarda o "formato" do x86 (registradores e a memória de
32 bits do jogo, em C). É o mesmo modelo de projetos como N64Recomp e
XenonRecomp.

Em resumo: **port nativo ARM64 feito por recompilação estática.**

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
