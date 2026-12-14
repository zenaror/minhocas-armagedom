# Alvo nativo do Vita

Este alvo de desenvolvimento carrega a edição GOG 3.8.1 local pelo VitaSDK. O alvo de arranque envia as superfícies DirectDraw para o framebuffer do Vita. O mixer reutilizado envia áudio PCM à saída do Vita. Use `WA_VITA_CAPTURE_AUDIO=1` para gravar o PCM localmente pelo emulador. O estado do trabalho e os critérios para a partida offline estão no roadmap `worms-armageddon-vita` da OMM.

## Dados usados pelo port

O port procura a instalação GOG 3.8.1 em `ux0:data/WormsArmageddon/game`, com `WA.exe` na raiz e os subdiretórios originais ao lado dele. A build gera `wa-vita-startup.vpk`. Instale o VPK no Vita preparado para homebrew e use os arquivos da sua própria instalação GOG. O perfil gravável fica em `ux0:data/WormsArmageddon/profile`.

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

Em partida, segure Quadrado e use o direcional para mover a câmera. Ao soltar Quadrado, solte também o direcional antes de voltar a mover ou mirar o verme. O botão R alterna o nível de detalhe dos nomes dos vermes.

Em partida, Select abre ou fecha o arsenal. Com o arsenal aberto, o direcional percorre as armas e X confirma a seleção.

Os gatilhos L2 e R2 de um controle de quatro ombros ajustam o fusível e alternam o verme ativo quando o esquema permite. Nos botões do Vita, use L + Triângulo ou L + Círculo para essas mesmas ações. Toque em L sozinho para alternar o quique. A disposição conserva os comandos principais do PS1 e usa atalhos de botão para os comandos extras.
