# Fase 3: recompilação no próprio aparelho

Objetivo: o APK público não leva nada do jogo. Na primeira abertura ele lê o
`Pure.exe` (e as DLLs do FMOD/Bink) da pasta do usuário, confere o SHA-256 e
gera código ARM64 direto, guardado na pasta interna do app. Não há compilador
embutido e nada é traduzido enquanto o jogo roda (continua sendo recompilação
estática, só que feita uma vez no celular, como uma "instalação").

## O que o APK público leva

- O runtime (`runtime/`): Windows simulado, D3D9 -> DXVK, som, controle.
- A análise (`analysis2.json` comprimida): só endereços de funções e de
  tabelas de salto. Não tem bytes do jogo.
- O tradutor `atvrecomp` (C), com:
  - decodificador x86: Capstone (BSD), o mesmo que o `gen.py` usa, para os
    dois tradutores verem as instruções do mesmo jeito;
  - descoberta de blocos e de ponteiros, igual ao `gen.py`;
  - gerador de código ARM64 (sem LLVM): cada instrução x86 vira uma sequência
    de instruções A64.

## Modelo do código gerado

- Registradores do x86 fixos em registradores do ARM64 que as funções em C
  preservam: eax..edi -> w21..w28; x19 = ponteiro do `CPU`; x20 = base da
  memória do jogo (`M`). Flags guardadas como no C (cf/zf/sf/of separados,
  com cálculo só quando alguém lê, reaproveitando a análise de flags mortas
  do `gen.py`).
- Chamadas ao runtime em C (imports, `rt_call`, x87 complexo) gravam os
  registradores no `CPU`, chamam e recarregam.
- Cada função vira um símbolo numa tabela (endereço x86 -> código), no mesmo
  formato de `FuncTable`, então o runtime não muda.
- Arquivo de saída: `code/pure-<sha>.bin` (código + tabela), carregado com
  `mmap` executável. Se o SHA ou a versão do tradutor mudar, gera de novo.

## Como testar sem o celular

- `qemu-aarch64` roda executáveis estáticos do NDK aqui no contêiner.
- Teste diferencial: para cada função, roda a versão em C (atual, compilada
  com clang) e a versão A64 gerada a partir de estados de CPU e memória
  aleatórios, e compara registradores, flags e memória escrita.
- Depois: o jogo inteiro no PC com o código A64 (via qemu) até o menu, e por
  fim no celular.

## Etapas

1. Capstone para Android (estático) e esqueleto do tradutor: decodifica,
   descobre blocos, emite A64 para mov/lea/push/pop/aritmética/saltos.
2. Teste diferencial com funções reais do jogo.
3. Cobertura completa das instruções que o `gen.py` aceita (incluindo x87,
   SSE e strings), tabelas de salto, overrides.
4. Integração no APK: tela de "preparando o jogo" com progresso, cache do
   código gerado, troca do `libmain` com código embutido por este.
5. GitHub Actions gera o APK público (sem nada do jogo) como artefato.

## Situação (18/12/2026)

- Tradução no aparelho funcionando para o exe e as três DLLs (39.409 + 3.319 +
  1.132 + 444 funções, nenhuma recusada). Cache em `files/xl` do app.
- Teste diferencial em todas as 135 partes do exe: 39.385 funções iguais ao C
  gerado pelo gen.py, 17 diferentes, todas sem importância: código-lixo (dados
  lidos como código) com instruções que só um dos dois aceita, NaN sinalizador
  em fld/fstp (o A64 faz como o x87 de verdade), laço de 2^31 voltas que o clang
  resolve em O(1) e pushfd depois de chamada simulada.
- Desempenho no qemu (aarch64): vídeo de abertura em 96 s contra 138 s da
  versão com C gerado. Ganhos: cmp/test + jcc fundidos em b.cond, flags inline,
  registradores x86 em x23..x28 dentro de cada função.
- APK público: `.github/workflows/apk.yml` (android/ci_build.sh).
