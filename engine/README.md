# Artillery Lab — motor nativo

Núcleo experimental de artilharia 2D por turnos em C++17. O PS Vita é o alvo
do projeto. A aplicação para PC é um laboratório para desenvolver e validar as
regras e a apresentação antes de implementar os adaptadores do console.

A implementação tem identidade e regras próprias. Os testes e experiências do
port anterior orientam as escolhas de desempenho e controles. O código novo
é disponibilizado sob [MPL-2.0](LICENSE). Os componentes anteriores do
repositório conservam suas respectivas licenças.

## Compilação e execução no PC

Requer CMake, um compilador C++17, Ninja e headers/biblioteca de desenvolvimento
X11. A partir da raiz do repositório:

```sh
cmake -S engine -B build/engine-pc -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine-pc
ctest --test-dir build/engine-pc --output-on-failure
./build/engine-pc/artillery_pc
```

Sem parâmetros de partida, o executável abre a seleção de jogos própria do
laboratório. Partida rápida usa uma seed variável, partida personalizada
permite até seis equipes com quatro unidades, treino oferece alvos imóveis
sem cronômetro e desafios têm condições de vitória ou derrota com limite de
turnos. Há três estilos de arena procedural: Rolling, Basin e Ridges.

O menu usa setas, Enter, Esc e clique. O modelo de navegação é independente
do X11 e poderá receber os comandos de pad e toque do Vita.
Na tela inicial as setas andam pela posição dos itens; nas listas longas, roda do
mouse, PageUp/PageDown, Home e End percorrem sem dar a volta. As opções de som
ficam gravadas com o progresso.

O executável também aceita `--seed N`, `--teams 2..6` e `--units 1..4` para
iniciar diretamente uma partida. Use `--hotseat` para equipes humanas no
mesmo PC ou `--demo` para observar equipes controladas pela IA.

| Comando | Ação |
| --- | --- |
| ← / → | Caminhar e orientar a unidade |
| ↑ / ↓ | Ajustar a mira |
| J | Pular |
| Tab | Trocar de unidade antes do deslocamento |
| W | Alternar entre quatro armas |
| Espaço | Segurar para carregar, soltar para disparar |
| R | Começar uma partida em novo terreno (fora de gravação/replay) |
| Esc | Voltar ao menu ou fechar uma sessão direta |
| Shift + setas, ou arrastar com o mouse | Mover a câmera (interrompe o acompanhamento até o próximo turno ou disparo) |

O teclado é convertido em um estado de controle neutro (`src/controls.hpp`) e
mapeado pela mesma camada portátil que o Vita usará: roteamento do X por
contexto, atalhos de L1, travas de transição e toque. A câmera
(`src/camera.hpp`) não altera a simulação nem o hash. A janela tem 960x540 e
cada unidade do mundo ocupa 2x2 pixels (`--zoom 2`, o padrão), a mesma
proporção da versão de referência nessa resolução: a arte do jogo aparece no
tamanho original e a câmera acompanha a unidade ativa ou o projétil, chegando
a 256 pixels acima do topo do mapa. `--zoom 1` mostra o mundo inteiro.

O painel de armas (botão direito ou `A`) segue o da versão de referência: linhas
F1 a F12 mais a linha dos utilitários, no canto inferior direito. F1 a F12 passam
à próxima arma da linha, pela mesma troca de arma gravada nos replays; a ordem de
seleção (`W`) não muda.

## Organização

- `src/controls.*` e `src/camera.*`: mapeamento portátil de controles e câmera;
  `bench/core_bench.cpp` mede o custo do núcleo por fase (`artillery_bench`).
- Regras 7: fusível ajustável (1-5 s, tecla do ciclo no pad: L2) para Carga temporizada e Dinamite. Regras 6: arma Air strike com cursor de alvo (clique do mouse, ou Shift+setas e Espaço no teclado (Quadrado+direcional e X no pad), escolhe o ponto e chama o ataque; cinco bombas caem em escalonamento). O ponto entra no `Input` e no replay formato 3.
- Biblioteca de replays: o item Replays lista as 30 gravações mais recentes pelo nome da partida e diz se cada uma vai ser assistida (terminada) ou continuada; Enter faz uma coisa ou outra e Esc volta à lista.
- `tools/portability_check.sh WORKDIR`: compila e testa o núcleo com clang e o compila para o CPU do Vita (VitaSDK, só compilação, sem dispositivo). Não substitui medição em ARM real.
- Atlas de arte: `artillery_replay atlas saida.bmp` exporta os sprites embutidos (192x48, células 24x24, cores por papel em `atlas_role_color`); repinte e carregue com `image.sprites=arquivo.bmp` no manifesto.
- `src/sprites.*`: arte em pixels própria (soldado com direção e piscada, projéteis por arma, quadros de explosão) como papéis de paleta, pintada pelo adaptador com a cor da equipe; sem assets externos.
- `src/music.*`: música em streaming (WAV PCM16, janela de 2048 quadros, reamostra para 48 kHz e repete). No PC um worker pré-carrega 1 s; o tick nunca lê arquivo. Manifesto: `music.ingame=caminho/relativo.wav`.
- `src/world.hpp` e `src/world.cpp`: núcleo portátil, passo fixo de 60 Hz,
  geração por seed, terreno destrutível, física, turnos, projéteis, dano,
  seleção de unidades, IA e estado observável.
- `src/audio.hpp` e `src/audio.cpp`: eventos de simulação, banco procedural ou externo pré-carregado, vozes e mistura PCM estéreo.
- `src/resources.hpp` e `src/resources.cpp`: decodificadores portáteis BMP/WAV e manifesto de recursos externos; o adaptador de arquivos PC fica em `resources_pc.cpp`.
- `src/menu.hpp` e `src/menu.cpp`: modelo portátil de seleção de modos e configuração de partidas.
- `src/menu_layout.hpp` e `src/menu_layout.cpp`: onde fica cada item na tela; o desenho e o clique usam os mesmos retângulos. `src/menu_x11.inc` desenha as telas.
- `src/main_x11.cpp`: adaptador PC temporário de janela, input e apresentação.
  O fundo do cenário é reconstruído quando o terreno muda.
- `tests/world_tests.cpp`: verificação de terreno, controles, disparo,
  avanço de turno, determinismo na mesma build e partidas completas com IA.

A opção `-DARTILLERY_BUILD_PC=OFF` permite compilar o núcleo sem X11. O código
de simulação não chama APIs de janela ou áudio. Ainda faltam a arquitetura de
recursos adicionais (sprites, arquivos compactados e música), variedade de exercícios e desafios, arsenal adicional, melhorias de IA e os adaptadores Vita. A saída de áudio do PC é opcional via SDL3. A fidelidade de experiência será
avaliada por situações representativas e ajustes, incluindo conflitos densos.


## Replays e retomada de partidas

O núcleo grava ações semânticas por tick em um formato próprio (`.artr`) com
configuração inicial, sequências compactadas, checkpoints periódicos e hash
final. A leitura valida os limites, a versão das regras, a integridade dos
dados e o estado reconstruído. A gravação de uma partida em andamento também
serve como save: a retomada reexecuta a sequência a partir da seed e continua
a simulação do mesmo ponto. O formato não exige um arquivo de memória do host. O formato 2 registra
também a arena e modo de jogo, com leitura das gravações anteriores.

```sh
# Abrir jogo e gravar; Esc termina e salva a sessão.
./build/engine-pc/artillery_pc --seed 4 --record partida.artr
# Reproduzir no laboratório PC.
./build/engine-pc/artillery_pc --replay partida.artr
# Retomar uma sessão parcial e salvar a continuação em outro arquivo.
./build/engine-pc/artillery_pc --resume partida.artr --record continuacao.artr
# Verificar sem janela ou criar um cenário completo IA vs IA.
./build/engine-pc/artillery_replay verify continuacao.artr
./build/engine-pc/artillery_replay demo 4 duelo.artr
```

O adaptador PC publica arquivos completos e recusa substituir um destino
existente. A gravação é finalizada na saída normal, com limite de dois milhões
de ticks. Para guardar automaticamente cada partida aberta pelo menu,
passe `--session-dir DIRETORIO_EXISTENTE`; a saída para o menu salva
uma fita distinta, sem sobrescrever gravações; a lista **Replays** assiste as
terminadas e continua as que ficaram no meio. Não há recuperação de gravação não finalizada após queda do
processo ou perda de energia. A comparação de hash foi qualificada na mesma
build PC. A portabilidade numérica entre x86 e ARM e a compatibilidade entre
versões distintas de regras ainda requerem validação. Formato e regras têm
versões independentes, para que alterações incompatíveis sejam identificadas.

Ao lado de cada `.artr` fica um `.txt` com o que pertence a quem jogava: se terminou, o título, a equipe que
começou a sessão, quantas derrotas a missão já tinha (elas decidem dicas e reforços) e a missão da campanha
própria. Continuar uma gravação usa esses dados, não a equipe escolhida no menu: nomes, medalhas, derrotas e
treinos vão para quem começou, mesmo depois de fechar o motor. Gravações antigas, sem a linha da equipe,
continuam e podem ser assistidas, mas não creditam nada a ninguém ("Old save without a team: no medals"):
atribuir ao menu atual daria progresso à equipe errada. Assistir nunca altera o progresso.


## Arsenal e áudio

As regras a partir da versão 2 incluem quatro armas: Shell (impacto direto), Mortar
(cratera maior e velocidade menor), Timed charge (ricochete no terreno e
fusível de 2,5 s) e Burst capsule (abre na descida e solta cinco fragmentos
independentes). Os replays de regras 1 continuam usando as duas armas e a
simulação original, com duas gravações antigas verificadas automaticamente.

Os eventos da simulação acionam efeitos sonoros procedurais próprios. O mixer
calcula o banco mono durante a inicialização, depois combina até 16 vozes em
blocos estéreo de 48 kHz com saída limitada suavemente. No PC, se o CMake
encontrar SDL3, a aplicação toca os blocos por uma fila limitada; use
`--mute` para desativar. Um SDL compilado sem os pacotes de desenvolvimento do
PipeWire, PulseAudio ou ALSA não tem saída real; nesse caso, no Linux, a
aplicação toca pelo PulseAudio (atendido também pelo PipeWire), carregado em
tempo de execução. Um build sem SDL3 mantém simulação, replay e mixer.
Para conferir a saída PCM de um replay fora da janela:

```sh
./build/engine-pc/artillery_replay audio partida.artr partida.wav
```

O arquivo WAV é estéreo PCM16 a 48 kHz com a cauda de áudio incluída.


## Recursos externos

O motor aceita mídia local escolhida pelo jogador, carregada durante a
inicialização por um manifesto de caminhos relativos. A simulação continua
independente dos recursos. Para experimentar, crie um arquivo de texto local:

```ini
# Caminhos abaixo da pasta de recursos
image.background=images/background.bmp
image.background_mode=tile
sound.explosion=sounds/impact.wav
sound.bounce=sounds/bounce.wav
```

A aplicação pode receber a pasta da instalação local do GOG como raiz, desde
que os caminhos do manifesto correspondam aos arquivos existentes. O manifesto
e as mídias permanecem locais.

```sh
./build/engine-pc/artillery_replay resources /caminho/dos/recursos recursos.txt
./build/engine-pc/artillery_pc --resources /caminho/dos/recursos --manifest recursos.txt
./build/engine-pc/artillery_replay audio partida.artr partida.wav /caminho/dos/recursos recursos.txt
```

São aceitas imagens BMP sem compressão (1, 4, 8, 24 ou 32 bits), com fundo
em modo `tile` ou `cover` preservando proporções, e efeitos WAV PCM de 8
ou 16 bits, mono ou estéreo, convertidos para o banco mono de 48 kHz com
headroom fixo antes da mistura. Há uma entrada para cada evento semântico:
`sound.launch`, `sound.bounce`, `sound.split`, `sound.explosion`,
`sound.damage`, `sound.lost_unit`, `sound.jump`, `sound.turn_started` e
`sound.match_finished`. Entradas omitidas usam os recursos procedurais.
Os decodificadores limitam o tamanho de cada arquivo e verificam seus
cabeçalhos antes de acessar os pixels ou amostras; o adaptador PC restringe
a resolução à raiz escolhida.

A versão inicial foi validada com um BMP indexado e três WAV locais da
instalação GOG do operador. A leitura de formatos IMG/arquivos compactados,
sprites animados e música em streaming pertence às próximas etapas. Nenhuma
mídia importada é empacotada pela build.


## Mapas gerados

Com os temas de `DATA/Level` da instalação, partida rápida, partida personalizada ("Game map"), treino e
todos contra todos usam o gerador aleatório do jogo de referência, reimplementado só com inteiros em
`src/landgen.cpp`: contorno, recorte da grama, pontes e objetos. A semente da partida escolhe o tema e a
semente do terreno. `--arena game` força esse tipo de mapa; `--arena rolling|basin|ridges|islands|caverns` usa
as arenas próprias, que também valem quando não há temas. Desafios e campanha usam sempre as arenas próprias.

"Game cavern" (`--arena cave`) é a caverna gerada: fechada em cima e sem ataque aéreo. O teto ainda pode ser
escavado, como o resto do terreno.

O replay guarda as células do mapa, então pode ser verificado sem os arquivos do jogo. Nas regras 54,
minhocas, barris e minas começam em lugares firmes sorteados, e a CPU pede até dois ataques aéreos por
equipe quando nenhum arco alcança um inimigo.

## Esquemas, caixas e morte súbita (regras 55)

Os esquemas da instalação (`User/Schemes/*.wsc`) aparecem em "Scheme" na partida personalizada; a partida
rápida usa o Intermediate quando existe, senão o esquema próprio "Standard". `--scheme NOME|arquivo.wsc`
escolhe pela linha de comando. O esquema define tempo de turno, tempo para se afastar depois do tiro, energia
inicial, dano de queda, demora das minas, munição e atraso de cada arma, caixas de arma, saúde e utilidade,
tempo de rodada, morte súbita (empate, golpe nuclear, 1 ponto de energia ou só água) e a subida da água.
O painel F1-F12 mostra o que a equipe tem, com a contagem, ou "+N" turnos de espera. O replay guarda o
esquema inteiro. Os nomes das minhocas vêm de `User/Teams/WG.WGT`: as equipes "1-UP" em diante para os
jogadores e "CPU 1" em diante para o computador. Treino, desafios e campanha continuam com as regras abertas.

Ainda não existem no motor: a potência por arma, a sequência manual de minhocas e o posicionamento manual.

## Missões e treinamentos do jogo

Com a instalação presente, o menu ganha **Missions** (33) e **Training** (os nove exercícios básicos e os cinco
eventos). O motor lê `DATA/Mission/*.wam`, a imagem de terreno que o jogo usa para cada uma e os nomes e
instruções do `English.txt`; nada disso vai para o repositório. `--mission N` e `--training N` abrem um deles
direto, e `--unlock-missions` libera a lista.

A progressão é por equipe humana do `WG.WGT`, escolhida na própria lista, e segue o jogo: as missões abrem uma a
uma, limitadas pela medalha do Basic Training (nenhuma: fechadas; bronze: até a 12; prata: até a 23; ouro:
todas); vencer sem derrota antes dá ouro, com uma a três dá prata, com mais dá bronze. Depois de derrotas entram
as dicas e reforços que o arquivo da missão reserva. Fica em `progress.txt`, na pasta das sessões.

Reproduzido: posições, energia e munição por equipe, atrasos, alianças, perícia da IA, arma fixa e raio de ação
das unidades da CPU, unidades paradas, minas, tambores, caixas, objetivos (eliminar, coletar ou destruir a caixa,
recolher todas, proteger uma unidade), mensagens, terremoto, teste nuclear, armagedom e subida da água nos turnos
previstos; nos treinos, alvos em sequência, relógio corrido, tempo extra por item e recorde.

Os turnos alternam entre os grupos aliados (dois times de CPU do mesmo grupo dividem a vez), e a CPU com Uzi ou
Minigun fixa atira mesmo sem linha livre, escavando o terreno; as duas regras foram observadas na missão 8 do jogo.
A queda dos alvos no ar é uma aproximação.

## Controles no PC

| Tecla | Ação |
| --- | --- |
| Setas | andar (esquerda/direita) e mirar (cima/baixo) |
| Espaço | disparar; segurar para carregar a força; preso na corda, solta |
| Enter ou J | pular para a frente |
| Backspace | pulo alto; duas vezes, salto mortal para trás |
| Botão direito ou A | painel de armas; F1 a F12 percorrem as linhas, W troca de arma |
| 1 a 5 | pavio de granada, cacho e banana |
| Clique | marcar o alvo de ataques aéreos, teleporte e viga |
| Esquerda/direita com a viga | girar a viga (curta ou longa, de 22,5° em 22,5°) |
| Shift + setas, ou arrastar com o mouse | mover a câmera |
| Tab | trocar de unidade, quando a partida permite |
| R | recomeçar a partida |
| Esc | salvar e voltar ao menu |

## Ferramentas, mobilidade e armas (regras 56 e 57)

- Corda ninja (regras 57): o tiro que não prende não gasta nada; a corda é gasta quando prende e, até a
  minhoca pousar, pode ser solta e disparada de novo no ar sem gastar outra. Gravações de regras anteriores
  mantêm o consumo por disparo.
- Pulo alto e salto mortal (regras 57): alturas e recuo medidos no jogo. O salto para trás com Enter duas vezes
  ainda não existe no motor.
- Espingarda (regras 57): dois tiros por turno, com a mesma unidade de munição; pode-se andar e mirar entre eles.
- Jetpack: cima empurra para cima, esquerda e direita para os lados; cada direção gasta o próprio combustível.
  Disparo desliga e religa.
- Maçarico e britadeira: duram cinco segundos, param com um novo disparo e encerram o turno sem retirada.
- Viga e kit de vigas: a prévia fica verde onde cabe e vermelha onde encostaria em terreno, minhoca ou objeto.
  A viga encerra o turno; o kit dá cinco seguidas.
- Paraquedas: abre sozinho numa queda rápida com ele na mão (ou com o disparo, já caindo); as setas derivam.
- Bungee: com ele na mão, andar para fora de um barranco alto prende o elástico; setas balançam e encurtam,
  disparo solta.
- Ataques de tapete, ovelhas e toupeiras: clique no alvo; o avião segue o lado para o qual a minhoca olha.
- Vaca louca: 1 a 5 escolhem quantas (três por padrão). Damage x2 pode ser desfeito antes do tiro. Freeze
  protege as minhocas da equipe até o próximo turno dela e encerra o turno.
- Mapas de caverna: nada que venha do céu pode ser usado, e só a faixa do teto é indestrutível.

Quem se machuca no próprio turno perde o resto dele. Os valores vêm da análise do executável do jogo; o que ela
não determinou (vento no paraquedas, raio do túnel das toupeiras, proteção do Freeze contra armas de fogo) é
escolha do motor.

## Desafios iniciais

- Ridge shot: acertar um alvo nas colinas escarpadas em até quatro turnos.
- Basin clearing: eliminar dois alvos no vale em até seis turnos.

São cenários próprios do motor. O treino usa o mesmo núcleo sem oponentes
ativos e sem cronômetro. A versão 3 de regras inclui esses modos e os estilos
de terreno. Os replays de regras 1 e 2 mantêm a simulação e o hash anteriores.

Exemplo com a instalação GOG local (só caminhos, nenhuma mídia no repositório): `tools/gog-manifest.example.txt`.
Com `--resources <pasta do GOG> --manifest tools/gog-manifest.example.txt` o `artillery_pc` carregou 9 efeitos e a
música de partida do jogo (`external_sounds=9 external_music=1`).

Mapa customizado: `artillery_pc --map imagem.bmp` (ou `.IMG`) converte qualquer imagem do jogador em terreno
(pixels opacos e não escuros viram sólido; escala para 960x540). A fita de replay guarda o mapa customizado (máscara
comprimida), então a partida pode ser repetida sem a imagem.

## Arte opcional da instalação local (só leitura, nada distribuído)

O produto traz arte, nomes, personagens e fases próprios. Quem tiver o jogo comercial instalado pode, de forma opcional e só para
comparação visual local, apontar o manifesto para os arquivos dessa instalação; o motor lê os bytes na hora e não copia nem
redistribui nada. Chaves (todas opcionais, caminhos relativos à raiz informada em `--resources`):

- `gfx.dir` — contêiner de sprites (`DIR`/`SPR`). Cada banco é indicado pelo nome (`wbrth1.spr`) ou pelo número na ordem do
  arquivo: `gfx.unit_bank` (repouso), `gfx.walk_bank`, `gfx.jump_bank`, `gfx.fall_bank`, `gfx.blast_bank`,
  `gfx.smoke_bank` (bolas de fumaça sobre as explosões);
- `gfx.crosshair_bank` — primeira das seis miras coloridas, uma por equipe;
- `gfx.grave_bank` (primeira de seis lápides, uma por equipe) e `gfx.charge_bank` (bolhas da força do tiro);
- `gfx.icon.<arma>` — figura da arma no painel (`lo\bazooka.img`); `gfx.icon.wind_left`/`wind_right`, as setas do vento;
- `gfx.font.<papel>` — fontes do jogo para o HUD (`team1`..`team6`, `message1`..`message6`, `white`, `grey`, `small`,
  `small_grey`, `timer`, `timer_low`);
- `gfx.shot.<arma>` — banco do projétil, pelo nome da arma em minúsculas com `_` (ex.: `gfx.shot.mortar`);
- `gfx.hold.<arma>` — pose mirando a arma: 32 quadros, de apontar para baixo até apontar para cima;
- `image.soil` — textura repetida sobre o solo; `image.background`, `image.sprites`, `sound.*`, `music.ingame` como antes.

Sem essas chaves vale sempre a arte própria. Os números de bancos de exemplo estão em `tools/gog-manifest.example.txt` e o formato
decifrado, só como estrutura, em `ROADMAP.md`.

## Playing with your own game files (default)

The engine does not ship any game media. Point it at your own installed copy and it loads the sounds, music, pictures and
sprites from there, read-only:

```bash
ARTILLERY_GAME_DIR="/path/to/your/game" ./artillery_pc
```

The default manifest is `tools/gog-manifest.default.txt` (override with `ARTILLERY_MANIFEST`, or pass `--resources ROOT --manifest FILE`
explicitly). `ARTILLERY_GAME_DIR` is also looked up in `~/GOG Games/Worms Armageddon`. `--no-resources` plays with the engine's own
placeholder art and sounds, which is what the tests use. A game folder that cannot be read only prints a warning, and the home screen says when
the game files were not found. Matches, mission progress and training records are kept in
`~/.local/share/artillery-lab` (or the folder given with `--session-dir`). Teams speak with the lines of
`DATA/User/Speech`.

`level.theme=DATA/Level/<theme>/Level.dir` (repeatable, up to 32; a match picks one by its seed) takes the scenery from the game's
level containers: `gradient.img` as the sky, `back.spr` on the horizon, `debris.spr` drifting in the air, `text.img` as the
land texture and `grass.img` as its edges. The edges are laid the way the reference lays them over a new map (the first 64
columns over every top, the next 64 under every bottom, each at most half way into the run of land) and holes get its 5 pixel
rim in the colour of column 128. `level.water=DATA/Water/<colour>/Water.dir` draws the animated waves and their fill colour.
All of this is presentation only; collision follows the simulation's own terrain.

Map objects: `gfx.barrel_bank` (`oildrum1.spr`), `gfx.mine_bank` (`mineoff.spr`) and `gfx.mine_on_bank` (`mineon.spr`) replace
the engine's own drawings of barrels and mines.

`gfx.arrow_bank` is the first of six consecutive banks (one per team colour, `arrowdnr.spr` onwards) holding the bobbing arrow
drawn over the active unit until it starts acting.

`gfx.cloud_bank` is the first of three consecutive banks (small, medium, large clouds, `clouds.spr` onwards). Seven clouds
drift across the sky with the wind and are skipped where they would sit inside terrain.

`image.flag1` to `image.flag6` are the team flags (the installed game keeps 20 x 17 bitmaps under `User/Flags`), drawn on each team's plate.

Per-weapon sounds: `sound.<event>.<weapon>` (event is launch, bounce, split, explosion or damage; weapon is the lower-case name with
underscores, for example `sound.launch.shell`) replaces the generic effect only for that weapon. The default manifest maps about thirty
weapons to the installed game's effects; weapons without an entry keep the generic sound.

Front-end cues: `sound.cue.splash` plays when a unit falls in the water; `sound.cue.step`, `sound.cue.tick` and `sound.cue.select` play footsteps, the clock's last five seconds and the turn-change
sound. They are derived from visible state on the audio side only and never reach the simulation, so replays and hashes are unaffected.
