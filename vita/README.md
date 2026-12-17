# Alvo nativo do Vita

Este alvo de desenvolvimento carrega a edição GOG 3.8.1 local pelo VitaSDK. O alvo de arranque envia as superfícies DirectDraw para o framebuffer do Vita. O mixer reutilizado envia áudio PCM à saída do Vita. Use `WA_VITA_CAPTURE_AUDIO=1` para gravar o PCM localmente pelo emulador. O estado do trabalho e os critérios para a partida offline estão no roadmap `worms-armageddon-vita` da OMM.

## Dados usados pelo port

O port procura a instalação GOG 3.8.1 em `ux0:data/WormsArmageddon/game`, com `WA.exe` na raiz e os subdiretórios originais ao lado dele. A build gera `wa-vita-startup.vpk`. Instale o VPK no Vita preparado para homebrew e use os arquivos da sua própria instalação GOG. O perfil gravável fica em `ux0:data/WormsArmageddon/profile`.

## Padrões de desempenho

A instalação limpa inicia com o perfil rápido, apresentação P8 em fila e
gravação de replays em segundo plano com agrupamento de 250 ms. O jogo preenche
as opções de vídeo ausentes com os padrões do port. Os menus usam 4:3 e as
partidas usam 720×408 em tela cheia.

Para diagnóstico, use arquivos de texto em `ux0:data/WormsArmageddon/`.
`performance-profile=0` desativa o perfil rápido. Em `render-p8`, use
`0` para a apresentação de referência, `1` para P8 síncrono ou `2`
para P8 em fila. Em `replay-queue`, use `0` para gravação síncrona,
`1` para fila sem agrupamento ou `2` para fila com agrupamento.
Cada nome é um arquivo separado que contém apenas o valor. Reinicie o jogo
após mudar uma opção.

A fila só se aplica às escritas periódicas do replay. O fechamento e as operações
que dependem da gravação esperam sua conclusão. Se o jogo for interrompido à
força, a última escrita em trânsito pode ser perdida.

## Resolução no Vita

As partidas renderizam em **720×408** e ocupam os **960×544** da tela do Vita.
O seletor de gráficos oferece esse modo. Perfis com resolução anterior
mantêm as outras preferências.

Os menus usam os 640×480 originais em 4:3, centralizados com margens pretas.
Toque nas opções dentro da área do menu ou use os botões e o cursor.

Com o perfil rápido ativo, as rotas aceleradas de trajetória, pontuação,
pouso de caixas e consultas de terreno da IA ficam ativas. Para comparar com
as rotas de referência, grave `0` no arquivo correspondente
(`ai-native-trajectory`, `ai-short-score`, `crate-landing-search`
ou `ai-drop-path-mask`) e reinicie. As rotas aceleradas recorrem ao código
traduzido quando as verificações de segurança de memória ou terreno recusam o atalho.

## Build de diagnóstico e ensaio opcional no Vita3K

Use VitaSDK no ambiente e CMake 3.24 ou superior. Os comandos partem da raiz do repositório.

```sh
git submodule update --init
cmake -S vita -B build/vita-stub -G Ninja -DPOP_TRANSLATE=STUB -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/vita-stub --target wa-vita-startup.vpk
bash vita/run-vita3k.sh build/vita-stub/wa-vita-startup.vpk
```

O modo stub usa código sintético para exercitar a camada ARMv7 e a alocação do runtime. Com o diretório GOG como segundo argumento do lançador, também verifica e carrega o PE sem iniciar suas instruções. Para o alvo com o jogo, configure o Python, vincule a instalação GOG e exporte as listagens conforme [CONTRIBUTING.md](../CONTRIBUTING.md). A tradução para C pode ser gerada sem compilar o host desktop:

```sh
.venv/bin/python vita/translate.py
cmake -S vita -B build/vita -G Ninja -DPOP_TRANSLATE=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build/vita --target wa-vita-startup.vpk
bash vita/run-vita3k.sh build/vita/wa-vita-startup.vpk ../.gog-3.8.1
```

O lançador abre um Xvfb dedicado e um perfil descartável do Vita3K. Aponte `VITA3K_BIN` para outro executável caso necessário. O jogo é lido de uma instalação local fora do VPK. Os arquivos criados pelo jogo ficam em `ux0:data/WormsArmageddon/profile`. A saída do ensaio e o caminho dos logs ficam no terminal. Para capturar o primeiro quadro, execute com `WA_VITA_CAPTURE_FRAME=1` e ImageMagick disponível.

O log `runtime.log` fica no perfil de ensaio. Para registrar também as chamadas Win32, execute com `WA_VITA_TRACE_RUNTIME=1`.

Para ler a telemetria pelo PluginDevVita, habilite `perf-log` em
`ux0:data/WormsArmageddon`. Antes de abrir o jogo, envie um arquivo vazio com
`vita_upload` para o caminho relativo `WormsArmageddon/perf-export-mcp`. No
Vita3K, use `WA_VITA_PERF=1 WA_VITA_PERF_EXPORT_MCP=1`. Saia pelo menu
principal do jogo para concluir a exportação. Leia `WormsArmageddon/export.log`
com `vita_read_log` e use os arquivos listados com tamanho exportado quando
o recibo terminar em `export_complete`. Cada cópia guarda até 1 MiB de
registros completos a partir do fim do log. O recibo informa os bytes omitidos.
Os originais permanecem em `ux0:data/WormsArmageddon`.

Em partida, segure Quadrado e use o direcional para mover a câmera. Ao soltar Quadrado, solte também o direcional antes de voltar a mover ou mirar o verme. O botão R alterna o nível de detalhe dos nomes dos vermes.

Toque nas opções dos menus iniciais para escolhê-las. O direcional e o analógico
direito continuam disponíveis para mover o cursor. Durante a partida, arraste
um dedo na tela para mover a câmera. Use os botões na pausa e no arsenal e os
controles de mira quando o cursor de alvo estiver ativo.

Em partida, Select abre ou fecha o arsenal. Com o arsenal aberto, o direcional percorre as armas e X confirma a seleção.

Com o cursor de alvo ativo, mova-o com o analógico direito ou com Quadrado + direcional e pressione X para marcar. No míssil teleguiado, o primeiro X marca o alvo e o próximo dispara. No ataque aéreo, pressione R para inverter a seta. Esquerda e direita no direcional também escolhem o lado quando Quadrado está solto.

Os gatilhos L2 e R2 de um controle de quatro ombros ajustam o fusível e alternam o verme ativo quando o esquema permite. Nos botões do Vita, use L + Triângulo ou L + Círculo para essas mesmas ações. Toque em L sozinho para alternar o quique. A disposição conserva os comandos principais do PS1 e usa atalhos de botão para os comandos extras.

Nos menus, Select envia um clique direito. Use-o sobre uma equipe no quartel
para abrir sua edição. Para digitar, selecione um campo de texto e pressione
Quadrado. No teclado, mova o cursor com o direcional, digite com X, apague com
Círculo, alterne maiúsculas e minúsculas com Quadrado e feche com Start.
