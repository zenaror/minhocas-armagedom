# Roteiro de equivalência com o jogo de referência (PC)

Pedido do Operador (22/12): o motor deve usar os recursos do jogo (carregamento local opcional, sem
distribuir mídia comercial) e ter comportamento equivalente, não só um protótipo com arte própria.
Estado real em 22/12, por área, contra o jogo de referência:

| Área | Hoje no motor | Falta |
| --- | --- | --- |
| Recursos de som | Carrega WAV PCM por evento (`sound.*`) e música WAV; o GOG tem 126 efeitos WAV (`DATA/Wav/Effects`) e 20+ músicas (`DATA/Streams`) | manifesto completo mapeando efeitos por arma/evento; formatos 11–22 kHz já aceitos |
| Sprites e fundos | Arte própria embutida; atlas BMP e fundo BMP/`.IMG` opcionais da instalação local | arte original do produto (minhocas, armas, água, temas); o motor não traz arte de terceiros |
| Mapas aleatórios | 5 arenas procedurais por semente (colinas, bacia, cristas, ilhas, cavernas) | temas de cor próprios, objetos de cenário, água |
| Mapas customizados | não | carregar mapa de imagem (bitmap do jogador e `DATA/Image/*.IMG`), tamanho variável |
| Menus | início, partida personalizada, desafios, replays | fluxo do jogo: partida rápida, um jogador, multijogador local, treinamento, missões, editor de equipes e esquemas, menu de opções |
| Treinamento | modo `practice` (turno ilimitado) | modos de treino do jogo |
| Missões | modo `challenge` com limite de turnos e desafios próprios | campanha própria de missões com objetivos e cenários originais |
| Partida rápida | partida padrão pelo menu | configuração equivalente (equipes, esquema, mapa sorteado) |
| Opções | nenhuma | volume, controles, esquemas de armas, resolução |
| Armas | 53 armas próprias + 5 novas; 11 calibradas no GOG | calibrar as demais; comportamentos finos (minas por proximidade, corda real, etc.) |

Ordem de execução: (1) recursos de som e decodificação de sprites/fundos; (2) mapas aleatórios,
temas e mapas customizados; (3) menus, partida rápida, treinamento, opções; (4) missões do jogo;
(5) restante da calibração das armas. Cada passo com teste, commit local e registro na OMM.

## Próxima refatoração: dados das armas em JSON (sugestão do Operador, 22/12)

Hoje os números ficam em `src/arsenal.inc` (tabela) e em `shot_radius` (raios por versão de regras). Plano:
1. Camadas de dados: base comum, depois famílias (`Behaviour`: balística, espoletada, teleguiada, tiro, corpo a corpo,
   ataque, terreno, movimento, global, turno, alternância), depois ajustes de cada arma e de cada versão de regras.
2. Formato JSON lido por um gerador no passo de compilação (CMake) que emite a tabela C++; o núcleo continua sem
   E/S de arquivo, portátil e determinístico (Vita incluso). Validação no gerador: campos, faixas e herança.
3. Os goldens não mudam com a refatoração (mesmos números); cada mudança de valor continua exigindo versão de regras.
4. Composição de dados em vez de hierarquia de classes no núcleo: a herança "base -> família -> arma" é resolvida
   no gerador, e o núcleo recebe structs planas.

Feito (22/12, primeira fatia): `data/arsenal.json` (base -> família -> arma) e `tools/gen_arsenal.py`, ligados ao CMake;
a tabela C++ é gerada no build e o CTest completo (28/28) passou com os mesmos goldens. Falta mover os raios por versão
de regras (`shot_radius`) e os parâmetros de IA para o mesmo formato.

Feito (22/12, segunda fatia): os raios por versão de regras (`shot_radius`) agora vêm de `radius_overrides` no
`data/arsenal.json`, em ordem, gerados em `radius_overrides.inc`; CTest completo 28/28 com os mesmos goldens.
Falta mover os parâmetros de IA.

Decisão (22/12): os parâmetros de IA (lista de candidatas, espaço de busca, fatia por tick) ficam no código; são poucos,
acoplados à lógica de busca, e qualquer mudança de valor exige versão nova de regras. Só os dados das armas e os raios por
versão de regras vão para o JSON.

Feito (22/12): campanha de 12 missões em ordem de dificuldade (página Campaign no menu), misturando alvos simples,
arma travada, "sem dano às suas unidades" e "proteger a primeira unidade". Vencer (equipe 1) desbloqueia a próxima;
o progresso fica em `campaign.txt` ao lado das sessões. O modelo está no `Menu` (portátil); só o salvamento é do adaptador PC.

## Formato `.DIR/.SPR` do GOG (derivado, 22/12; só estrutura e números, nenhuma mídia)

`Gfx.dir` (e `Gfx0/1.dir`): cabeçalho `DIR\x1a`, u32 tamanho total, u32 deslocamento da tabela final (lista de offsets,
muitos zeros); no corpo, 770 bancos `SPR\x1a` em sequência. Cada banco: u32 tamanho, u16 flags (`0xc008`), u16 número
de cores N, N×3 bytes RGB (índice 0 transparente), u16 número de quadros F, F registros de 12 bytes (u16, **u32 deslocamento do quadro**,
u32, u16), uma segunda tabela com 14 bytes de cabeçalho e F registros de 12 bytes (índice, ..., largura u16, altura u16 em
`+8`), e então os dados: cada quadro é um fluxo no **mesmo LZ do `.IMG`** (literal < 0x80; cópia curta/longa; fim com offset 0).
Verificado no banco 0: 25 quadros de 160×160 = 25600 bytes cada, o fluxo de cada quadro termina exatamente no deslocamento do
seguinte; renderizado com a paleta do banco virou a animação de uma caixa. Os 770 bancos existem; **a posição da tabela de
dimensões muda de banco para banco** (nos pequenos o alinhamento difere de 1 byte), então falta decidir como achar largura e altura
sem depender dessa tabela (por exemplo, pelo tamanho decodificado e por um dos candidatos) e identificar quais bancos são as
minhocas. Quando fechar, o caminho opcional `image.sprites` poderá montar o atlas a partir da instalação local do usuário.

Atualização do formato `.SPR` (22/12): a tabela de dimensões é uma lista de entradas de 12 bytes cujos últimos 8 bytes são
quatro u16 `x0, y0, x1, y1` (largura = x1 − x0, altura = y1 − y0). Conferido por contagem de bytes decodificados em três bancos:
banco 0 (160 × 160 = 25600), banco 74 (68 × 62 = 4216, quadro 0) e banco 99 (88 × 54 = 4752, quadro 0). Em 469 dos 770 bancos o
primeiro quadro foi localizado por varredura; nos demais o ponto de partida dos dados ainda não bate com a regra do deslocamento
do segundo quadro, e o banco 98 decodifica o dobro da área esperada (dois quadros empilhados). Ainda falta: localizar de modo
determinístico o início dos dados, tratar os bancos de quadros empilhados e identificar quais bancos são as minhocas por inspeção
visual local. Sem isso o motor não carrega sprites do GOG; o caminho `image.sprites` continua aceitando só um atlas BMP.

Correção e achados do `.SPR` (22/12, mais tarde): o último u16 de cada registro de quadro de 12 bytes é o **tamanho decodificado
do quadro** (banco 0: 25600; banco 4: 8096; banco 74: 4216), útil para validar a decodificação de cada quadro. A regra
`x0,y0,x1,y1` para largura e altura **não vale para todos os bancos**: um leitor determinístico baseado nela fechou só
282 dos 770 bancos; nos demais o cabeçalho da segunda tabela tem outro formato (nos bancos 4 e 74 as entradas de 12 bytes
trazem uma contagem de camadas e deslocamentos, e o buffer decodificado parece conter vários quadros empilhados em coluna).
Continua em aberto: fechar o formato da segunda tabela (provavelmente por REA da rotina que lê `.spr`) e identificar as minhocas.
Nada do GOG é carregado pelo motor por enquanto.

## `.SPR` decifrado e carregado (22/12)

Formato fechado (confirmado em 756 dos 770 bancos de `Gfx.dir`; leitor próprio em `src/resources.cpp`, `decode_sprite_bank`):
`SPR\x1a`, u32, u16 flags, u16 N cores, N×3 RGB (índice 0 transparente), u16 número de quadros F; registros de 12 bytes
a partir de `base+1` (contendo o u32 de deslocamento do quadro e o tamanho decodificado); depois uma tabela de camadas
(prefixo de 4 bytes + `x0,y0,x1,y1` em u16, por camada) cujo comprimento marca o início dos dados; cada quadro é um fluxo no LZ
do `.IMG` e contém as camadas em sequência (largura x1−x0, altura y1−y0), compostas na origem do quadro. As 14 exceções
(bancos 7–12, 143, 144, 654, 759, 760, 763, 765, 769) usam outra variante e não são lidas.
Integração: o manifesto aceita `gfx.dir` e `gfx.unit_bank`; o renderizador X11 desenha esse quadro (espelhado pelo lado) no lugar
da arte própria, mantendo nomes, barras e HUD do motor, e cai para a arte própria se a chave não estiver no manifesto. O banco 194
é uma pose de repouso; os bancos 145–199 contêm poses de minhoca. O teste usa um contêiner sintético feito à mão; nenhuma mídia
é commitada.

Nomes dos bancos (22/12): a tabela final de `Gfx.dir` guarda um nome por banco, na mesma ordem dos 770 bancos (ex.: 145 `wwalk`,
157 `wfly1`, 194 `wbrth1` repouso, 200 `wblink1`, 278 `wjump`, 657 `wfall`, 653 `wdie`, 750–753 `circle25..circl100`, 47 `missile`,
49 `grenade`); sufixos `u`/`d` são as versões olhando para cima/baixo. Correção: a paleta usa índice 0 transparente e índice *i* = cor
*i−1*, como nos `.IMG`. Falta usar as variantes `u`/`d` por ângulo de mira e os sprites de projétil por nome.

## Mapa local do `WA.exe` (22/12; só números derivados)

Exportação feita uma vez pelo REA/Ghidra no laboratório (`build/pc-decomp-lab/wa-map/`, ignorado pelo Git; nada disso entra no
Git ou na OMM): 6859 procedimentos reconhecidos, 6329 com corpo exportado, 1 falha isolada de descompilação (endereço
`0x4bbf30`), 10460 strings no inventário, 556 funções com literais de texto. Os arquivos `pseudo/functions/<endereço>.c` e
`functions.tsv` (endereço, linhas, chamadas, strings) servem de consulta por texto nas comparações com o GOG. As funções
`0x495590` e `0x53d0e0` citam nomes de armas. O motor continua com código e conteúdo próprios; o mapa só orienta calibração.

Bancos de fumaça (`smklt25/50/75/100`, 759–765 e 769; 22/12): o início dos dados foi localizado (no banco 759, 183 bytes após o fim dos
registros de quadro; no 760, 340) e o fluxo decodifica (2858 e 4087 bytes), mas a tabela de camadas tem outro formato: o cabeçalho
traz 44×44 e uma contagem de 28, e as 14 entradas de 12 bytes que se leem somam 2028 pixels contra 2858 decodificados. O leitor
rejeita esses bancos de propósito. O motor mantém a fumaça própria (puffs desenhados), então nada depende deles.

Bancos de fumaça, segunda leitura (22/12): a tabela que o leitor rejeitava é uma lista de quadros, não de camadas. Cada registro de 12 bytes é
`x0,y0,x1,y1` (u16) e um u32 com o deslocamento FINAL do quadro no fluxo decodificado (somas acumuladas das áreas: 120, 240, 372…);
a tabela começa 18–19 bytes após o fim dos registros de quadro e os dados vêm logo depois. No banco 760 são 26 quadros (4076 de 4087 bytes),
no 759 são 13. Os primeiros quadros saem como bolas de fumaça corretas na paleta do banco; os do meio saem partidos, então a caixa de pelo
menos esses quadros tem geometria diferente (ainda não decifrada). Por isso o leitor segue rejeitando esses bancos e o motor usa a fumaça própria.
Hipóteses já descartadas para os quadros partidos da fumaça: (1) outra largura entre os divisores da área (nenhuma dá uma bola limpa); (2) quadros como
deltas sobre o anterior (0 = manter) — o resultado continua partido. Falta descobrir a ordem real dos pixels desses quadros.

Fumaça (22/12, fecho): os quadros do meio saíam partidos porque o início dos dados fica alguns pixels antes do deslocamento da tabela
(a diferença cresce no meio da animação). `decode_smoke_bank` alinha cada quadro pela simetria esquerda-direita (bolas de fumaça são
simétricas) e o banco 760 (`smklt50`) sai com 19 bolas limpas mais fragmentos finais; chave `gfx.smoke_bank`. O banco 759 (`smklt25`)
ainda não alinha por esse critério e os de fumaça escura (763–765) não foram testados; sem a chave vale a fumaça própria.
Leitor de fumaça nos bancos 759–766 (22/12): 759, 760 e 764 carregam; 761 e 762 usam o leitor comum de bancos (não a lista de quadros); 763, 765 e 766
seguem rejeitados. O 759 carrega, mas os primeiros quadros saem com cores fora da paleta (formato de dados ainda não fechado), então só o 760 é recomendado.

- Level containers (`DATA/Level/<tema>/Level.dir`, 22/12): mesmo envelope `DIR` do `Gfx.dir`; a tabela final tem registros de 24 bytes
  (deslocamento, tamanho, nome de 16 bytes: `grass.img`, `soil.img`, `back.spr`, `gradient.spr`, `bridge*.img`, `debris`, objetos do tema).
  `back.spr` é bruto (sem compressão): 24 bytes de tabela, depois linhas de 8 bits com largura do quadro (640), índice 0 transparente,
  paleta de 96 cores com índice−1. O banco `gradient` (segundo SPR) tem tabela de camadas e ainda não foi decodificado.
- `gradient.spr` do `Level.dir` (22/12): não é um céu. É uma lista de quadros pequenos brutos (12 bytes por registro: deslocamento u32 e caixa x0,y0,x1,y1;
  24×8, 24×10, … até 60×60, sem compressão), provavelmente uma animação de cenário. O degradê do céu do GOG deve ser gerado em execução;
  o céu do motor continua uma aproximação até medirmos as cores numa captura do GOG.
- Interface do GOG (captura de treino, 22/12; só observação, nada copiado): mensagem do turno em cima com texto contornado, "1-UP : 9 Sec"; vento como seta
  com número no mapa; placa da equipe embaixo ao centro (rótulo "1-UP", bandeira, barra branca com borda preta); caixa do relógio do turno embaixo à
  esquerda (número grande, borda vermelha) com o tempo total acima; barra de vento embaixo à direita (caixa preta com divisória central).
  O motor já tem placas de equipe e o relógio nesses lugares (fonte única, números pequenos); faltam fonte grande, bandeira, mensagens contornadas e vento em seta.
  Céu (tema do treino): degradê em faixas, de baixo contraste, de ~(70,66,92) no topo a ~(88,65,62) perto do horizonte; o degradê é por tema.
- `grass.img` do `Level.dir` (22/12): 136×16, duas peças. Esquerda (colunas 0–63): borda de topo ondulada (4 linhas) e 8 linhas opacas; direita
  (colunas 64–127): borda de baixo ondulada. O motor usa as 8 linhas opacas como capa de 8 px no topo do terreno. A borda de baixo e as
  pontas onduladas ainda não são usadas (a forma vem da máscara do terreno). `bridge*.img` (64×19, 64×50, 64×49) ainda não usados.
- Seta de vento: o banco 45 (`arrow`) do `Gfx.dir` não é a seta (38×38, uma bomba no canto). O indicador do GOG (caixa preta com a força e seta vermelha) é desenhado pelo motor com primitivas.
- Borda de baixo do terreno (22/12): a peça direita do `grass.img` (colunas 64–127, 8 linhas opacas) reveste faces voltadas para baixo até 8 px da borda,
  incluindo o fundo do mundo; as pontas onduladas e as pontes (`bridge*.img`) ainda não entram.
- Barril pelo REA (23/12), sem resultado: `WA.exe` tem as strings `oildrum.spr`, `oildrum1..4.spr` (0x665588, 0x665654…) e `OilDrumImpact` (0x66a6f0) sem referências
  diretas de código; o ponteiro de `oildrum1.spr` está numa tabela de nomes de sprites em `.data` (0x6aeff8), indexada por id, também sem referência
  direta. Achar a função do barril por essa via exige seguir a tabela até o id e depois os usos do id. O caminho mais curto continua sendo uma partida
  gravada do GOG com barril e o ponto de parada na rotina de cratera (0x57c820).
- Medida de barril e mina, o que se descobriu (23/12, ainda sem raio):
  - O esquema (`SCHM`, bloco embutido nas gravações, 36 bytes de cabeçalho depois da versão) escolhe só o **tipo** de objeto no byte 17
    (0 nenhum, 1 minas, 2 barris, 5 ambos; Beginner=1, Blast Zone=2, Intermediate/Pro/Tournament=5) e o tempo do pavio da mina no byte 18; a
    **quantidade** de objetos vem do mapa (textos `H_OBJECTS` e `HOLECOUNT`). As gravações do laboratório já usam o esquema Intermediate (tipo 5).
  - A cratera é desenhada por um tratador de mensagens do terreno em `FUN_00506120` (0x506120): nas mensagens 0x1c e 0x76 o raio vem na
    mensagem (`param_4[4]`, posição em `[1]` e `[2]`). Quem calcula o raio do barril e da mina é quem **envia** essa mensagem, e a rotina 0x57c820
    só é chamada por tabela virtual (0x66b210), sem chamador direto.
  - `OilDrumImpact` (0x66a6f0) é o nome do som de impacto do barril no chão (tabela de nomes de sons em 0x6af6fc), não leva à explosão.
  - A única partida real do usuário (`User/Games/…Quick CPU….WAgame`, 6,9 KB) é curta e não deve ter explosão de objeto.
  - Próximo passo concreto: no gdb, parar em 0x506120 numa partida longa de CPU (ou injetar a mensagem 0x1c) e ler `param_4[4]` quando o autor
    da mensagem for um barril ou mina; ou enumerar a árvore de tarefas ao iniciar e achar as classes dos objetos pelo vtable.
- Causa de nunca ter aparecido barril ou mina no laboratório (23/12): a árvore de tarefas gravada no tick 0 de `gog-s127r` tem só worms (tipo 18 ×8),
  equipes e terreno; **não há tarefa de objeto**. Os mapas das gravações têm quantidade de objetos zero (a quantidade vem do mapa, não do esquema).
  Para medir, é preciso uma gravação cujo mapa tenha objetos (o cabeçalho do mapa fica logo depois do bloco `SCHM`, ainda não decodificado) ou
  uma partida ao vivo com um mapa gerado com objetos; só então o gdb em 0x506120 pode ver a explosão de um barril ou mina.
- Cabeçalho do mapa pelo REA (23/12): o leitor de gravações é `FUN_00462df0`. Depois do bloco `SCHM` ele lê a semente (4 bytes), dois bytes
  (`DAT_0087250c`, `DAT_00872508`), um nome de mapa com prefixo de tamanho (vazio = mapa gerado), um byte e 13 sinalizadores de vaga, e então as equipes.
  `FUN_004a1260` grava `DAT_00872508 = DAT_0088e3fc / 20` (0 a 12). Pôr 8 nesse byte (deslocamento 266 do `pc-s127`) deu a mesma árvore de tarefas do tick 0
  (sem objetos): ele não é a quantidade de objetos. A contagem continua desconhecida; mapa gerado provavelmente a decide na geração, não na gravação.
  Conferido em todos os 221 ticks registrados (não só no tick 0): os tipos de tarefa e suas quantidades máximas são idênticos aos de `gog-s127r`.
  `DAT_0088e3fc` vem de um campo de diálogo multiplicado por 100 (`FUN_00429830`, em 0x429830); a ligação dele com a quantidade de objetos não foi provada.
  Próximo caminho: partida ao vivo pela interface do GOG com objetos ligados no mapa, ou achar quem cria as tarefas de mina e barril.
  Mina pelo REA (23/12), sem resultado: `mineon.spr` (0x66768c) e `MineArm` (0x66a88c) não têm referência direta; `mineon.spr` aparece em duas tabelas de
  nomes em `.data` (0x6ad480 e 0x6af178), também sem referência de código na base nem no deslocamento do índice 44 (0x6af0c8). Falta seguir a tabela pelo
  acesso indexado (ou usar um ponto de parada na criação de tarefas) para chegar à classe da mina e do barril.
- Dinamite e míssil guiado (23/12): nenhuma gravação do laboratório os usa (o `pc-shot.WAgame` é a partida do usuário). O caminho viável é gravar uma
  partida nova com `engine/tools/lab_live_controller.py` (host headless, entrada por teclas e cliques) e reproduzi-la no GOG com o ponto de parada
  em 0x506120. O controlador só dispara a arma padrão com a tecla 0x39; a escolha de arma (cliques no painel, variável `CLK`) nunca foi documentada
  e é o que falta descobrir. `make_scheme_lab.py` já dá munição a todas as armas.
