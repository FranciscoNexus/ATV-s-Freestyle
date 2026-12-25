# ATV's Freestyle

**Port nativo ARM64 para Android do jogo PURE (PC, 2008), feito por recompilação
estática.** O jogo de quadriciclos roda direto no processador do celular, sem
emulador, com controles de toque, menu próprio, português do Brasil, modo foto e
Freeride no menu principal.

O projeto **não contém nem distribui nenhum arquivo do jogo**. O aplicativo usa a
cópia do próprio usuário, e todo o trabalho em cima dela é feito no aparelho.

![Manobra no ar, com o mar ao fundo, capturada no modo foto](docs/img/galeria/18-modo-foto-2.jpg)

> **Versão atual: 1.0.** Baixe o APK na página
> [Releases](../../releases/latest). Você precisa da sua própria cópia do PURE para
> PC, e o passo a passo está em [Como instalar](#como-instalar).

## Índice

- [O que o aplicativo faz](#o-que-o-aplicativo-faz)
- [Onde foi testado](#onde-foi-testado)
- [Requisitos](#requisitos)
- [Como instalar](#como-instalar)
- [Modo foto](#modo-foto)
- [Freeride: liberdade fora da pista](#freeride-liberdade-fora-da-pista)
- [Português do Brasil](#português-do-brasil)
- [Controles](#controles)
- [Painel de desempenho e emoji de temperatura](#painel-de-desempenho-e-emoji-de-temperatura)
- [Gráficos e SGSR 1](#gráficos-e-sgsr-1)
- [Drivers de vídeo e Turnip](#drivers-de-vídeo-e-turnip)
- [Menu lateral](#menu-lateral)
- [Instalação guiada](#instalação-guiada)
- [Não apague a pasta do jogo](#importante-não-apague-a-pasta-do-jogo)
- [Qual versão do jogo é necessária](#qual-versão-do-jogo-é-necessária)
- [Saves](#saves-numa-pasta-que-você-escolhe-e-nunca-apagados)
- [O que ainda não tem](#o-que-ainda-não-tem)
- [Relatar um problema](#relatar-um-problema)
- [Parte técnica](#o-que-é-e-o-que-não-é)
- [Créditos](#créditos-de-código-de-terceiros)

## O que o aplicativo faz

| Área | O que tem |
|---|---|
| **Jogo** | Campanha, evento único, tutoriais e Freeride no menu principal |
| **Freeride** | Andar fora da pista e explorar o mapa sem ser levado de volta |
| **Modo foto** | Congela a corrida, limpa a tela e deixa girar a câmera em volta do piloto |
| **Português do Brasil** | Menus, dicas e mensagens traduzidos, legendas nos vídeos e narrador dublado |
| **Controles de toque** | Feitos para o jogo, com posição, tamanho e vibração ajustáveis |
| **Desenho dos botões** | Xbox, PlayStation, PC ou automático |
| **Painel de desempenho** | GPU, CPU, RAM, consumo, temperaturas, FPS, 1% low, tempo de quadro e resolução |
| **Emoji de temperatura** | Mostra de relance o quanto o celular está quente |
| **Gráficos** | Limite de FPS, SGSR 1, realce na sombra e imagem no formato da tela do celular |
| **Drivers de vídeo** | Driver do sistema ou driver importado, como o Turnip |
| **Efeitos guardados** | Efeitos visuais já montados são reaproveitados, com menos engasgos |
| **Saves** | Numa pasta sua, fora do aplicativo, sem apagar nada |
| **Extras** | Liberar todas as pistas e eventos, procurar atualização e relatar problemas |

## Onde foi testado

**Todos os testes foram feitos em um único aparelho:**

| | |
|---|---|
| Celular | Poco F6 |
| Processador | Snapdragon 8s Gen 3 |
| Placa de vídeo | Adreno 735 |
| Tela | 2712 x 1220 |
| Driver de vídeo | **O original da Qualcomm, que já vem no sistema** |

Médias tiradas dos registros de algumas corridas, com o jogo desenhando em
1600 x 720:

| Situação | FPS médio |
|---|---|
| Freeride (pista GL_R1) | cerca de 86 |
| Corrida (pista TL_R1) | cerca de 72 |
| Sprint (pista TL_R2) com a bateria a 43 °C | cerca de 37 |

O calor faz diferença: depois de algum tempo de jogo o próprio celular reduz a
velocidade para esfriar. Um limite de FPS menor ajuda a manter a temperatura.

Outros aparelhos e drivers personalizados podem funcionar, mas ainda não foram
testados.

## Requisitos

- Android 10 ou mais novo, em um celular de 64 bits (ARM64, ARMv8.2).
- Placa de vídeo com Vulkan 1.3, exigido pela DXVK 2.6.
- A sua própria cópia do PURE para PC, já instalada, na
  [versão certa](#qual-versão-do-jogo-é-necessária).
- Permissão de acesso aos arquivos, para ler o jogo e gravar o save na pasta
  que você escolher.

## Como instalar

1. Copie para o celular a pasta do PURE já instalado no PC, a que tem o `Pure.exe`
   e a pasta `Data`.
2. Baixe o arquivo `.apk` na página [Releases](../../releases/latest), em **Assets**.
3. Abra o arquivo e permita a instalação, se o Android pedir.
4. Siga os sete passos da [instalação guiada](#instalação-guiada).

As próximas versões instalam por cima, sem perder nada. O aplicativo procura a
versão nova ao abrir, e também em **Extras > Procurar atualização**.

Quem usou uma versão de teste (0.61 ou anterior) precisa desinstalar antes, porque
a assinatura mudou. O save que está na pasta escolhida por você não é apagado.

## Modo foto

![Piloto de ponta-cabeça sobre o quadriciclo no ar, capturado no modo foto](docs/img/galeria/17-modo-foto-1.jpg)

O modo foto para a corrida no instante que você quiser, até no meio de uma manobra.

- **A corrida congela** e o painel do jogo some, para a imagem ficar limpa.
- **Arraste o dedo na tela** para girar a câmera em volta do piloto. A câmera não
  entra no chão.
- Tire a captura de tela do jeito normal do seu celular.
- **Para sair,** use o voltar do Android ou o botão B (Círculo) do controle. A
  corrida continua de onde parou.

Há dois botões com o desenho de uma câmera: um no **canto inferior esquerdo da
tela**, durante a corrida, e outro no **menu lateral**, ao lado do título. Com
controle, abra o menu com Select e aperte A.

## Freeride: liberdade fora da pista

No jogo original, o Freeride só podia ser aberto em uma sala online. Aqui ele
está no **menu principal**, funciona sem internet e tem uma liberdade a mais:
**você pode sair da pista e explorar cada cantinho do mapa sem ser levado de
volta.** As estatísticas do modo continuam sendo contadas.

Essa liberdade vale **somente no Freeride**. Nas corridas, no Sprint e no
Freestyle, sair da pista continua levando o piloto de volta, como no original.

As três imagens abaixo foram feitas fora da pista.

A praia, ao lado de um navio encalhado:

![Freeride: quadriciclo na praia, ao lado de um navio encalhado](docs/img/galeria/19-freeride-praia.jpg)

Um morro coberto de flores, de frente para o mar:

![Freeride: quadriciclo em um morro com flores, de frente para o mar](docs/img/galeria/20-freeride-morro.jpg)

Uma encosta íngreme:

![Freeride: quadriciclo descendo uma encosta íngreme sobre o mar](docs/img/galeria/21-freeride-encosta.jpg)

## Português do Brasil

São três opções separadas, em **Localização**, no menu lateral. Use só as que
quiser.

- **Tradução:** menus, dicas e mensagens do jogo em português do Brasil. Os
  avisos de botão também acompanham o estilo escolhido, por exemplo "Aperte
  Enter" no estilo PC.
- **Legendas em vídeos:** texto em português nos vídeos com narração. Vem
  desligado.
- **Dublagem:** o narrador fala em português, nos vídeos e durante o jogo. A voz
  foi gerada por inteligência artificial, e **a voz original não foi clonada**.
  Os pilotos continuam em inglês.

A tradução e a dublagem mudam na hora, sem reinstalar nada. Uma tela que já
estava aberta pode precisar ser aberta de novo.

![Fim de corrida em português: Terminou, Parabéns! Você chegou em 1º.](docs/img/galeria/11-jogo-em-portugues.jpg)

## Controles

### Controles de toque

![O que cada botão faz durante a corrida](docs/img/galeria/04-controles-botoes.jpg)

- **Direção:** arraste o círculo da esquerda.
- **Pedais:** acelerador verde, freio e ré vermelho, nitro na chama azul.
- **Manobras:** Y, B e A no ar. A estrela é a manobra especial e brilha quando está
  liberada.
- **AUTO:** acelera sozinho, e sobram o nitro e o freio, maiores.
- **Pausa** e **modo foto** ficam nos cantos da tela.

As manobras saem com um dedo só: no ar, deslize do acelerador até o botão da
manobra e continue arrastando para fazer a variação.

![No ar, deslize do acelerador até a manobra e continue arrastando para fazer a variação](docs/img/galeria/05-controles-manobra.jpg)

![Com o AUTO ligado, o quadriciclo acelera sozinho](docs/img/galeria/06-controles-auto.jpg)

Os botões somem depois de alguns segundos sem uso e voltam quando você toca na
tela. Nos menus do jogo eles viram um direcional com os botões de confirmar e
voltar, e há um botão de teclado para digitar nomes.

Em **Controles**, no menu lateral, você pode:

- mudar a posição e o tamanho de cada grupo de botões;
- ligar ou desligar a vibração curta ao tocar;
- esconder os botões da tela.

### Desenho dos botões

![Os três desenhos dos botões: Xbox, PlayStation e PC](docs/img/galeria/14-estilos-botoes.jpg)

| Estilo | O que aparece |
|---|---|
| **XBX** | A, B, X e Y |
| **PS** | Cruz, círculo, quadrado e triângulo |
| **PC** | Teclas do teclado, com uma cor para cada ação |
| **AUTO** | Escolhe pelo controle conectado. Sem controle, usa as teclas do PC |

O estilo vale para os botões na tela e também para os avisos dentro do jogo.

### Controle físico

Conecte um controle ao celular e jogue. Os botões de toque somem quando ele é
usado e voltam quando você toca na tela. O menu lateral também funciona inteiro
pelo controle: **Select** abre, o direcional anda pelas opções, A confirma, B
volta e LB e RB trocam de seção.

## Painel de desempenho e emoji de temperatura

![Painel de desempenho em linha e em coluna, e os cinco emojis de temperatura](docs/img/galeria/07-medidor-emojis.jpg)

O painel fica por cima do jogo e mostra as informações do sistema em tempo real.
Cada item pode ser ligado ou desligado sozinho:

| Item | O que mostra |
|---|---|
| **GPU** | Uso da placa de vídeo |
| **CPU** | Uso do processador |
| **RAM** | Memória ocupada |
| **PWR** | Consumo em watts |
| **CPU °C** | Temperatura do processador |
| **BAT °C** | Temperatura da bateria |
| **FPS** | Quadros por segundo |
| **1% low** | FPS nos piores momentos, que mostra os engasgos que a média esconde |
| **Frame Time** | Tempo de cada quadro, com gráfico |
| **RES** | Resolução do jogo e da tela |

O formato pode ser **linha**, deitado no topo, ou **coluna**, em pé.

O **emoji de temperatura** resume o calor do celular em um desenho:

| Emoji | Temperatura |
|---|---|
| 🥶 | Menos de 30° |
| 🙂 | 30° a 37° |
| 😥 | 37° a 40° |
| 🥵 | 40° a 43° |
| 🔥 | Acima de 43° |

Ele funciona separado do painel e pode ficar em seis posições da tela, ou
desligado.

![Opções do painel de desempenho e do emoji de temperatura no menu lateral](docs/img/galeria/10-menu-painel.jpg)

## Gráficos e SGSR 1

- **Limite de FPS:** 24, 30, 40, 60, 120 ou sem limite. Os menus do jogo ficam em
  até 60, para esquentar menos.
- **Tela inteira de verdade:** a imagem usa o formato da tela do celular, sem
  esticar.
- **Realce na sombra:** clareia o piloto e o quadriciclo quando estão contra o sol.
  Tem os níveis leve e forte.
- **Imagem mais nítida (SGSR 1):** explicado abaixo.

### O que vem escolhido de fábrica

Na primeira abertura, o aplicativo olha a placa de vídeo e a memória do celular e
escolhe um ponto de partida:

| Celular | Exemplos | Resolução | Qualidade | Sombras | Limite de FPS |
|---|---|---|---|---|---|
| **Simples** | Adreno abaixo da 650, ou menos de 4 GB de RAM | 540p | Baixa | Não | 40, ou 30 se a tela não chegar a 120 Hz |
| **Médio** | Adreno 650 a 735, boa parte das Mali e Xclipse | 720p | Alta | Sim | 60 |
| **Forte** | Adreno 740 ou mais nova, Immortalis, com 8 GB de RAM ou mais | 1080p | Alta | Sim | 60 |

Os limites de 120 e sem limite só entram se você escolher. Resolução, qualidade e
sombras mudam nas opções de vídeo do próprio jogo, e valem para um save novo: quem
já tem um save continua com as opções gravadas nele. Só o nível médio foi testado
em um celular de verdade.

### SGSR 1

O **Snapdragon Game Super Resolution 1** é uma técnica da Qualcomm que amplia a
imagem do jogo até a resolução da tela com contornos mais nítidos. O jogo é
desenhado em uma resolução menor e a imagem final fica mais definida do que em
uma ampliação comum. Usa um pouco mais da placa de vídeo e pode ser desligado.

A mesma cena em 720p, ampliada 3 vezes:

![A mesma cena em 720p, ampliada 3 vezes, sem e com o SGSR 1](docs/img/galeria/12-sgsr1-zoom.jpg)

A comparação na tela inteira:

![Comparação do SGSR 1 na tela inteira](docs/img/galeria/13-sgsr1-tela-inteira.jpg)

## Drivers de vídeo e Turnip

O jogo usa o driver de vídeo do sistema, e foi com ele que todos os testes foram
feitos. Quem quiser pode **importar um driver personalizado, como o Turnip** para
placas Adreno.

- O arquivo é um `.zip` com um `meta.json` e o `.so` do driver, o mesmo formato
  usado por emuladores e pelo Winlator.
- Dá para importar vários e deixar um ligado por vez. Com todos desligados, vale
  o driver do sistema.
- A troca vale quando o jogo abre. O botão **Reabrir agora** faz isso na hora,
  mas a corrida em andamento é perdida.
- Se o jogo fechar logo ao abrir com um driver importado, na abertura seguinte o
  aplicativo oferece voltar para o driver do sistema.

O driver do sistema não é alterado: o importado vale só dentro deste aplicativo.
O Turnip ainda não foi testado neste projeto, então o resultado pode variar.

![Menu lateral: opções de Driver e de Localização](docs/img/galeria/15-menu-driver-localizacao.jpg)

## Menu lateral

O menu abre por cima do jogo e congela a corrida. Para abrir, arraste a partir da
**borda esquerda** da tela, use o **voltar** do Android ou aperte **Select** no
controle.

![Tela inicial do menu lateral, com o botão do modo foto ao lado do título](docs/img/galeria/08-menu-lateral.jpg)

| Seção | O que tem |
|---|---|
| **📷 ao lado do título** | Entra no modo foto, durante a corrida |
| **Controles** | Botões na tela, estilo, posição, tamanho e vibração |
| **Painel de desempenho** | Itens do painel, formato e emoji de temperatura |
| **Gráficos** | Limite de FPS, realce na sombra e SGSR 1 |
| **Driver** | Importar, ligar, desligar e remover drivers |
| **Localização** | Tradução, legendas em vídeos e dublagem |
| **Avançado** | Ajustes técnicos, explicados abaixo |
| **Extras** | Atualização, relato de problemas e créditos |
| **Sair do jogo** | Fecha o jogo. A corrida em andamento é perdida |

![Menu lateral: opções de Controles e de Gráficos](docs/img/galeria/09-menu-controles-graficos.jpg)

Em **Avançado** (tudo vem desligado):

- **Medir uso do processador:** grava nos registros onde o jogo gasta tempo. Serve
  para investigar lentidão e deixa o jogo mais lento.
- **Ritmo estável dos quadros:** tenta manter o mesmo tempo entre os quadros.
- **DXVK assíncrono (gplasync):** diminui os engasgos quando aparece um efeito
  novo, mas o efeito pode surgir com um pequeno atraso.
- **Liberar todas as pistas e eventos:** abre tudo para jogar, **sem mudar o seu
  save**. Ao desligar, vale de novo o seu progresso.

Em **Extras**: procurar atualização, enviar registros e relatar um problema, e
créditos.

![Menu lateral: opções de Avançado e de Extras](docs/img/galeria/16-menu-avancado-extras.jpg)

## Instalação guiada

Na primeira abertura, o aplicativo pede a permissão de acesso aos arquivos e
segue sete passos:

1. **Pasta dos logs:** onde ficam os registros usados para achar problemas.
2. **Pasta do save:** onde fica o seu progresso.
3. **Performance e Estabilidade:** driver de vídeo e pasta de efeitos, os dois
   opcionais.
4. **Pasta do jogo:** a que tem o `Pure.exe` e a pasta `Data`. O aplicativo confere
   se os arquivos são da versão certa.
5. **Recompilando o jogo:** o código do jogo é traduzido para ARM64 no próprio
   celular, uma vez só, enquanto dicas aparecem na tela.
6. **Tradução:** textos em português do Brasil.
7. **Dublagem:** narrador em português do Brasil.

| Passo 4: pasta do jogo | Passo 5: recompilando o jogo |
|---|---|
| ![Passo 4: pasta do jogo](docs/img/galeria/00-setup-pasta-do-jogo.jpg) | ![Passo 5: recompilando o jogo](docs/img/galeria/01-setup-recompilacao.jpg) |

| Passo 6: tradução | Passo 7: dublagem |
|---|---|
| ![Passo 6: tradução](docs/img/galeria/02-setup-traducao.jpg) | ![Passo 7: dublagem](docs/img/galeria/03-setup-dublagem.jpg) |

### A pasta de efeitos

![Passo 3: Performance e Estabilidade](docs/img/passo3-performance.jpg)

Os efeitos visuais são montados enquanto você joga, o que pode causar pequenos
engasgos na primeira vez. Eles ficam guardados e, nas próximas vezes, o jogo fica
mais estável. Se você escolher uma pasta no passo 3, os efeitos continuam nela
mesmo depois de atualizar, reinstalar ou apagar os dados do aplicativo. Sem uma
pasta escolhida, eles ficam dentro do aplicativo e se perdem ao reinstalar ou
apagar os dados.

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

## Saves: numa pasta que você escolhe, e nunca apagados

Na pasta que você indicar para o save, no segundo passo, o app cria uma pasta chamada **`Save`** com o progresso e as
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

## O que ainda não tem

- **Jogo online e em rede local:** não funcionam nesta versão, e por isso saíram do
  menu principal. O Freeride ocupa o lugar do jogo online.
- **Filtro de cor:** aparece em Gráficos como "em breve".
- **Vozes dos pilotos em português:** só o narrador é dublado.

## Relatar um problema

No menu lateral, em **Extras**, toque em **Enviar logs e reportar um bug**. O
aplicativo junta os registros em um arquivo `.zip` na pasta Download e abre a
página de relato. Anexe o arquivo e conte o que estava fazendo quando aconteceu,
qual é o seu celular e se usava um driver importado.

## O que é (e o que não é)

- **Recompilação estática:** durante a instalação guiada, o aplicativo lê o
  código x86 do `Pure.exe` e das DLLs (FMOD e Bink) e traduz cada função para
  ARM64, uma vez só. O resultado fica guardado no aplicativo, e nada é traduzido
  enquanto o jogo roda.
- **Não é recompilação dinâmica** (tradução durante o jogo, como Box64/FEX):
  não há JIT.
- **Não é emulador:** não há interpretador nem CPU virtual. Se faltar alguma
  função na recompilação, o jogo fecha com erro em vez de cair num modo
  emulado.
- **O que tem em volta:** o jogo foi feito para Windows e DirectX 9. Por isso
  o APK traz uma camada própria que substitui as funções do Windows (arquivos,
  threads, som, controle), e o DirectX 9 vira Vulkan pelo DXVK (tradução de
  chamadas gráficas, não emulação).

O código traduzido ainda guarda o "formato" do x86 (registradores e a memória de
32 bits do jogo). A ideia é a mesma de projetos como N64Recomp e XenonRecomp.

Em resumo: **port nativo ARM64 feito por recompilação estática.**

## Como funciona

1. **Análise.** `recomp/analyze.py` e `recomp/gen.py` descobrem onde começa cada
   função, as tabelas de salto e os ponteiros para funções.
2. **Tradução no celular.** `recomp/a64/` lê os arquivos do usuário e grava código
   ARM64 direto, sem compilador embutido. O APK não leva código do jogo.
3. **O "Windows" do jogo.** `runtime/` carrega o executável na memória, atende às
   chamadas do Windows e cuida de arquivos, threads, som e controle. As funções
   refeitas, como a câmera do modo foto e o Freeride, ficam em
   `runtime/overrides.c`.
4. **Imagem.** O DirectX 9 do jogo vira Vulkan pela DXVK.
5. **Telas do jogo.** As telas que precisam de ajuste, como o menu principal e os
   textos em português, são convertidas na memória do aparelho. Os arquivos
   originais não são alterados.
6. **Aplicativo.** `android/apk/` tem a instalação guiada, os controles de toque, o
   menu lateral e o painel.

## Compilar o protótipo (Linux)

Este é o caminho de desenvolvimento, que gera C a partir do executável e roda no
computador. Para o Android, veja `android/build_native.sh` e
`android/build_apk.sh`.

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

- Nenhum arquivo do jogo, nem código gerado a partir dele, é enviado para este
  repositório. O que fica em `build/` é derivado do jogo e **nunca** é versionado.
- As opções de desempenho não podem piorar a imagem nem o som sem você escolher.
- O save do usuário nunca é apagado pelo aplicativo.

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

## Sobre as imagens desta página

As fotos do modo foto e do Freeride são capturas reais, feitas em um Poco F6. A
tela de fim de corrida também é real. As telas da instalação, dos controles, do
painel e do menu foram geradas no computador com o código do aplicativo, versão
0.61 de teste, sobre uma dessas capturas, e são iguais às da 1.0. Os números do
painel são um exemplo. A comparação do SGSR 1 foi calculada a partir de uma
captura do jogo.

## Aviso

PURE, seu nome e suas imagens pertencem aos seus donos. Este projeto é feito por
fãs, não tem fins oficiais nem ligação com a Disney ou com a Black Rock Studio, e
exige uma cópia do jogo.
