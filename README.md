# ATV's Freestyle

**Port nativo ARM64 (Android) do jogo PURE (2008, PC), feito por recompilação
estática.** O projeto **não contém nem distribui nenhum arquivo do jogo**: o APK
usa a cópia do próprio usuário, e as telas do jogo que precisam de ajuste são
convertidas no aparelho.

## Como o jogo está hoje

### Instalação guiada

Passo 5: o app recompila o jogo no próprio celular e mostra dicas enquanto isso.

![Passo 5: o app recompila o jogo no próprio celular e mostra dicas enquanto isso.](docs/img/galeria/01-setup-recompilacao.jpg)

Passo 6: textos do jogo em português do Brasil.

![Passo 6: textos do jogo em português do Brasil.](docs/img/galeria/02-setup-traducao.jpg)

Passo 7: dublagem do narrador, ainda em desenvolvimento.

![Passo 7: dublagem do narrador, ainda em desenvolvimento.](docs/img/galeria/03-setup-dublagem.jpg)

### Controles de toque

O que cada botão faz durante a corrida.

![O que cada botão faz durante a corrida.](docs/img/galeria/04-controles-botoes.jpg)

No ar, deslize do acelerador até a manobra. Continue arrastando para fazer a variação.

![No ar, deslize do acelerador até a manobra. Continue arrastando para fazer a variação.](docs/img/galeria/05-controles-manobra.jpg)

Com o AUTO ligado, o quadriciclo acelera sozinho.

![Com o AUTO ligado, o quadriciclo acelera sozinho.](docs/img/galeria/06-controles-auto.jpg)

### Medidor de desempenho e emoji de temperatura

O medidor pode ficar em linha ou em coluna. O emoji mostra o quanto o celular está quente.

![O medidor pode ficar em linha ou em coluna. O emoji mostra o quanto o celular está quente.](docs/img/galeria/07-medidor-emojis.jpg)

### Menu lateral

Tela inicial do menu, que abre por cima do jogo.

![Tela inicial do menu, que abre por cima do jogo.](docs/img/galeria/08-menu-lateral.jpg)

Gráficos: limite de FPS, realce na sombra e SGSR 1.

![Gráficos: limite de FPS, realce na sombra e SGSR 1.](docs/img/galeria/09-menu-graficos.jpg)

Controles: estilo dos botões (Xbox, PlayStation ou PC), posição e vibração.

![Controles: estilo dos botões (Xbox, PlayStation ou PC), posição e vibração.](docs/img/galeria/10-menu-controles.jpg)

### Jogo em português

Fim de corrida com os textos traduzidos, em um Poco F6.

![Fim de corrida com os textos traduzidos, em um Poco F6.](docs/img/galeria/11-jogo-em-portugues.jpg)

### Imagem mais nítida (SGSR 1)

A mesma cena em 720p, ampliada 3 vezes, sem e com o SGSR 1.

![A mesma cena em 720p, ampliada 3 vezes, sem e com o SGSR 1.](docs/img/galeria/12-sgsr1-zoom.jpg)

A mesma comparação na tela inteira.

![A mesma comparação na tela inteira.](docs/img/galeria/13-sgsr1-tela-inteira.jpg)

As telas da instalação, dos controles, do medidor e do menu foram geradas no
computador com o código do app, versão 0.56 de teste. Os números do medidor são
um exemplo, e a comparação do SGSR 1 foi calculada a partir de uma captura do
jogo. O PURE e suas imagens pertencem aos seus donos; este projeto não tem
ligação com eles.

## Importante: não apague a pasta do jogo

O APK recompila **apenas o executável do jogo (`Pure.exe`) e as DLLs**
(`fmodex.dll`, `fmod_event.dll`, `binkw32.dll`). O código traduzido fica
guardado dentro do app (por isso ele ocupa só algumas dezenas de MB).

**Todo o resto** (texturas, pistas, modelos, sons, músicas e vídeos da pasta
`Data`) **é lido da pasta original do jogo** enquanto você joga, e o
`Pure.exe` também é aberto dessa pasta a cada início. Nada disso é copiado
para dentro do app.

Por isso **não apague a pasta do jogo** depois de instalar ou de recompilar:
sem ela o jogo não abre. Saves e configurações ficam numa pasta à parte,
escolhida por você (veja abaixo).

## Qual versão do jogo é necessária

O tradutor foi preparado para **uma versão específica** dos arquivos do jogo.
Ele sabe onde cada função está dentro do `Pure.exe` e das DLLs; em outra
versão o código fica em outros endereços, e o jogo não abre ou fecha sozinho.

A versão conhecida é a **PURE para PC, versão 1.0.0.1**: `Pure.exe` com data de
compilação de 28/08/2008, da Disney Interactive Studios, a versão de
lançamento. Não é necessário nenhum patch. Os arquivos precisam ser
exatamente estes (SHA-256):

| Arquivo | Tamanho | SHA-256 |
|---|---|---|
| `Pure.exe` | 5.685.248 bytes | `32a186879efa1bbe45704cf274e8fadfeef20f78ccc27b3b36bf587c38a2e45a` |
| `fmodex.dll` | 774.144 bytes | `37cad9b096de4ab38004260ae0fd1dde2b9a2b536a0810645a4992b1b1001175` |
| `fmod_event.dll` | 212.992 bytes | `6caf675ef6a753a3c0685884243e7ccbfc8d22fac46b38efc1c01126e516ec0e` |
| `binkw32.dll` | 171.008 bytes | `088cd328b6fad2514500714c777fa7dc8e30a9f61ea7dc96549a7835459c4ef6` |

Ao escolher a pasta do jogo, o app confere esses quatro arquivos. Se algum
faltar ou for diferente, ele avisa e deixa escolher outra pasta ou continuar
mesmo assim.

O app precisa da **pasta já instalada** (a que tem o `Pure.exe` e a pasta
`Data`). Uma ISO ou o DVD de instalação não servem direto: eles trazem o
instalador do Windows com os arquivos compactados. Instale o jogo num PC e
copie a pasta instalada para o celular.

## Performance e Estabilidade (passo 3)

![Passo 3: Performance e Estabilidade](docs/img/passo3-performance.jpg)

O terceiro passo tem duas opções, e as duas podem ficar em branco:

**Importar driver de vídeo (opcional).** Sem driver importado, o jogo usa o
driver de vídeo do sistema. Com o botão **+** você importa um driver no
formato `.zip` usado pelos emuladores e pelo Winlator (um `meta.json` e o
arquivo `.so` do driver), por exemplo o Turnip para Adreno. Dá para importar
vários. Depois, em **Driver** no menu lateral do jogo, cada driver tem uma
chave liga/desliga (só um ligado por vez; todos desligados = driver do
sistema), a lixeira para desvincular e o **+** para importar mais. Se o jogo
fechar logo ao abrir com um driver importado, na abertura seguinte o app
oferece voltar para o driver do sistema.

**Criar ou vincular pasta de efeitos (opcional).** Os efeitos visuais são
montados enquanto você joga, o que pode causar pequenos engasgos na primeira
vez. Eles ficam guardados nesta pasta e, nas próximas vezes, o jogo fica mais
rápido e estável. A pasta fica fora do app: desinstalar, atualizar ou apagar
os dados **não** apaga os efeitos, e versões futuras do app reaproveitam a
mesma pasta, sem montar tudo de novo, desde que você guarde a pasta e aponte
para ela neste passo. Sem pasta personalizada, o app usa uma pasta interna,
que se perde ao reinstalar ou apagar os dados.

Também em **Avançado**, no menu lateral: **DXVK assíncrono (gplasync)**,
ligado por padrão. Com ele, um efeito novo é montado em paralelo em vez de
travar o quadro (o efeito pode faltar por uma fração de segundo na primeira
vez).

## Saves: numa pasta que você escolhe, e nunca apagados

Na primeira abertura, o passo a passo pede as pastas dos **Logs** e do
**Save**, mostra o passo **Performance e Estabilidade** (opcional) e pede a
pasta do **jogo** (a que tem o `Pure.exe`). Na pasta que você indicar
para o save, o app cria uma pasta chamada **`Save`** com o progresso e as
configurações do jogo. Pode ser qualquer pasta do celular, por exemplo
`ATVsFreestyle/`, ao lado da pasta do jogo.

Como o save fica fora da área interna do app:

- **Atualizar o APK não mexe no save.** O jogo continua de onde parou.
- **Desinstalar o app ou usar "Apagar dados" também não apaga o save:** a pasta
  `Save` continua lá.
- **Backup é só copiar a pasta `Save`** para outro lugar quando quiser.

### A regra do `Save_Old`

Depois de "Apagar dados" ou de reinstalar o app, o passo a passo aparece de
novo. Se você escolher a mesma pasta e ela já tiver uma pasta `Save` com
arquivos, o app **não apaga nem mistura** esse save: ele pergunta se você quer
**continuar de onde parou** ou **começar um jogo novo**. No jogo novo:

1. A pasta `Save` existente é renomeada para **`Save_Old`**.
2. Se já existir uma `Save_Old`, o nome usado é **`Save_Old2`**, depois
   **`Save_Old3`**, e assim por diante. Nenhuma pasta antiga é sobrescrita.
3. Uma pasta `Save` nova e vazia é criada, e o jogo começa um save novo.
4. O app avisa na tela qual nome a pasta antiga recebeu.

**Para voltar a um save antigo:** com o jogo fechado, renomeie a pasta `Save`
atual para outro nome (por exemplo `Save_Novo`) e tire o `_Old...` do nome da
pasta que você quer, deixando só **`Save`**. O jogo sempre lê a pasta chamada
`Save`.

### Trocar as pastas depois

Toque e segure o ícone do app. Os atalhos são **Pasta Jogos**, **Pasta Save**,
**Pasta Logs** e **Pasta Efeitos**. Ao escolher outra pasta para save, logs ou
efeitos, os arquivos que já existem são **movidos** para ela na próxima vez que
o jogo abrir. Cada arquivo é copiado e conferido, e só depois o original é
apagado; se algo falhar, nada é apagado.

Se a pasta nova já tiver um `Save` com arquivos, o app pergunta qual dos dois
você quer usar. O que não for usado continua guardado.

Se nenhuma pasta for escolhida, o save fica na pasta do app
(`Android/data/com.atvsfreestyle/files/userdata`). Nesse caso, desinstalar
ou apagar os dados do app apaga o save junto.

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

O executável esperado está descrito em "Qual versão do jogo é necessária".

## Decisões

- Só o modo campanha por enquanto: online e rede local ficam desativados.
- O código gerado em `build/` é derivado do jogo e **nunca** é versionado.
- Ícone do APK: `android/icon/`.

## Créditos de código de terceiros

- [DXVK](https://github.com/doitsujin/dxvk) 2.6.2 (zlib) com o patch
  [dxvk-gplasync](https://gitlab.com/Ph42oN/dxvk-gplasync) (`android/dxvk-gplasync-2.6.2-1.patch`).
- [libadrenotools](https://github.com/bylaws/libadrenotools) (BSD-2-Clause), para carregar o driver de vídeo importado.
- [Snapdragon Game Super Resolution 1](https://github.com/SnapdragonGameStudios/snapdragon-gsr)
  (BSD-3-Clause, © Qualcomm Innovation Center, Inc.), na opção "Imagem mais nítida (SGSR 1)".
  A licença completa está em `src/dxvk/shaders/atv_sgsr1.glsl`, dentro de `android/dxvk-2.6.2-android.patch`.

- **Opus 1.5.2** (Xiph.Org e colaboradores, licença BSD de 3 cláusulas): lê as
  gravações do narrador em português. O código não fica neste repositório;
  veja `OPUS=` em `android/build_native.sh` e https://opus-codec.org/license/.

## Créditos das imagens do passo a passo

As silhuetas do passo a passo de instalação são preenchidas com fotos de
paisagem em domínio público (CC0), tiradas dos pacotes de papéis de parede do
Ubuntu Budgie. Nenhuma imagem do jogo vai no APK.

| Passo | Foto | Autor |
|---|---|---|
| 1 | boats (tingida de sépia) | Quangpraha |
| 2 | outdoor mineral pool | Brodie Vissers |
| 3 | forest road (com uma poça e respingos pintados) | Monika Murren |
| 4 | sea coast | Pasquale Vitiello |
| 5 | trakking | Pitchanok |
| 6 | foggy mountain ridge | Rosan Harmens |
| 7 | sundown beach | Quino Al |
