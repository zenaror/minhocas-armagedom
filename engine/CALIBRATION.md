# Calibração e diferenças aceitas

O motor não copia código nem dados de nenhum jogo. Os números abaixo são
próprios e ajustáveis; diferenças em relação a uma referência são aceitas desde
que registradas e medidas.

## Constantes da simulação (regras 9; regras 1 a 8 mantêm os valores antigos)

| Grandeza | Valor | Onde |
| --- | --- | --- |
| Passo | 1/60 s | `tick_seconds` |
| Gravidade | 300 px/s² (190 nas regras ≤ 8) | `gravity_for` em `src/world.cpp` |
| Vento | -12..12 por turno, ×25 px/s² nas regras 9 (×1 antes) | `start_turn`, `wind_scale_for` |
| Raio do soldado | 9 px | `unit_radius` |
| Turno / estabilização | 20 s / 2 s | `turn_duration`, `settle_duration` |
| Armas | velocidade, raio, dano | `weapon_spec` (`weapon_info` para leitura) |

## Impressão digital balística

`artillery_calibrate [regras]` imprime um CSV por arma, ângulo (15–75°) e
potência (~0,5 e ~1,0): velocidade inicial, ápice e posição relativa à boca aos
30/60/90/120 ticks, mais a duração até a primeira explosão. É independente do
terreno enquanto o tiro está no ar (linhas com poucos ticks terminaram no
relevo). `tests/calibration_rules7.csv` fixa a tabela das regras 7 e o teste
`artillery_calibration` falha se ela mudar; mudar física exige nova versão de
regras e nova tabela, nunca recalcular para esconder divergência.

## Como comparar com uma referência

1. Capturar a referência (laboratório Wine em `build/pc-decomp-lab`, Xvfb,
   traces de estado ou REA) com a mesma grade: arma, ângulo, potência, vento.
2. Converter posições para px do mundo 960x540 e relativas à boca; comparar com
   o CSV do motor coluna a coluna.
3. Registrar a diferença por arma (razão de alcance e de ápice). Ajustar
   `gravity`, a velocidade da arma ou o raio/dano em `weapon_spec` sob uma nova
   versão de regras; rodar `artillery_golden --print` e fixar os novos hashes
   como regras novas.

Limites: os logs de evento já coletados trazem só tempos, não posições; a
comparação quantitativa ainda depende de capturar traces de estado. Nada aqui
afirma equivalência com qualquer outro jogo.

## Medições de referência já feitas

**Queda livre de unidades (laboratório Wine, `state.jsonl`, ticks 1500–2400, amostra a cada 5 ticks).**
`tools/fall_probe.py` mede a segunda diferença da posição vertical em ponto
fixo 16.16: 14 janelas consecutivas dão exatamente 6,0 px por (5 ticks)², ou
seja **0,24 px/tick²** na escala da referência. O motor usa 190 px/s² a 60 Hz =
0,0528 px/tick² no mundo 960x540. A referência tem mundo mais largo (coordenadas
acima de 1600 px) e a taxa de tick dela não foi medida aqui, então a razão
direta (~4,5x) não é a diferença real; falta fixar a escala (largura do mapa e
tick por segundo) antes de ajustar `gravity`. Diferença aceita e registrada; não
alterada.

**Taxa de tick da referência: 50 Hz (inferida).** O log de eventos do mesmo
jogo marca em tempo de jogo: o time azul dispara em 30,58 s e perde o controle
em 33,48 s. No trace, a queda das unidades começa no tick 1640 e a segunda
sequência termina por volta de 1710. A 50 Hz o disparo cai no tick ~1529 e a
perda de controle no ~1674, coerente com a queda em 1640–1670; a 60 Hz o
disparo cairia no tick ~1835, depois da queda, o que é impossível. Evidência
indireta (um evento), não medição direta.

**Comparação de gravidade (diferença aceita, não ajustada).** Com 50 Hz, a
referência cai a 0,24 px/tick² x 2500 = **600 px/s²** nas coordenadas dela. O
mundo dela é mais largo que o nosso (x chega a ~2155 no trace; a largura exata
do mapa não foi medida). Se o mapa for o dobro do nosso, equivale a ~300 px/s²
em 960x540, contra 190 px/s² do motor: o motor cai cerca de 0,63x mais devagar
que o escalonado. Tolerância adotada: diferença de sensação aceita enquanto não
houver medição de alcance de projétil; se for ajustar, mudar `gravity` e as
velocidades das armas juntos sob uma nova versão de regras e comparar com a
tabela de `artillery_calibrate`.

**Dano por disparo (diferença aceita, não ajustada).** Em 24 logs de eventos do
laboratório, tomando só os turnos com um único disparo e somando o "Damage
dealt" seguinte (todas as unidades atingidas): Bazooka 113 turnos, mediana 43,
mínimo 8, máximo 128; Granada 24 turnos, mediana 40, máximo 100 (as unidades
partem de 100 de vida). Nos 199 disparos de 30 partidas 3x3 do motor (regras 8,
IA de busca exaustiva), a mediana é 100: o motor derruba quase sempre uma
unidade por disparo, cerca de 2,3x o dano mediano da referência. Os dois lados
não são idênticos (a IA do motor mira por busca exaustiva; os logs misturam
jogadores humanos e CPU nível ~5), então o número indica a direção, não um fator
exato. Botão de calibração: `damage` e `radius` em `weapon_spec`
(`src/world.cpp`), sob nova versão de regras.

**Tiro denso capturado no Wine (50 Hz confirmado).** O replay "stone" tem 15421
ticks e dura 5:08,44 no log: 15421/308,44 = 50,0 Hz, o que confirma a taxa. A
captura `state-reference/gog-shot` (cópia do harness `gog-full`, executada sob
Xvfb com o prefixo Wine isolado e uma cópia do replay no diretório de trabalho,
sem tocar a instalação original) acrescenta ao trace uma leitura por tick das
tarefas de tipo 11 (projéteis). Dois tiros apareceram: um explodiu no tick 732
(o log marca 14,64 s = tick 732) e um segundo voou do tick 1576 ao 1635.
`tools/shot_probe.py` resume o segundo, sem expor dados brutos:

| Grandeza (tiro de bazuca, ticks 1576–1635) | Referência | Motor (regras 8) |
| --- | --- | --- |
| Gravidade | 0,24 px/tick² = 600 px/s² (igual à das unidades) | 190 px/s² |
| Aceleração horizontal constante (vento do turno) | −0,257 px/tick² | vento ±12 px/s² |
| Velocidade inicial (carga desconhecida) | 12,06 px/tick = 603 px/s, a 57,8° | 60–500 px/s |
| Voo | 59 ticks (1,18 s), ápice 222 px acima da boca | — |

Leitura: o projétil cai com a mesma aceleração da unidade, como no motor, e a
referência tem vento fortíssimo em relação à gravidade neste turno (razão ~1,07
contra ~0,06 do motor); o vento medido é de um único turno e não indica o
máximo. A razão velocidade/gravidade da amostra é ~1,0 s (alcance plano
v²/g ≈ 606 px na escala dela), contra 2,6 s do motor (500²/190 ≈ 1316 px em um
mundo de 960): com a carga desconhecida isto é um limite inferior do alcance
máximo da referência, não uma igualdade. Diferenças aceitas e não ajustadas;
próximos passos de calibração: capturar outros tiros (a carga e o vento do
turno também podem ser lidos), medir a largura do mapa e então reescalar
`gravity`, vento e velocidades sob nova versão de regras.

Ainda sem medição: carga/potência de cada tiro, vento por turno, raios de
explosão e largura exata do mapa.

## Recalibração aplicada: regras 9

Captura completa do replay "stone" (15421 ticks, `state-reference/gog-shots-full`,
mesmo procedimento da captura densa) e o retângulo de colisão do mapa dela,
**1920x696**, fixam a escala: o motor tem metade da largura (960), então:

| Grandeza | Medido (referência, 50 Hz) | Escalado para 960 | Regras 9 |
| --- | --- | --- | --- |
| Gravidade (unidade e projétil) | 600 px/s² | 300 px/s² | 300 |
| Vento nos tiros amostrados (3 turnos: −0,257, +0,171, 0 px/tick²) | até 643 px/s² | até ~320 px/s² | 25 px/s² por ponto, ±300 |
| Velocidade de lançamento (3 tiros) | 603, 747, 984 px/s | 300–490 px/s | 60–500 (inalterado: o teto já casa) |
| Alcance plano a plena carga, v²/g | 984²/600 ≈ 1614 px de 1920 (84 %) | — | 500²/300 ≈ 833 px de 960 (87 %) |
| Dano por disparo (mediana) | 43 (bazuca), 40 (granada) | — | 48 nas partidas da IA (era 100) |

Ajustes junto da gravidade, para manter as alturas: salto −111 → −140 px/s,
empurrão da explosão 70 → 88, arremesso da dinamite ×1,25; danos das armas a
45 %. O raio de explosão não foi medido e ficou igual. As regras 1 a 8 e todos
os seus hashes não mudaram; a tabela `calibration_rules9.csv` fixa as regras 9
(teste `artillery_calibration_9`). Limites: a carga de cada tiro não foi lida
(só a velocidade resultante), o vento vem de 3 turnos, e a escala vertical (696
contra 540) não foi aplicada.

## Regras 10: raios de explosão a 60 %

Medidas em torno de três impactos de bazuca (alvos das próprias capturas): uma
unidade a 58,3 px do ponto de impacto foi afetada e outra a 191,7 px não (as
demais afetadas ficaram a 39–47 px), em px da referência (mapa 1920 de largura).
Isso só fornece limites (alcance de efeito entre 58 e 191 px, ou 29–96 px aqui),
mas os raios antigos davam alcance de 62 px (shell: 53 + 9) em 960, o dobro em
proporção ao mundo. As regras 10 multiplicam o raio de todas as armas por 0,6
(shell 53 → 32; alcance de efeito 41 px). O limite inferior medido (29 px) e o
superior (96 px) são respeitados; o valor exato continua em aberto. Dano mediano
por disparo nas partidas da IA com as regras 10: 45 (referência: 43).

## Lacunas fechadas como diferenças aceitas (regras 10)

- **Carga por tiro (superada, ver abaixo: medida e confirmada).** Os objetos de projétil do trace só trazem posição e
  velocidade; o campo de carga não aparece no registro lido, então não dá para
  separar carga de velocidade. Os três lançamentos (603, 747, 984 px/s) foram
  tratados como pontos de velocidade: o maior, escalado a 0,5, dá 492 px/s e
  coincide com o teto do motor (500 px/s a plena carga). Aceito: a faixa de
  velocidades do motor cobre a medida; a curva de carga do motor (linear, 0,17–1)
  não foi comparada ponto a ponto.
- **Escala vertical.** O mapa da referência é 1920×696 e o do motor 960×540: a
  escala horizontal é 0,5 e a vertical 0,78. O motor usa uma escala única
  (gravidade e velocidades reduzidas a 0,5), porque mundos de proporção diferente
  não permitem as duas ao mesmo tempo. Efeito: arcos um pouco mais achatados que
  os da referência. Aceito e calibrável pelas constantes `gravity_for`,
  `wind_scale_for` e `radius_for` em `src/world.cpp`, sob nova versão de regras.
- **Raio de explosão.** As partículas de destroços (tipo 24) usam um layout de
  campos diferente do das unidades e não deram um raio confiável; ficam valendo
  apenas os limites dos três impactos (29–96 px escalados) e o raio de 0,6× das
  regras 10. Aceito até haver leitura do terreno escavado.

### Carga por tiro: medida

Alterando o trace para despejar o objeto inteiro da minhoca (0x1ac bytes, captura
`gog-charge`, só números derivados aqui), o dword 12 do objeto vale 2 em
repouso e 3 enquanto a carga é mantida, voltando a 2 no disparo (o dword 92 vai
de 1 a 0 no mesmo tick). A duração em estado 3, com amostras de 5 ticks (±5):

| Tiro | Ticks de carga | Velocidade de saída | Velocidade / tick de carga |
| --- | --- | --- | --- |
| 1 | 45 | 12,06 px/tick | 0,268 |
| 2 | 55 | 14,95 px/tick | 0,272 |
| 3 | 75 | 19,68 px/tick | 0,262 |

A velocidade cresce linearmente com o tempo de carga, ~0,267 px/tick por tick
(667 px/s por segundo de carga a 50 Hz; 333 px/s por segundo na escala do
motor). O motor carrega 0,012 de potência por tick a 60 Hz e a bazuca equivalente
(shell, 440 px/s) dá 317 px/s por segundo de carga: 5 % abaixo da referência,
dentro do erro de amostragem (±10 %). A curva de carga do motor fica, portanto,
confirmada, sem alteração. O teto de carga da referência não apareceu (o tiro 3
ainda crescia aos 75 ticks); o do motor é 1,39 s.


### Raio de explosão: medido pela cratera

Lendo a máscara de colisão do terreno antes (tick 1630) e depois (tick 1650) do
primeiro impacto de bazuca (captura `gog-crater`, região 200×220 px em torno de
(1607, 210)): 5258 pixels sólidos removidos, nenhum adicionado, cratera irregular
de ~130 px de largura na parte mais larga. O ponto de impacto estava no ar, sobre
o terreno, então só metade do disco atingia terra: área total estimada
≈ 2 × 5258 → raio equivalente 41 px (só o removido) a 58 px (disco completo).
Na escala do motor, 20 a 29 px; o `shell` das regras 10 tem 32 px (0,6 × 53),
ao redor de 10 % acima do limite superior medido. Dentro da tolerância de uma
única amostra com contorno irregular; sem mudança de regras. O limite superior de
alcance de dano (58 px afetado, 191 px não) também é respeitado.

### Escala vertical: medida e fechada

A referência trabalha em pixels isotrópicos: a gravidade de unidades e projéteis
(0,24 px/tick², eixo y) e o vento (0,257 px/tick², eixo x) estão na mesma unidade,
e o ângulo de lançamento calculado de (vx, vy) sem reescala por eixo (57,8°,
149,8° e 79,4° nos três tiros) cai em ângulos válidos de mira. Logo a física da
referência é isotrópica; os 696 contra 1920 do mapa são só a proporção do mundo,
medida no retângulo de colisão. Reduzir a física do motor por um único fator
(0,5 em ambos os eixos, mundo 960×540) preserva essa isotropia e os tempos de voo
(v/g constante). Reescalar só o eixo y (0,78) a quebraria. Mantido.

### Amostras adicionais de cratera (contagem de pixels sólidos)

Nova captura do replay completo (`gog-all`), contando os pixels sólidos da
máscara de colisão (1920×696) nos ticks de interesse. Só números derivados:

| Evento | Pixels removidos | Raio equivalente (só o removido) |
| --- | --- | --- |
| Primeiro disparo (tick 732, parte baixa do terreno) | 3522 | 33 px |
| Tiro 1 (tick 1635, no ar sobre o terreno) | 5243 | 41 px |

Dois impactos dão 33 e 41 px de raio equivalente, ou 17 e 20 px na escala do
motor, com a ressalva de que o terreno cobre só parte do disco. Com o disco
completo a estimativa fica entre 33–58 px (ref), 17–29 escalados, contra 32 do
shell das regras 10: a ordem de grandeza está confirmada e o valor exato segue
sendo uma diferença aceita (±10 %). Os tiros 2 e 3 estão em outras janelas de
amostragem e não deram diferença limpa (outros efeitos de terreno entre as duas
amostras), então a evidência de raio continua sendo de dois impactos.

### Replays disponíveis do GOG: esgotados

Os dois outros replays do GOG em disco (a partida "Quick CPU" de 17/12 e o
treinamento de 21/12) foram capturados com o mesmo procedimento e terminam em 93
ticks, sem disparos. O replay "stone" (5 disparos) é, portanto, a única fonte de
tiros do GOG disponível; carga (3 tiros), raio (2 impactos), gravidade e vento
saem dele. Ampliar a evidência exige gravar novas partidas no GOG, o que depende
do Operador. Os demais valores seguem como diferenças aceitas e calibráveis.

## Teto de carga medido e regras 11

Uma partida nova do GOG gerada pelo host roteirizado (treino "Grenade skills
grade 1", Espaço segurado até o disparo automático) e capturada no Wine
(`gog-ceil`, 692 ticks): o estado do objeto da minhoca (dword 12) fica em 3 do
tick ~122 ao ~207, ou seja **cerca de 85 ticks (1,7 s a 50 Hz) até a carga
máxima**, e o projétil sai a **24,0 px/tick = 1200 px/s** (vx; vy começa em 0,
com a gravidade de 0,24 px/tick² já medida). Consistente com a curva linear
medida na bazuca: 0,267 × 85 ≈ 23 px/tick (diferença de 6 %, granada). Escalado
a 0,5, a velocidade máxima é 600 px/s e a inclinação 338 px/s por segundo.

O motor tinha teto de 1,39 s e 500 px/s. As **regras 11** passam o teto de carga
para 1,7 s (passo de 1/(1,7·60) por tick) e multiplicam a velocidade de saída por
1,15 (shell: 575 px/s no máximo, inclinação 338 px/s por segundo, a medida). O
dano mediano por disparo da IA fica em 45; regras 1–10 inalteradas; 27 cenários
novos e `calibration_rules11.csv` (CTest 12/12). Limite: a medida do teto é de
um disparo de granada (±5 ticks) e vale como estimativa para as demais armas.

### Três disparos de granada a mais (cargas de 40, 80 e 85 ticks)

Mesmo procedimento (host roteirizado, Espaço solto em quadros diferentes,
captura no Wine; `gog-hold1960`, `gog-hold2040`, `gog-hold2150`):

| Carga mantida (estado 3) | Velocidade de saída |
| --- | --- |
| ~40 ticks (125..165) | 11,51 px/tick (inclinação 0,29 por tick) |
| ~80 ticks (120..200), solto | 24,02 px/tick (teto) |
| ~80 ticks (125..205), solto | 24,00 px/tick (teto) |

Com o disparo de 85 ticks anterior (24,0), **três disparos independentes
estacionam em 24,0 px/tick** a partir de ~80 ticks, o que confirma o teto
(carga automática ao máximo em 1,6–1,7 s, saída de 24 px/tick) e a inclinação
linear (0,26–0,29 px/tick por tick) que sustentam as regras 11. A medida do
raio por contagem de pixels não funcionou nesses disparos: a granada de treino
não detona dentro da janela da captura. Raio (2 impactos) e escala vertical
(3 tiros) seguem como estavam.

Verificação adicional do raio com granada de treino: a contagem de pixels
sólidos fica constante em 11194 de 190 a 520 ticks (a fase de treino tem só uma
plataforma pequena e o disparo a 1200 px/s sai do mapa, caindo na água, sem
tocar terreno). Esse treino não serve para medir raio; o raio segue em 2
impactos de bazuca do replay "stone".

### Tentativa de mais impactos: fase "Artillery Range" (sem resultado)

O host roteirizado chega ao "Artillery Range" (treino com terreno amplo e alvos)
clicando 4 vezes na seta de disciplina a partir do "Basic Training". Uma partida
de 893 ticks capturada no Wine não teve nenhum disparo em voo (o único objeto de
projétil ficou parado) e o terreno ficou constante em 695595 pixels sólidos:
sem cratera. As janelas de carga (estado 3) nos ticks 125–150, 275–405 e
650–735 não correspondem aos Espaços roteirizados por número de quadro (40, 60,
80, 30 e 50 quadros), então a relação quadro→tick do host não é constante e o
roteiro por quadros não acerta o disparo. Fechar isso exige um controlador que
envie as teclas por tick lido do traço (`RECOMP_LIVE_INPUT`). Raio e escala
vertical seguem com as amostras anteriores.

### Controlador por tick e segunda tentativa no Artillery Range

`tools/lab_live_controller.py` envia teclas ao host recompilado (`RECOMP_LIVE_INPUT`)
conforme o tick lido do traço; a latência é de dezenas de ticks (o traço tem
buffer de bloco), então as durações pedidas viram 40–115 ticks reais e só a
captura no Wine as mede. Com mira para cima, 8 cargas de 40 a 85 ticks produziram
projéteis a 14,7–23,4 px/tick (vertical), em linha com a curva medida (teto 24),
mas os objetos de tipo 11 dessa fase persistem 150 a 1500 ticks e o terreno ficou
fixo em 695595 pixels: nenhum deles detonou no terreno da captura. Sem cratera
nova, o raio segue em 2 impactos e a escala vertical em 3 tiros.

### Controlador com pseudo-terminal e quatro cargas novas

O traço do host passou a sair por um pseudo-terminal (stdio com buffer de linha),
então o controlador vê cada tick na hora e as teclas saem no tick pedido
(`tools/lab_live_controller.py`). Quatro disparos no Artillery Range, capturados
no Wine (`gog-live6`), com a carga medida pelo estado 3 do objeto da minhoca:

| Carga (ticks) | Velocidade de saída (px/tick) | Por tick de carga |
| --- | --- | --- |
| 20 | 4,79 | 0,24 |
| 30 | 7,98 | 0,27 |
| 45 | 12,77 | 0,28 |
| 60 | 17,56 | 0,29 |

A velocidade cresce linearmente (~0,27–0,29 px/tick por tick) e se junta aos
pontos de bazuca (45, 55, 75 ticks) e de granada (40, 80, 85): onze disparos no
total, todos na mesma reta até o teto de 24 px/tick, o que sustenta a curva de
carga das regras 11. O projétil dessa fase quica, para a ~377 px e some ~150
ticks depois sem detonar em terreno (nenhuma partícula de tipo 24 e o terreno
fixo em 695595 pixels), então não há cratera: raio (2 impactos) e escala
vertical (3 tiros) seguem como estavam.

## Raio de explosão medido por crateras no "Quick CPU": regras 12

Com o controlador por pseudo-terminal (`tools/lab_live_controller.py`) a partida
rápida do GOG ("Quick CPU") passou a produzir disparos reproduzíveis: o jogador
dispara no tick pedido contra o terreno ao lado e o projétil explode quase no
mesmo instante. Cinco partidas independentes (cargas de 25, 40, 55, 70 ticks e a
primeira), capturadas no Wine contando os pixels sólidos da máscara de colisão a
cada 5 ticks (`gog-q1`…`gog-q5`):

| Partida | Pixels removidos pela explosão |
| --- | --- |
| q1 | 3969 |
| q2 (carga 25) | 3969 |
| q3 (carga 55) | 3969 |
| q4 (carga 70) | 4057 |
| q5 (carga 40) | 3882 |

Variação de ±2 %: a cratera é a mesma, independente da carga, como se espera de
uma explosão de raio fixo. Para o formato, a máscara antes e depois da primeira
(região 400×260 px, `gog-q1reg`): 3983 px removidos, caixa de 128×60 px, e dentro
de um raio de 30 px em torno do centro 93 % do sólido some, 79 % em 40 px, 68 %
em 50 px: o raio do efeito fica por volta de 50 px na referência (mapa de 1920),
isto é, **25 px na escala do motor**. Junto da primeira estimativa (41–58 px) a
faixa é 40–58 px, centro 50.

O shell das regras 10/11 tem 32 px (0,6 × 53). As **regras 12** passam o fator
para 0,5 (shell 26,5; mortar 36; charge 32), dentro da faixa. Dano mediano por
disparo da IA: 43 (referência 43). Regras 1–11 inalteradas; 27 cenários novos e
`calibration_rules12.csv`; CTest 13/13.

## Escala vertical: teste direto com sete disparos (ângulos de 0° a 79°)

Se a referência escalasse o eixo vertical de forma diferente do horizontal
(696 contra 1920 de mapa, razão 0,78 contra 0,5), a velocidade por tick de carga
dependeria do ângulo: tiros quase verticais teriam módulo diferente dos
horizontais. Velocidade de saída por tick de carga (carga lida do estado 3 do
objeto da minhoca), com o ângulo medido do próprio vetor:

| Disparo | Ângulo | Carga (ticks) | Saída (px/tick) | Por tick |
| --- | --- | --- | --- | --- |
| stone 1 | 57,8° | 45 | 12,06 | 0,268 |
| stone 2 | 30,2° | 55 | 14,95 | 0,272 |
| stone 3 | 79,4° | 75 | 19,68 | 0,262 |
| live6 a | 4,1° | 30 | 7,98 | 0,266 |
| live6 b | 1,5° | 45 | 12,77 | 0,284 |
| live6 c | 0,3° | 60 | 17,56 | 0,293 |
| live6 d | 8,5° | 20 | 4,79 | 0,239 |

Média dos disparos de 30° ou mais: 0,267; média dos de até 9°: 0,270. A razão é
0,99, e não 0,78 como seria com o eixo vertical comprimido; não há tendência
com o ângulo. A física da referência é isotrópica e a escala única do motor
(0,5 nos dois eixos) está sustentada por sete disparos em ângulos de 0° a 79°,
além da gravidade vertical e do vento horizontal na mesma unidade. Item fechado.

## Crateras em geometrias diferentes: correção do raio (regras 13)

Para sair do mesmo mapa e da mesma posição, o controlador caminhou com o atirador
para a esquerda (30 e 70 ticks) e para a direita (40 e 90 ticks) antes do disparo
(`gog-w11`…`gog-w14`, máscara de colisão inteira antes e depois, só números):

| Partida | Pixels removidos | Caixa (largura × altura) |
| --- | --- | --- |
| q1 (posição original) | 3983 | 128 × 60 |
| w11 (esquerda 30) | 3392 | 110 × 56 |
| w12 (esquerda 70) | 1957 | 78 × 45 |
| w13 (direita 40) | 3297 | 110 × 115 |
| w14 (direita 90) | 3034 | 97 × 52 |

A área varia de 1957 a 3983 com a geometria, como deve ser: ela depende de quanto
do disco cai em terra. A extensão, não: uma explosão circular não remove nada mais
largo que o seu diâmetro, então a maior caixa (128 px) dá **raio ≥ 64 px** na
referência (≥ 32 px aqui), e a de 115 px de altura confirma ≥ 57. A estimativa
anterior (≈ 50 px, fração removida dentro de círculos ao redor do centroide) estava
enviesada pelo centroide e abaixo desse limite inferior; as regras 12 (fator 0,5,
shell 26,5) ficaram, portanto, abaixo do mínimo medido.

As **regras 13** voltam ao fator 0,6 (shell 32; mortar 43; charge 38), que é o
raio mínimo medido e o valor das regras 10 e 11. Dano mediano por disparo da IA:
45 (referência 43). Regras 1–12 inalteradas (as regras 12 seguem fixadas por
golden e tabela como registro do passo); 27 cenários novos e
`calibration_rules13.csv`; CTest 14/14. Limite: o raio exato ainda pode ser maior
que 64 px (a medida dá um piso, não um valor); como o dano e o raio do motor foram
calibrados juntos (mediana de dano 45 contra 43), manter 0,6 é o ponto de menor
extrapolação.

### Arma e dano das partidas do Quick CPU

Os registros de evento do GOG (`/getlog`) confirmam "Player One fires Bazooka" em
todas as partidas do controlador. Dano com um disparo: 46 + 8 (q1), 55 + 2 (w11)
e 37 (w13), máximo de 57 em um alvo a ~40 px do centro da cratera, junto com as
medianas anteriores (43 na bazuca). A mediana do motor (45) cai dentro dessa
faixa de 37–57. O alcance de dano em função da distância não pôde ser extraído
(a posição exata do centro de cada explosão não está no traço), então o raio
continua sendo o piso de 64 px medido pelas crateras.

## Ajuste de disco às crateras: raio medido, regras 14

O piso de 64 px das regras 13 vinha da largura máxima da caixa (128 px no q1,
115 px de altura no w13). Isso supõe que cada cratera é um único disco. Um ajuste
de disco às máscaras inteiras (`tools/crater_disc_fit.py`: para cada centro
candidato, o raio mínimo que cobre 97 % dos pixels removidos e o raio máximo que
não engole mais de 3 % do sólido restante) dá:

| Partida | Removidos | Raio viável (px, referência) |
| --- | --- | --- |
| w11 | 3392 | 48–58,5 (centro 52) |
| w14 | 3034 | 46–51,6 (centro 50) |
| w12 | 1957 | 34–55 (cratera cortada pela borda do mapa/terreno) |
| w13 | 3297 | nenhum disco: não circular (115 px de altura: mais de um evento/queda de terreno) |

Duas crateras limpas fecham em 46–58 (centro 50) e a terceira é compatível. Ou
seja, as caixas largas eram crateras não circulares, não o raio da explosão, e as
regras 13 estavam acima do medido; as regras 12 (0,5, 53 px na referência) já
estavam dentro da faixa, só que justificadas por um método enviesado. As **regras
14** voltam ao fator 0,5 com a justificativa do ajuste de disco (shell 26,5;
mortar 36; charge 32). Regras 1–13 inalteradas; 27 cenários, `calibration_rules14.csv`,
CTest 15/15. Limite: o ajuste usa três crateras e a mesma arma (bazuca); as demais
armas seguem por escala relativa ao shell.

Verificação das regras 14: dano mediano por disparo da IA = 43 (44 nos disparos que
acertam; 810 disparos, 736 com dano), igual ao 43 da referência. As menções a
"45" acima valem para as regras 10, 11 e 13.

### Diferença aceita: raios das demais armas

Só a bazuca produziu crateras reproduzíveis na referência; os raios das outras
armas permanecem proporcionais ao do shell (razões das regras 1–3). É uma
diferença aceita e calibrável: trocar `radius_for`/a tabela de armas por novas
medições exige apenas uma nova versão de regras, sem tocar nas fitas anteriores.

## Quadro final: valor do motor, evidência e tolerância (regras 14)

| Grandeza | Motor | Referência (GOG, Wine) | Evidência | Tolerância aceita |
| --- | --- | --- | --- | --- |
| Passo da simulação | 60 Hz | 50 Hz | contagem de ticks do replay "stone" (15421) | tempo de voo normalizado por escala de gravidade; ±0 (diferença de design, declarada) |
| Gravidade | 300 px/s² | 600 px/s² na escala 1:2 do mapa | trajetórias de unidades e projéteis | ±5 % |
| Vento | ×25 | mesma unidade da gravidade | 3 disparos (−0,257, +0,171, 0) | ±10 % |
| Velocidade por tick de carga | 0,267 px/tick (escalado) | 0,24–0,29 | 7 disparos, 0–79° | ±10 %; sem dependência angular (razão 0,99) |
| Teto de carga | 1,7 s | ~80–85 ticks | 11 disparos | ±5 % |
| Velocidade máxima | 24 px/tick (ref) | 24,0 | 11 disparos | ±1 % |
| Dano por disparo (bazuca) | mediana 43 | 43 (37–57 observado) | 24 logs + 5 partidas Quick CPU | ±15 % na mediana |
| Raio da explosão (bazuca) | 26,5 px (ref 53) | 46–58 | ajuste de disco, 3 crateras | ±15 % |
| Escala vertical | 0,5 nos dois eixos | isotrópica | razão angular 0,99 em 7 disparos | ±5 % |
| Raio das demais armas | proporcional ao shell | não medido | — | diferença aceita; recalibrar com nova versão de regras |

Qualquer medida nova que saia dessas tolerâncias vira uma versão de regras nova;
as fitas anteriores não são recalculadas.

### Tentativa de escolher outra arma no GOG (sem sucesso)

O controlador ganhou eventos arbitrários (`EXTRA="tick@linha;..."`, por exemplo
`300@mouse 480 300 2 1`). Um clique direito no tick ~300 da partida rápida,
com quadros a cada 25 apresentações, não abriu o painel de armas em nenhum quadro
amostrado (a codificação do botão direito no `RECOMP_LIVE_INPUT` e a relação
quadro↔tick não foram resolvidas). O raio das demais armas segue como diferença
aceita; medi-lo precisa de uma seleção de arma que funcione no host.

Observação posterior: o host recompilado traz tratamento de mouse tanto por
mensagens de janela (`host mouse … hwnd/client`) quanto pelo dispositivo DirectInput
(`dinput … DIMOUSESTATE`); o jogo lê os botões em partida pelo DirectInput, e a
entrada ao vivo só foi validada para cliques de menu e teclas. É a hipótese mais
provável de por que o clique direito não abriu o painel. Próximo passo, se for
retomado: injetar o botão direito no estado DirectInput do host, não por mensagem
de janela.

Correção e avanço sobre a tentativa de escolher arma: o botão direito é `BTN=1`
(`mouse X Y 1 1` / `mouse X Y 1 0`), não 2; com ele o painel de armas abre (visto
em quadros a cada 10 apresentações, tick ~300 da partida rápida). Cliques de seleção
(`BTN=0`) em coordenadas de tela não escolheram arma nos três testes seguintes
(os registros de evento seguiram mostrando "fires Bazooka"): o cursor do jogo move
por deltas DirectInput e o painel o ancora na borda direita, então a posição
absoluta pedida não corresponde à do cursor do jogo. Falta calibrar o mapeamento
posição→delta (ou usar as teclas de função F1–F12 do painel). O raio das demais
armas continua sem medida.

## Seleção de arma resolvida: teclas F1–F12; granada medida; regras 15

O painel de armas não precisa de mouse: as teclas de função do jogo (DIK F1 = 0x3b,
F2 = 0x3c, F3 = 0x3d, …) selecionam a arma, e repetir a tecla passa para a seguinte
do grupo. Os registros de evento confirmam: F2 → "Grenade (3 sec, min bounce)",
F2 duas vezes → "Cluster Bomb", F1 → "Mortar", F3 → "Shotgun". O controlador
aceita eventos de tecla por tick em `EXTRA="300@key 3c 1;304@key 3c 0"`.

Granada (partida rápida, disparo em 340–375, fusível de 3 s): cratera de 3900 px
(máscara inteira em 325 e 600), centro em (530, 163), todo o sólido dentro de 30
px removido; ajuste de disco: **raio 46,5–50,8 px na referência (centro 48)**,
igual ao da bazuca (46–58). A bomba de fragmentação gera várias crateras (não
circular) e o morteiro não alterou a máscara na janela (não explodiu em terreno
no intervalo capturado), portanto ficam sem medida.

O `charge` do motor (arremesso com fusível, a contrapartida da granada) estava com
raio-base 64 px, 25–35 % acima do medido. **Regras 15**: raio-base 50 px para o
`charge` (shell continua 53, já dentro de 46–58). Regras 1–14 inalteradas; 27
cenários novos, `calibration_rules15.csv`, CTest 16/16, dano mediano da IA 43
(igual à referência). Limites restantes: mortar (72) e as armas próprias sem
equivalente direto (burst, fragment, dynamite, missile, airstrike) seguem por
escala relativa; morteiro e bomba de fragmentação ficam para uma nova captura
(janela de tick maior para o morteiro; contagem de crateras para a bomba).

Morteiro: recapturado com a janela até o tick 900 e a mesma cratera esperada;
a máscara continua sem alteração (o disparo com a mesma carga e mira passa do
alcance útil do terreno), então o raio do morteiro permanece sem medida; só a
bazuca e a granada têm raio medido.

## Dinamite medida (F5): confirma o raio-base de 88 px; morteiro segue sem cratera

Dinamite colocada com F5 (`fires Dynamite` no registro de eventos), explosão por
fusível: cratera de **9858 px** (máscara 325→600), caixa 164 × 104, todo o sólido
dentro de 40 px removido. A largura de 164 px dá raio ≥ 82 px; o ajuste de disco
(97 % dos removidos) admite 70,8–115 px, melhor centro ≈ 103: o raio medido fica em
**≈ 82–104 px**, e o raio-base do motor para a dinamite (88 px, regras ≥ 10 com
fator 0,5 → 44 px) cai dentro da faixa. Nenhuma mudança de regras.

Morteiro (F1) com cargas de 12 e 20 ticks (além do 35 anterior): a máscara continua
sem alteração nas três capturas, então ele não pôde ser medido neste controlador
(provável impacto fora do mapa ou projétil que não detona no terreno da janela). Ficam
sem medida direta: morteiro, bomba de fragmentação (várias crateras), míssil guiado e
ataque aéreo (exigem alvo por mouse), `burst` e `fragment` (armas próprias). Radios
medidos no GOG: bazuca ≈ 52, granada ≈ 48, dinamite ≈ 82–104 (ref).

Morteiro com mira baixa (4 ticks para cima) e cargas de 12, 25 e 40 ticks: as três
capturas deram a mesma alteração, 1496 px removidos, caixa 60 × 39, não circular
(65 % do sólido em 30 px). O resultado idêntico e o formato mostram que o morteiro
do jogo se divide em vários fragmentos pequenos que explodem juntos, então um único
disco não descreve a cratera; ela só dá o piso de ~30 px por fragmento. O raio-base
do morteiro do motor (72) fica sem medida direta; é diferença aceita.

Painel de armas do Quick CPU (captura `p1`, botão direito no tick 300, quadros do
jogo ampliados): a grade mostra ícones só para armas com munição. A coluna do míssil
guiado na linha 1 aparece vazia (o cursor fica sobre a célula, sem ícone dentro) e
não há ícone de ataque aéreo. Isto explica por que F1×3 e F6 não selecionaram essas
armas: o esquema usado pelo Quick CPU provavelmente não as inclui. Medi-las exigiria
um esquema próprio com munição para elas, passado ao jogo pela interface, o que este
controlador não faz. Mortar, bomba de fragmentação, míssil guiado e ataque aéreo
seguem sem medida direta e escalados a partir da concha (diferença declarada). Esta
leitura do painel é visual, não uma contagem de munição.

Esquemas do jogo (leitura de bytes dos `.wsc` instalados, só números derivados): a
tabela de armas fica nos últimos bytes, 4 por arma, munição primeiro. A munição do
míssil guiado (índice 1) é 0 em Classic, Retro, Artillery e nas ligas, e 1–3 nos
demais. Isto é compatível com o painel sem míssil guiado, mas não identifica qual
esquema o Quick CPU carrega (o log não o nomeia). Para medir essas armas seria
preciso um diretório de laboratório com `User/Schemes` próprio (o original não se
altera), um esquema com munição para elas e a mira por mouse, ainda não resolvida.

Esquema de laboratório (`tools/make_scheme_lab.py`, controlador com `WA_EXE`): uma
cópia real da instalação (não symlinks, que derrubam o host) com todos os esquemas
regravados com munição 3 e atraso 0 para todas as armas. O painel passou a mostrar
as linhas F1–F12 completas: míssil guiado em F1 (junto de bazuca e morteiro), ataque
aéreo e ataque napalm em F6. Com F6 apareceu a mira de alvo no mapa, então a seleção
dessas armas funciona neste esquema. Ainda não resolvido: posicionar a mira. Os
comandos `mouse X Y` movem a câmera (rolagem pela borda) e não levam a mira a um
ponto conhecido; clique com delta zero também não disparou. Sem isso não há
cratera medida para ataque aéreo nem míssil guiado.

Mira por mouse, sondagem (captura `q5`, F6 + `mouse X Y 0 0` com sincronização
`mouse 0 0 0 0` antes): a mira se mexe com os movimentos, mas desce até a borda e
rola a câmera, o que indica ganho do cursor bem acima de 1 pixel por unidade e
rolagem por borda. Não consegui, por contagem de pixels de cor, isolar a posição da
mira de forma confiável (a cor da mira se repete no HUD). Fica registrado que a
mira responde a deltas; calibrar o ganho (por exemplo com passos de 1 a 5 unidades
e leitura visual da mira) é o próximo passo e não foi concluído.

Sondagem com passos pequenos (captura `q6`, F6, sincronização `mouse 0 0 0 0` e
passos de 3, 9 e 21 unidades): nos quadros ampliados a mira ficou parada, enquanto
na sondagem de passos de 100 ela se moveu muito e rolou a câmera. Sugere zona morta
ou ganho não linear; a leitura pode incluir quadros anteriores ao tick 300, então
não é conclusiva. A cor da mira também aparece no HUD, o que impede localizá-la por
contagem de pixels. Alternativa a tentar: ler a posição do cursor na memória do
jogo em vez de procurá-la nos quadros.

Correção da sondagem de mira (capturas `q8` e `q9`): com `mouse 40 0` o `y = 0`
levou a câmera ao topo, o que explica as rolagens das sondagens anteriores; a
hipótese de ganho do cursor acima fica descartada como explicação. Com posições
absolutas no meio da tela (`mouse 700 300` e `mouse 300 500`), a câmera se mexeu
em cerca de dois passos, mas a mira de alvo do ataque aéreo ficou ancorada ao mesmo
ponto do mapa em todos os quadros (ao lado do barril, em cima do morro). Ou seja,
neste host os comandos de mouse movem a vista, não essa mira; ela não segue a
posição absoluta enviada. Disparar nela exigiria outro caminho de entrada (deltas
brutos do dispositivo DirectInput no host), que o controlador atual não expõe.

Fonte do host de entrada achada (`build/pc-decomp-lab/pc-scripted-input.cpp`, não
publicada; o binário usado já a contém): além de `key` e `mouse X Y B S` (movimento
absoluto + clique), existem `move DX DY` (movimento relativo) e `button B S`
(botão independente do movimento). Sondagens com esses comandos (`q10`–`q13`, esquema
de laboratório): a tecla F6 chega ao jogo (DIK 0x40 → VK 0x75), mas a "mira" que eu
vinha seguindo nos quadros é a mira de apontar da arma atual, presa ao minhoca
(descarta as conclusões sobre mira de alvo das notas anteriores). `button 0 1/0` após
F6 não disparou ataque aéreo. Com o painel aberto (`button 1 1/0`), a seta do painel
fica presa no canto superior esquerdo e não respondeu a 12 comandos `move 0 10`; o
nome mostrado no rodapé (Jet Pack) também não mudou. Portanto o movimento relativo
chega ao host mas não ao cursor do jogo no painel. Segue sem caminho para
selecionar e disparar míssil guiado e ataque aéreo; a medição dessas armas continua
pendente.

Por que o cursor do painel não responde (leitura do código do kit, `kit/host/dx/` e
`input_gate.cpp`): o kit tem um caminho que escreve a posição do cursor direto no
objeto do dispositivo de mouse do jogo (`host_gate_pointer_place`: coordenadas em
`objeto+0x20` e `objeto+0x24`), e o DirectInput só entrega os deltas acumulados por
`host_input_motion`. Neste laboratório, `RECOMP_HOOK_MOUSE_DEVICE_PTR` vale 0
(`cmake/generated/game_config.h`): o endereço do objeto de mouse do Worms Armageddon
não está configurado, então o posicionamento direto fica desligado e os comandos
`move`/`mouse` não levam a seta do painel a um ponto conhecido. Caminho de
continuação: localizar o objeto de mouse do WA na memória do guest (por REA/Ghidra
ou por varredura de pares que mudam com `move`), configurar esse endereço e
adicionar ao `pc-scripted-input.cpp` do laboratório um comando `place X Y` que o
escreva. Só então dá para clicar nos ícones do míssil guiado e do ataque aéreo.

Cursor do jogo localizado (lab, sem publicar o host): comparando três despejos da
memória do guest (comandos `dump`, `peek` e `poke` que acrescentei ao
`pc-scripted-input.cpp` do laboratório, fora do Git) antes e depois de `move 0 40` e
`move 0 80`, um único dword acompanhou os deltas com ganho exatamente 1: o par do
cursor está no endereço guest `0x0eff7524` (x) e `0x0eff7528` (y), começando em
(180, 102). `move DX DY` soma 1:1 a esse par; `mouse X Y` o posiciona em valor
absoluto. Com o painel de armas aberto (botão direito), o destaque da célula
acompanha o par em y (linha F6 com y = 565), mas em x fica preso à última coluna para
x ≥ ~765, e os cliques (`button 0 1/0` após `move`, ou `mouse` absoluto) não
selecionaram o ataque aéreo: o jogo gravado confirmou `Player One fires Bazooka` no
Wine (captura `s80`, replay do `q18`). Falta descobrir como o painel converte o par em
coluna e em que momento aceita o clique. Sem selecionar a arma não há disparo do
ataque aéreo nem do míssil guiado para medir.

F6 com o esquema de laboratório (`q21`): F6 no tick 250 seguido de `mouse 500 250 0 1/0`
(clique absoluto no mapa) não disparou ataque aéreo: a mira de apontar da bazuca
continuou visível, o turno seguiu e a câmera só rolou. Os ícones do míssil guiado e do
ataque aéreo aparecem tracejados no painel, mesmo com munição 3 e atraso 0 na tabela
regravada (campos da tabela: munição, ?, atraso, ?, confirmados só em parte). O
tracejado pode indicar arma indisponível por outra regra do esquema ou do estado do
turno; não foi esclarecido. Continuam sem seleção confirmada.

Ícones tracejados resolvidos (`q22`): zerar os três bytes que não são munição na tabela
de armas do esquema de laboratório fez o míssil guiado (F1) e o ataque aéreo (F6)
aparecerem coloridos no painel; zerar só o terceiro byte não bastou. `make_scheme_lab.py`
foi ajustado. Mesmo assim F6 seguido de clique absoluto no mapa (`q23`) não trocou a
arma: a mira da bazuca continuou. Varredura de x absoluto sobre a linha F6 (`q24`): o
painel fecha quando o cursor sai da sua área e a seta/realce segue o cursor só dentro
dela, preso à última coluna para x alto; o mapa de colunas ainda não foi obtido, então
o clique na coluna 1 da linha F6 ou F1 não foi confirmado. Segue sem disparo do ataque
aéreo e do míssil guiado.

Limite de `mouse X Y` (`q25`, leituras por `peek` do par do cursor): com X ≥ cerca de
1040 o cursor do jogo não se mexeu (continuou em 180,102); com X = 1010, 980 e 950 o
par ficou exatamente em X,565. Ou seja, coordenadas absolutas fora da janela de
1024 px são ignoradas, e para a linha F6 só valem X < 1024. A tentativa de ler o
realce da célula por quadro neste varrimento falhou porque a câmera rolou (o painel
fechou antes das leituras), então o mapa de colunas continua pendente.

Seleção por F1 com o esquema de laboratório (capturas `s81` e `s82`, log do Wine):
F1 uma vez → Mortar; F1 duas vezes → Bazooka; ou seja, o míssil guiado continua
fora do ciclo de F1 mesmo com munição e sem tracejado. O disparo com clique em
600,300 não mudou isso. O míssil guiado e o ataque aéreo só poderiam ser escolhidos
pelo painel (clique em coluna que ainda não foi mapeada).

Varrimentos com número de apresentação por evento (`q28`, `q29`; o host do laboratório
agora imprime `poll=N` em cada evento, N = número da apresentação, que é o do quadro
`frame_N`): com `mouse X 565` e X de 1020 a 800, o realce da célula ficou em F6, coluna
5 só no primeiro passo (X = 1020) e passou à linha F12, coluna 5 em todos os passos
com X ≤ 980, sem andar por colunas intermediárias. `move +25` a partir de x = 1000 não
passou de 1000 (limite do par do cursor). Conclusão: o realce não acompanha o par
(x, y) célula a célula como o desenho do painel sugere; a conversão do par em célula
(ou o clique que a aceita) não está entendida. Continuam sem seleção as armas guiadas.

Busca da célula realçada na memória (`q30`: despejos com o realce em F6/col. 5 em x = 1000
e em F12/col. 5 em x = 960 e 800): das 138 páginas de 4 KB que diferem entre os estados
com os dois últimos iguais entre si, só uma não é buffer de imagem (`0x10b6000`, valores
de animação das minhocas). Nenhum dword estável distingue as duas células, então a
célula realçada não fica gravada em memória como valor estável, ou a conversão acontece
por quadro. Resultado nulo; o painel continua sem caminho de seleção por script.

Medição da cratera direto no host do laboratório, sem Wine (`q31`): o jogo mantém três
máscaras de bits de 1920 × 696 (240 bytes por linha). A de colisão é a do objeto
`0x108eaa0` com bitmap em `0x2378090` nesta sequência de partida rápida: entre os
ticks 880 e 1400 ela caiu de 658 901 para 652 594 bits (−6307) num tiro de bazuca mais o
que veio depois, e as outras duas não mudaram. Um comando `bits ENDEREÇO BYTES CAMINHO`
no host do laboratório (fora do Git, como `dump`/`peek`/`poke`) grava o trecho, e o
mesmo diferencial de popcount do Wine vale aqui. Isto permitiria medir crateras de
armas escolhidas por qualquer meio que escreva a seleção, mas a variável da arma
selecionada não foi achada: a comparação de despejos Bazuca → Morteiro → Bazuca (`q32`)
deu 849 páginas de 4 KB com mudanças, quase todas buffers de imagem e partículas, sem
um dword pequeno e limpo. Os endereços são desta sequência de partida e precisam ser
reconfirmados por execução.

Identificador da arma selecionada (`q33`, seis despejos com F1, F1, F2, F3 e F5): três
dwords seguem exatamente a sequência 1, 3, 1, 6, 11, 21 (Bazuca, Morteiro, Bazuca,
Granada, Escopeta, Dinamite), em `0x349e770`, `0x349eb48` e `0x349ece0`. São os
identificadores internos de arma do jogo (míssil guiado = 2, ataque aéreo = 26 por essa
numeração). Escrever 2 nos três (`poke`, `q34`) não trocou a arma: o tiro seguinte foi de
bazuca (−6281 bits na máscara, mira da bazuca visível) e as leituras seguintes mostraram
que os valores não são reescritos pelo jogo. Ou seja, são cópias gravadas pelo tratador
da tecla, não a fonte que o disparo lê; o estado real da arma (ponteiro de tratador ou
animação da minhoca) fica em outro lugar e não foi achado. O ponteiro que mudava com a
seleção (`0x10cde5c`) aponta para pixels de ícone do HUD, não para dados da arma.

F1 três vezes com 40 ticks de intervalo (esquema de laboratório, `s83`, log do Wine):
disparo de Mortar, de modo que o ciclo de F1 é só Bazuca ↔ Morteiro, com o míssil guiado
fora dele mesmo habilitado no painel. O míssil guiado e o ataque aéreo ficam sem caminho
de seleção por tecla ou por script.

Comando de seleção de arma no replay `.WAgame` (comparação `s81`/`s82`/`s83`): o corpo
do replay traz registros `33 11 <id> 01` a cada troca de arma, com id 3 para o Morteiro
e 1 para a Bazuca (mesma numeração dos dwords em memória). Forjar o id 2 (míssil guiado)
no lugar do 1 em `s82` (`s84`) foi aceito, mas o Wine acusou `Checksum Mismatch in Frame
702` no tick da troca e a vez terminou por perda de controle antes do disparo: os
registros `0c1e` carregam somas de verificação do estado, de modo que um replay forjado
precisaria recalcular essas somas para seguir adiante. Não foi feito; as armas guiadas
seguem sem medição de raio.

Correção sobre `s84`: o log do replay forjado mostra `fires Mortar` no mesmo instante em
que o original (`s82`) mostra `fires Bazooka`. Ou seja, o id 2 na troca de arma foi
ignorado (a arma ficou a Morteiro da primeira troca) e o disparo gravado, feito para
bazuca, divergiu do estado esperado, o que explica o `Checksum Mismatch`. O esquema
embutido no replay tem munição para o míssil guiado, então a recusa não é falta de
munição; o significado do id no registro `33 11 <id> 01` ainda não está decifrado.

Replays forjados com outros ids (`s85`–`s89`, `pc-sNN.log` do Wine): o registro
`33 11 <id> 01` funciona de fato quando a arma está habilitada no esquema embutido: id 6
dispara `Grenade (3 sec, min bounce)` e id 7 dispara `Cluster Bomb (3 sec, min bounce)`,
no mesmo tick do original, com `Checksum Mismatch` só depois do disparo (o estado diverge
do gravado). Os ids 2 (míssil guiado) e 26 (ataque aéreo) são ignorados: a arma continua
a anterior. As entradas desses dois no esquema do replay têm bytes diferentes das demais
(míssil guiado `01 02 01 01`, ataque aéreo `02 00 00 01`), coerente com o ícone
esmaecido do painel. Editar o esquema dentro do replay dá `Checksum Mismatch in Frame 0`
(o esquema entra na soma), e o esquema do Quick CPU continua o mesmo mesmo gravando sob a
cópia `build/scheme-lab/`, então não foi possível habilitar essas duas armas por este
caminho. A bomba de fragmentação, porém, passa a ser selecionável e disparável: falta
só medir a cratera no Wine, o que o rastreador `trace.py` faz por diferencial de popcount.

## Bomba de fragmentação medida por replay forjado (`s87`) e controle de granada (`s85`)

Método: replay gravado do Quick CPU com o registro `33 11 <id> 01` trocado (id 7 =
Cluster Bomb, id 6 = Grenade), rodado no Wine com o rastreador `trace.py` ajustado para
tirar a máscara de colisão nos ticks 690 (antes do disparo) e 1099, limite de 1100 ticks.
O `Checksum Mismatch` aparece só depois do disparo; a arma e o tiro são os escolhidos.
- Controle, granada: 3891 px removidos, disco único com r entre 45,6 e 51,4 px; o
  melhor centro dá 49,6 a 50,5. Reproduz a faixa 46,5–50,8 já medida e o raio-base 50 das
  regras 15, o que valida o método.
- Bomba de fragmentação: 3447 px removidos em duas manchas independentes: 2130 px
  (caixa 124 × 60, r equivalente 26,0) e 1317 px (caixa 82 × 19, achatada pela plataforma,
  r equivalente 20,5). Cada fragmento faz uma cratera de raio ≥ 30 px (altura de 60 px
  com terreno por baixo) e as manchas largas são sobreposições de dois ou três disparos
  vizinhos; um único disco não explica nenhuma delas. O raio-base 32 de `fragment` das
  regras 15 fica coerente com esse limite inferior; não é uma medida de disco isolado.
Os ids 2 e 26 seguem ignorados por estarem esmaecidos no esquema embutido (editar o
esquema muda a soma e dá `Mismatch` no frame 0), então míssil guiado e ataque aéreo
continuam sem medida; o morteiro (id 3) já disparado antes não deu cratera limpa.

## Míssil guiado disparado no GOG (`s93`): esquema alterado na memória e alvo por cursor

Duas técnicas novas do laboratório (só em `build/`, fora do Git):
1. **Esquema do Quick CPU na memória do convidado.** A tabela de armas do esquema embutido
   aparece em três cópias estáticas do convidado (`0x88db04`, `0x88dc96`, `0x8d7489`, início da
   tabela; a entrada `i` fica em `+4*i`, assinatura `0a020000 01020101 05020001`). Um `poke`
   com tick −1 (ao iniciar, antes da partida) troca a entrada do míssil guiado (`+4`) por
   `03 00 00 00`; o esquema gravado no `.WAgame` carrega a mudança e o Wine a aceita sem
   `Mismatch` no frame 0, porque a soma já é calculada sobre o esquema alterado. F1 passa a
   escolher "Homing Missile (3)" na tela.
2. **Alvo pelo cursor do convidado.** `poke 0eff7524/0eff7528` com a posição e
   `button 0 1`/`button 0 0` (clique) dão o alvo do míssil; `space` no tick 700 dispara.
Resultado do Wine: `Player One fires Homing Missile` aos 14,08 s, replay sem divergência.
Cratera (máscara nos ticks 690 e 1099): 5767 px removidos em oito manchas; a principal tem
4367 px, caixa 131 × 75 (r equivalente 37,3, achatada pelo terreno); a segunda, 973 px,
caixa 116 × 73. Altura de 75 px já implica raio ≥ 37; a ordem de grandeza é a da bazuca
(r 46–58). O motor usa míssil com base 45, dentro dessa ordem; a medida limpa de disco único
não saiu porque o míssil atinge duas vezes ou rasga terreno fino. Fica como medida
qualitativa do míssil guiado (tolerância: raio de explosão do motor entre 37 e 58 px).

Ataque aéreo: F6 continua escolhendo a bazuca mesmo com a entrada 25 do esquema alterada,
e os ids 26 e 27 forjados no registro `33 11 <id> 01` do replay também disparam a
bazuca. O id e a entrada de tabela do ataque aéreo seguem sem localização; ele permanece
como diferença aceita. (A tentativa com as entradas 24–28 alteradas ao mesmo tempo gerou
uma gravação sem troca de arma nem clique: usar só as entradas 1 e 25.)

## Morteiro medido (`s97`) e regras 16

Com os snapshots da máscara nos ticks 690 e 1099 (antes só havia 325 e 600, antes do
disparo), o replay do Morteiro (F1) deu uma única mancha de 1516 px, caixa de 68 × 36 px,
sem fragmentos separados (as medidas antigas de 1496 px com cargas 12/25/40 batem). Não é
um disco inteiro: o terreno corta a metade de baixo. Uma largura de 68 px exige raio de pelo
menos 34 px (a corda não passa do diâmetro) e a altura de 36 px com o centro perto da
superfície dá 34–36 px; a área de meio disco com r = 34 seria 1816 px contra os 1516 vistos.
O motor usava 72 px, mais que o dobro. **Regras 16:** raio-base do morteiro 36 px; regras
1–15 intactas (goldens não recalculados), 27 cenários novos `r16_*` e `calibration_rules16.csv`
(a tabela balística não muda, só a explosão). CTest 17/17.

Quadro de cobertura contra o GOG ao fim desta rodada:
| Arma | Medida no GOG | Valor do motor (regras 16) |
| Bazuca/concha | r 46–58 | 53 (fator 0,5 das regras 14 aplicado) |
| Granada | r 46,5–50,8 | 50 |
| Dinamite | r 82–104 | 88 |
| Morteiro | r ≥ 34, ~34–36 (meio disco) | 36 |
| Bomba de fragmentação | ≥ 30 por fragmento (várias crateras) | fragment 32 |
| Míssil guiado | ≥ 37 (qualitativo) | 45 |
| Ataque aéreo | sem medida (não selecionável) | 32, diferença aceita |

Ataque aéreo, última rodada: com a entrada 25 do esquema habilitada na memória (`02 00 00 00`),
os ids 25, 26, 27 e 28 forjados no registro `33 11 <id> 01` do replay `s93` disparam
`Bazooka`; seis toques em F6 com as entradas 24 a 28 habilitadas não mostram nome de arma
algum. O comando que escolhe armas de ataque (aéreo/napalm/correio/mina) deve ser outro
registro, não o mesmo dos projéteis. Segue sem medida; o raio do motor (32) permanece
diferença aceita, calibrável pelos mesmos passos do quadro quando houver o registro certo.

## Ataque aéreo: o que se sabe do GOG e por que ficou como diferença aceita

Passagem de engenharia reversa (host de laboratório sob gdb com observador de escrita na
cópia da arma selecionada; `WA.exe` no Ghidra via REA, só leitura). Fatos:
- A munição vive num vetor do mundo, `mundo + 0x64dc + (equipe * 0x8e + arma) * 4` (função
  `0x558e80` decrementa uma posição a cada uso); a escrita do identificador da arma passa
  por `fn_00557310`, o tratador de mensagens da minhoca. Sob gdb os endereços da heap mudam,
  então o observador só viu a inicialização, não a troca por F1.
- As únicas referências à tabela de armas do esquema (`0x4f41cd` e `0x4661df`) pertencem ao
  diálogo de edição de esquemas; os bytes de cada entrada são munição (+0) e atraso (+2).
- Tentativas sem sucesso: F6 com a entrada do esquema habilitada; ids 25–28 forjados no
  registro `33 11 <id> 01`; tabela de armas zerada exceto o ataque aéreo (a seleção padrão
  não escolheu nada); varredura de F6 com as entradas 24–28 habilitadas.
Conclusão: sem localizar o ponto que decide se uma arma de ataque pode ser escolhida (pode
depender do tipo de mapa, como armas bloqueadas em cavernas), o raio do ataque aéreo do GOG
não foi medido. O motor mantém raio 32 e dano 65 por fragmento, escalonados a partir da
concha, como diferença aceita e calibrável por esta tabela: se uma medição futura sair
dessa tolerância (±40 % do raio), vira uma versão de regras nova. Próximo passo possível:
escrever no vetor de munição do mundo e achar o teste de mapa que bloqueia a seleção.

Conferência visual do F6 (`q57`, quadros a cada 4 apresentações em torno de três toques em F6,
entrada 25 do esquema habilitada): a faixa com o nome da arma (que aparece para F1 como
"Homing Missile (3)") não surge em nenhum quadro; F6 não muda a arma. O ataque aéreo não é
selecionável por F6 neste host, o que fecha a hipótese de que o problema era a entrada de
tabela ou a munição.

## Mensagem de seleção de arma decifrada (`FUN_00557310`, caso `0x33`)

O gdb sobre o host de laboratório (observador de escrita nas três cópias do identificador
da arma) mostrou que a troca por F1 é escrita por `body_00557310` (cópias 1 e 2) e por
`body_0051ae50` (cópia 3). A decompilação de `0x557310` (Ghidra) mostra que o registro `33 11
<id> 01` do replay é a mensagem de código `0x33` (e `0x80` para troca sem animação) do
tratador da minhoca, com carga `{equipe, minhoca, id da arma, flag}`. O tratador:
- só aceita se for a vez da minhoca, se `in_ECX[0xf] != 0` (ativa) e se `FUN_005225e0()`
  (disponibilidade pela munição do esquema, vetor `mundo+0x64dc+(equipe*0x8e+arma)*4`) for
  verdadeiro; senão volta sem trocar;
- grava o id em `in_ECX[0x18]` e consulta a tabela de definições de arma em `mundo+0x510`
  (passo `0x1d0` por arma; o campo `+0xc` marca armas com munição própria);
- as armas de cursor (que precisam de alvo, mensagem `0x32`) caem nos ids internos
  `0x22` (34), `0x24` (36), `0x28` (40) e `0x36` (54); os ids do registro são índices dessa
  tabela interna, não a posição da entrada no esquema.
Teste: id 34 forjado no replay `s93` não voltou à bazuca (a seleção foi aceita), mas não
houve disparo nem cratera (`Checksum Spurious` e nenhuma linha `fires`); id 36 voltou à
bazuca (recusado). Falta casar o id 34 com o ataque aéreo (a rotina de disparo de armas de
cursor não casou com o alvo gravado). Ficou como diferença aceita: raio 32, tolerância
±40 %. Próximo passo: gravar um replay com a mensagem `0x32` (alvo) já com o id interno 34
selecionado em vez de reaproveitar o alvo gravado para o míssil guiado.

Id 34 identificado: com o alvo do replay forjado movido para y = 450 (`s123`), o Wine registra
`Player One fires Girder` aos 14,08 s; com y = 300 (`s122`) a seleção é aceita mas o alvo é
inválido e nada dispara. Então o id 34 é a Viga (arma de cursor), a numeração dos ids bate
com a lista pública de armas do Worms Armageddon (1 Bazuca, 2 Míssil guiado, 3 Morteiro,
6 Granada, 7 Bomba de fragmentação, 11 Escopeta, 21 Dinamite, 26 Ataque aéreo, 34 Viga) e o
ataque aéreo é o id 26, já testado: recusado mesmo com a entrada 25 do esquema habilitada.
A recusa vem, portanto, de outro teste de disponibilidade em `FUN_005225e0` (não da
munição nem do id), possivelmente restrição por tipo de mapa. O motor mantém o raio 32 do
ataque aéreo como diferença aceita (tolerância ±40 %).

Disponibilidade da arma (`FUN_005225e0`, Ghidra): a seleção só passa se o vetor de munição do
mundo (`mundo+0x1eb4`, 142 posições por equipe) tiver valor diferente de zero para o id e se
o vetor de atrasos (`mundo+0x1fd0`) estiver zerado (ou o jogo estiver fora do intervalo de
turno inicial). Último teste (`s124`): entrada 25 do esquema com `0a 02 00 00` (munição 10,
mesmos bytes das armas comuns) e id 26 forjado: ainda dispara `Bazooka`. Logo a entrada do
esquema não é o que falta; o vetor de munição do ataque aéreo é preenchido por outra regra
(candidatos: opção do esquema de supercrates/armas especiais, ou restrição do mapa), que não
foi localizada. Ataque aéreo segue como diferença aceita (raio 32, ±40 %).

Mapa do esquema para o vetor de munição (host de laboratório, `q64`/`q63`, despejo no tick
300): o vetor de munição do mundo está em `0x32e9d04` na equipe 0 (142 dwords por equipe,
`-1` = infinito) e o esquema NÃO entra nele em ordem de índice. Posição do vetor (= id da arma)
a partir do índice do esquema: 0→0, 1→1, 2→2, 3→5, 4→6, 5→47, 6→46, 7→7, 8→11, 9→10, 10→12,
11→13, 12→14, 13→26, 14→27, 15→21, 16→15, 17→16, 18→17, 19→19, 20→8, 21→31, 22→32, 23→33,
24→36, 25→38, 26→37, 27→39. Portanto o ataque aéreo (id 26) é o índice 13 do esquema (e o
napalm, id 27, o 14). No esquema do Quick CPU essas entradas são `01 02 05 01` e `01 02 07 01`:
atraso de 5 e 7 turnos (byte 2), o que explica o ataque aéreo esmaecido; as pokes anteriores na
entrada 25 mexiam em outra arma (id 38). Com a entrada 13 reescrita como `03 00 00 00`, o
vetor passa a ter `ammo[26] = 3` e o atraso fica 0 (conferido no despejo). Mesmo assim o
replay forjado com id 26 (`s126`) dispara `Bazooka`: há mais um teste de seleção específico
do ataque aéreo (consulta `(**(code**)(*piVar6+0xc))(0x7d4, 0x394, ...)` do tratador `0x33`
que não foi decifrada). Segue como diferença aceita (raio 32, ±40 %).

## Ataque aéreo medido no GOG (`s127`) e regras 17

Chave: o id interno do ataque aéreo no replay é 27 (posição 26 do vetor de munição + 1; os ids
0x33 são "posição + 1"), com a entrada 13 do esquema reescrita para `03 00 00 00` (munição 3,
sem atraso) por poke no lançamento. O Wine registra `Player One fires Air Strike` aos 14,06 s.
Entre os ticks 690 e 1099 o mapa perde 6385 px: um remendo principal de 5277 px (191 × 85 px)
mais remendos menores (891 px, 101 × 70, e fragmentos de 82, 48, 47 px). Cinco bombas separadas
por cerca de 27 px dão cratera de pelo menos ~42 px cada uma (dimensão 85 px de altura).
Regras 17: raio do fragmento (usado pelo ataque aéreo) 32 → 40; o ataque aéreo deixa de ser
diferença sem medida. A bomba de fragmentação (tolerância ≥30) também se beneficia do raio.
CTest 18/18.

## Bomba banana medida no GOG (`s129`, arma nova do arsenal das regras 18)

Técnica: esquema do Quick CPU com a entrada 7 reescrita para munição 3 (`-1@poke` no lançamento,
em `0x88db04`/`0x88dc96`/`0x8d7489` + 4×7), id de seleção forjado 8 (posição do vetor 7 + 1). O Wine
registra `Player One fires Banana Bomb (3 sec)` aos 14,04 s. Entre os ticks 690 e 1099 o mapa perde
27 770 px, em um remendo de 25 329 px (439 × 212 px) mais remendos de 519, 481, 362, 329, 168, 164 e
87 px. O remendo grande é a união de várias crateras sobrepostas, então não dá disco único; dividido
por cinco bananas ele dá cerca de 5 066 px cada, um raio equivalente de pelo menos ~40 px na escala
do GOG (1920 de largura). O motor divide a banana em 5 filhos de raio base 40 (`fragment`): dentro
do limite, diferença aceita com tolerância de ±40 % do raio. As demais armas novas seguem como
valores de projeto sem calibração.

## Regras 19: defeito do raio real e armas medidas em lote (`s130`–`s137`)

Defeito encontrado: `Match::detonate` usava `radius_for(regras, weapon_spec.radius)` e ignorava
`shot_radius`; as trocas de raio das regras 15 (carga 50), 16 (morteiro 36) e 17 (fragmento 40) só
chegavam à pontuação da IA, não à cratera real. As regras 1–18 ficam congeladas com esse
comportamento (as fitas antigas não são recalculadas). Nas regras 19 a explosão usa `shot_radius`,
e os raios das armas do arsenal (tiros, soco, ferramentas de terreno) também.

Capturas no Wine com o mesmo método da banana (entrada do esquema reescrita, id forjado):

| Arma (id forjado, entrada do esquema) | Resultado no GOG | Motor (regras 19) |
| --- | --- | --- |
| Kamikaze (18, 18) | `fires Kamikaze`; 7 657 px removidos: explosão de 2 423 px (49 × 61, disco ~28 px) e túnel de dois remendos de 19 px de altura | raio base 30 (era 90) |
| Escopeta (11, 9) | `fires Shotgun`; 857 px em dois tiros (44 × 32), ~430 px cada, raio ~12 | 12 (mantido) |
| Metralhadora de mão (13, 10) | `fires Uzi`; 3 671 px, remendos de 2 170 e 1 202 px, ~370 px por tiro, raio ~11 | 10 (era 8); metralhadora giratória 10 |
| Soco de fogo (16, 16), soco espiritual (17, 17), arco (15, 12) | disparam (`fires Fire Punch`, `Dragon Ball`, `Longbow`) mas a mira padrão aponta para o céu: 0 px, sem medida de raio | valores de projeto |
| Machado (9, 20), pistola (12, 8) | nenhuma linha `fires`: id/entrada não corresponde ou a seleção reverteu para a bazuca | valores de projeto |

Segundo lote (`s140`–`s144`, mira para baixo, ao menos 60 passos): soco de fogo e soco espiritual
disparam (`fires Fire Punch`, `Dragon Ball`) e removem 0 px de terreno: no GOG esses socos só
atingem unidades. O motor cava um disco (raio base 40 e 60) ao redor do golpe: diferença aceita
registrada, a corrigir numa regra futura. Arco, pistola e machado não dispararam outra vez (a
gravação instável do replay e o id forjado não bateram), então seguem sem medida.

Terceiro lote (`s150`–`s154`, base única com várias entradas do esquema habilitadas, só o Wine
repetido; ids forjados): todas as cinco armas dispararam. Pistola (`fires Handgun`) e metralhadora
giratória (`fires Minigun`) removeram 51 px cada (10 × 8, disco de ~4 px): regras 20 baixam as duas de
8/10 para 4. Machado (`fires Battle Axe`) e arco (`fires Longbow`) com a mira para cima: 0 px, sem medida
de raio. O id 19 é `Suicide Bomber` (1 064 px, 54 × 37), arma que o motor ainda não tem; o id 18 é o
`Kamikaze` já medido. Painel de armas: o fundo agora cobre as 8 células por página.

## Medida extra (22/12): índice 3 do esquema, id de replay 6

No Wine, a seleção de índice 3 (posição 5, id 6) dispara "Grenade (3 sec, min bounce)": remendo único de
2960 px, 85x51 (diâmetro ~85 na escala de 1920, r ~42 a 50 conforme o limite do terreno). É uma variante
da granada já calibrada (r 50 → 25 px no motor); a medida não contradiz o valor atual (dentro de ±40 %).
Não é uma arma nova; o ataque aéreo e o míssil guiado seguem sem medida quantitativa melhor.

## Medida extra (22/12): índice 15 do esquema, id de replay 22 — mina

No Wine dispara "Mine": remendo único de 3700 px, 84x68 (raio equivalente ~34 na escala de 1920, limitado pelo
terreno, portanto um limite inferior). O motor usa base 60 (30 px). Diferença de cerca de -12 %, dentro de
±40 %; sem alteração de regras. O índice 4 (id 7) não disparou nesta rodada (gravação instável), sem número.

## Medida extra (22/12): índice 21 do esquema, id de replay 32 — maçarico

No Wine dispara "Blow Torch": 3864 px removidos em quatro remendos (2373 px de 108x59, 835 px de 81x54, e dois
pequenos), isto é, um túnel curto e largo na escala de 1920 (~55 px de altura por ~110 de comprimento no maior).
O maçarico do motor (`Torch`, base 14 por passo, alcance 70) escava um túnel mais fino; a espessura de ~14 na
escala do motor ~7 px contra ~27 do GOG fica fora de ±40 %. Diferença registrada, ainda sem mudança de regras
(candidata às regras 24: raio do maçarico ~27 na escala de 1920).

## Medida extra (22/12): índice 24 do esquema, id de replay 37 — corda

No Wine dispara "Ninja Rope" e remove 0 px, como esperado de uma ferramenta de movimento. O motor também não
escava com a corda (`Behaviour::move`). Sem diferença de terreno; o comportamento de balanço não foi comparado.
Os índices 4 e 22 não dispararam em duas rodadas (provavelmente armas indisponíveis neste esquema).

## Medida extra (22/12): índice 27 do esquema, id de replay 40 — teletransporte

No Wine dispara "Teleport" e remove 0 px, como esperado de uma ferramenta de movimento. O motor também não escava
com o teletransporte (`Behaviour::move`). Índices 4, 22, 25 e 26 seguem sem disparar; 2, 5 e 6 ainda não foram testados.

## Medida extra (22/12): índice 5 do esquema, id de replay 48 — arma de gás

No Wine dispara um projétil de gás ("Skunk") e remove 0 px: não cava o terreno no impacto. O botijão de gás do
motor (`Gas canister`, regras 21) divide-se em chamas e cava 5 px de efeito visível em teste; diferença de projeto
registrada: o motor escava um pouco, o GOG não. Sem alteração de regras; efeito de gás/veneno não comparado.

## Medida extra (22/12): índice 6 do esquema, id de replay 47 — garrafa incendiária

No Wine dispara "Petrol Bomb" e remove só 134 px (um remendo de 20x13, raio equivalente ~6,5 na escala de 1920):
o dano real vem do fogo que se espalha, não de uma cratera. A garrafa do motor (`Fire bottle`, base 25 por chama,
5 chamas) tem raio bem maior que o impacto medido; diferença de projeto registrada, sem alteração de regras
(candidata a regras futuras: raio de impacto próximo de 7 e dano principalmente por chamas).

## Medida extra (22/12): índice 2 do esquema, id de replay 3 — morteiro

No Wine dispara "Mortar" e remove 721 px (remendo de 43x27, raio equivalente ~15 na escala de 1920). A medida
anterior do morteiro (1516 px, 68x36, meio disco, ~34-36) é maior; esta rodada trata-se de um impacto parcial
(cratera mais rasa, terreno limitante), portanto só um limite inferior. Sem alteração: o raio do motor (36)
continua dentro de ±40 % da melhor medida.

## Investigação (22/12): terreno plano no Wine para o ataque aéreo e o míssil guiado

A fita do laboratório (`.WAgame`) guarda só a semente do mapa e o esquema de armas; não há imagem, caminho de arquivo
nem pasta de mapas customizados nos bytes inspecionados. Um terreno plano exigiria uma semente que o gere ou editar o
jogo, o que não é feito. Conclusão: o ataque aéreo e o míssil guiado ficam com limite inferior e medida qualitativa.

## Ataque aéreo e míssil guiado com terreno plano (22/12, autorizado: cópia de laboratório, sem tocar a instalação)

Técnica: o `trace.py` do laboratório, no tick 680 (antes do disparo, ~700), escreve com o gdb um bloco sólido de topo plano na
máscara de terreno em memória (x 860–1260, y 120–320, linhas de 400 px). Nenhum arquivo do jogo é alterado; a máscara some ao
fechar o processo. Replays `s127` (ataque aéreo, id 27 forjado) e `s93` (míssil guiado); snapshots dos ticks 690 e 1099.

| arma | removido | caixa | leitura |
|---|---|---|---|
| ataque aéreo (5 bombas) | 7994 px | 199 × 78 (x 925–1123, topo y 120) | largura = 4·27 + 2r → r ≈ 45,5 px por bomba (motor 40: −12 %, dentro de ±40 %) |
| míssil guiado | 10113 px | 172 × 98 (x 925–1096, topo y 120) | área equivalente a um disco de r ≈ 57; motor 40: dentro de ±40 % do raio medido |

Antes (terreno irregular) eram só limites inferiores (≥ 42 e ≥ 37); agora há medida em terreno controlado. Sem mudança de
regras: os valores do motor ficam dentro da tolerância. Limite que permanece: a RNG diverge com o terreno alterado, então a
posição do impacto muda; a medida é de forma e área, não de trajetória.

Nova rodada (22/12): índice 4 (id 7) em terceira tentativa, sem disparo (0 px). Os índices 4, 22, 25 e 26 não têm arma
disparável no esquema do laboratório depois de três rodadas e da técnica de escrita de memória; ficam como valores de projeto
com tolerância alvo de ±40 % do raio, diferença aceita e calibrável (um dia, com outro esquema, basta um `radius_overrides`).

## Identificação dos índices 4, 22, 25 e 26 (22/12)

A numeração do esquema coincide com a ordem de armas do próprio jogo (confirmada pelos disparos medidos: 2 morteiro, 3 granada,
5 gás, 6 bomba de petróleo, 13 ataque aéreo, 15 mina, 21 maçarico, 24 corda, 27 teletransporte). Pelo arquivo de idioma da
instalação de laboratório, os quatro índices que "não disparavam" são:

| índice | arma | leitura |
|---|---|---|
| 4 | bomba de fragmentação | já medida por outro caminho (fragmentos ≥ 30 px, regras 17); o disparo direto não saiu no esquema |
| 22 | furadeira pneumática | ferramenta de terreno, escava um túnel e não faz cratera de explosão; o motor a trata como ferramenta de terreno |
| 25 | paraquedas | utilitário de movimento, sem efeito no terreno: 0 px é o comportamento correto |
| 26 | bungee | utilitário de movimento, sem efeito no terreno: 0 px é o comportamento correto |

Portanto dois dos quatro "sem medida" não têm raio a calibrar (comportamento esperado de 0 px), um já tem medida por outro
caminho, e só a furadeira (túnel, não disco) fica sem comparação numérica, como diferença aceita.

## Furadeira pneumática medida (22/12): índice 22 do esquema, id de replay 33

Disparo confirmado no log ("Pneumatic Drill"; o id 35 era o Baseball Bat). O túnel removeu 2926 px numa caixa de 22 × 155
(escala de referência de 1920 de largura): um túnel vertical de ~22 px de largura e ~155 px de profundidade.
O motor (`Drill`, alcance 80 e raio base 14 na escala do motor/referência, passo de 6) cava ~160 px de fundo (−3 %
contra 155 medidos) com ~28 px de largura (+27 % contra 22). Ambos dentro de ±40 %: sem mudança de regras.
Com isso os índices 4, 22, 25 e 26 estão cobertos: 4 (fragmentação, medida antes), 22 (furadeira, acima), 25 e 26
(utilitários, 0 px correto).

## Golpes corpo a corpo no GOG (22/12): regras 27

Fire Punch (idx 16, id 16), Dragon Ball (idx 17, id 17) e Battle Axe (idx 20, id 9) dispararam no Wine (logs "fires ...") e
removeram 0 px de terreno. O motor escavava um disco de 36–60 px com esses golpes: fora de ±40 %. Regras 27: `firepunch`,
`dragonball` e `axe` só atingem unidades (sem cratera nem clarão). Regras 1–26 ficam como estavam; os goldens r27 são novos.
Comparação visual local lado a lado (GOG no Wine × motor com recursos opcionais) feita só para uso do desenvolvedor, sem commit.

## Raios reais pela rotina de cratera do GOG (22/12) e regras 28

Método novo: o mapa local do `WA.exe` (REA/Ghidra, só no laboratório) mostrou que a cratera é escavada por uma rotina de
método virtual cujo primeiro argumento é o **raio em pixels** (limitado a 0–200; até 100 usa um de 16 buracos
pré-desenhados escolhido por `raio·15/100`, acima disso gera um círculo). Um breakpoint (gdb sobre o Wine, nada gravado na
instalação) registra raio, x e y de cada chamada nas mesmas execuções de terreno plano das medidas anteriores. Escala de
1920; o motor usa `base × 0,5`.

| arma (esquema, id) | chamadas de cratera no GOG | motor (regras 27) | regras 28 |
| --- | --- | --- | --- |
| bazuca (1, 1) | 1 × r50 | 50 | 50 |
| granada 3 s (3, 6) | 1 × r40 | 53 | 53 (dentro de ±40 %) |
| banana (7, 8) | 5 × r60 | filhos r40 (−33 %) | 40 (dentro de ±40 %) |
| morteiro (2, 3) | 5 × r12, juntas ~18,5 de raio equivalente | 36 | **18** |
| metralhadora de mão (10, 13) | r4 por tiro | 10 | **4** |
| kamikaze (18, 18) | r30 | 30 | 30 |
| ataque aéreo (13, 27), 2 execuções iguais | **4** bombas r24, ~32 px entre elas | 5 × r40 | **4 × r24, 16 px (escala do motor)** |
| mina, escopeta | não dispararam nesta rodada | — | — |
| maçarico (21, 32) | nenhuma chamada de cratera (túnel por outra rotina) | 27 | 27 |

Em todas as execuções aparece um r50 em (973, 119) que independe da arma: é um evento do cenário (não conta).

Correção: a leitura anterior do ataque aéreo ("5 bombas, r ≈ 45,5") somava remendos unidos e o evento r50 do cenário;
as chamadas reais mostram 4 bombas de r24. Regras 28: bomba do ataque aéreo r24 (peso `airstrike`, 4 bombas a 16 px),
morteiro 18, metralhadora de mão 4; as regras 1–27 ficam congeladas. O míssil guiado (r57 por área) não foi remedido
com a rotina e segue como estava.

## Segunda rodada da rotina de cratera (22/12) e regras 29

| arma (esquema, id) | chamadas de cratera no GOG | motor |
| --- | --- | --- |
| escopeta (9, 11) | r20 por tiro (dois tiros) | 12 → **20 nas regras 29** |
| bomba de fragmentação (4, 7), segunda execução | 5 × r16 | fragmentos r40 (+150 %): fora de ±40 % |

A primeira execução da bomba de fragmentação não disparou (gravação instável); a segunda sim. Os fragmentos da bomba usam o
mesmo tipo `fragment` da banana (GOG r60) e do meteoro, então corrigir só a bomba pede um tipo de filho próprio, o que
renumera a enumeração de armas e as fitas: fica como diferença registrada, candidata a regras futuras com migração de fitas.

Terceira rodada (22/12): índices 22, 25 e 26 com os ids estimados 34, 38 e 39 não dispararam (nenhuma linha `fires`, 0 chamadas
de cratera). Os ids reais desses índices seguem desconhecidos; o míssil guiado exige alvo por cursor e também não foi remedido.
Continuam como diferenças sem medida.

## Regras 30: fragmentos da bomba de fragmentação (22/12)

GOG: 5 chamadas de cratera r16 por bomba; motor até as regras 29: fragmentos r40 do tipo `fragment` (que a banana, r60 no GOG,
também usa). Regras 30: os filhos da bomba de fragmentação passam ao tipo `airstrike` (sem renumerar a enumeração nem as fitas),
e esse tipo vai de base 24 a 20: ataque aéreo 24→20 (−17 %) e bomba 16→20 (+25 %), ambos dentro de ±40 %.

## Índices 22, 25 e 26 do esquema: sem raio de cratera a medir (22/12)

O índice 22 é a broca, já medida (2926 px em um túnel). Os índices 25 e 26 ficam entre a corda (24) e o teletransporte (27), ambos
ferramentas de movimento que removem 0 px; por essa vizinhança tratam-se de ferramentas do mesmo tipo (identificação inferida, não
confirmada por disparo: os ids testados 34, 38 e 39 não dispararam). Sem cratera esperada, não há raio a calibrar: aceito como
diferença registrada. O míssil guiado segue só com medida de área em terreno plano (r equivalente ~57, motor 40 dentro de ±40 %); a
leitura pela rotina de cratera exige alvo por cursor no Wine e fica para uma rodada futura.

## Regras 31: barris explosivos (22/12)

O lado a lado com o GOG mostrou barris, minas e vigas no mapa. Regras 31 traz os barris: 3 por escaramuça, explosão do tamanho da carga
(base 50, a mesma da bazuca) com dano de carga, cadeia entre barris próximos. O valor é de projeto, sem medida: o próximo passo é
medir o barril do GOG com a rotina de cratera (breakpoint no Wine) e ajustar nas regras seguintes. Minas no mapa e vigas ficam para depois.

Correção sobre o barril (22/12): a nota anterior tratava o r50 em (973, 119), presente em toda execução do Wine, como indício do barril.
Isso é improvável: o r50 coincide com o raio da bazuca e aparece sempre no mesmo ponto, ou seja, é o disparo de abertura do próprio
roteiro das partidas de referência, não um objeto do mapa. Não há, portanto, nenhuma medida nem indício do barril do GOG; o valor do motor
(base 50) continua sendo de projeto e precisa de uma execução com um barril de verdade.

## Regras 32: minas no mapa (22/12)

Minas de cenário como no GOG: o gatilho (18 px, fusível de 1 s) e o tamanho (explosão da arma Mine, base 60, medida em ~34 de raio
equivalente) são valores de projeto/herdados; o tempo e a distância de gatilho do GOG não foram medidos. Vigas ficam para depois.

## Correção de critério (22/12)

O limite de ±40 % que aparece nestas notas não é um critério do projeto nem do Operador: não consta do `goal-objective.md` (que fala em
"tolerâncias explícitas") e foi usado por engano como régua de aceite. O alvo do Operador é cerca de 99 % de fidelidade ao GOG em tudo.
Toda linha acima marcada como "dentro de ±40 %", "diferença aceita" ou "valor de projeto" passa a ser pendência a medir e corrigir
em regras novas (as anteriores ficam congeladas): granada (GOG r40, motor 53), banana (r60, motor 40), barril, tempo e distância de
gatilho das minas, morteiro e demais armas ainda não conferidas contra a rotina de cratera.

## Regras 33: granada, bazuca e banana pelas chamadas de cratera do GOG (22/12)

Alvo do Operador: ~99 % de fidelidade ao GOG. Valores já medidos pela rotina de cratera que ainda divergiam: granada 3 s r40
(motor 53 → 40, tipo `charge` base 40), bazuca r50 (tipo `shell`, 53 → 50) e filhos da banana r60 (tipo `fragment`, 40 → 60;
o meteoro usa o mesmo tipo e acompanha). Regras anteriores ficam congeladas.

Regras 34: dinamite medida no GOG (partida gravada no laboratório, F5 segurada por 20 ticks, ponto de parada na rotina de cratera): uma cratera de raio 75
(escala 1920) 250 ticks depois do disparo, isto é, pavio fixo de 5 s. O motor usava raio 88 e pavio de 3,5 s. Agora `dynamite` tem base 75 e 300 ticks
(5 s a 60 Hz), e o ajuste de pavio das teclas 1 a 5 não vale para a dinamite. A cratera de raio 50 no tick seguinte, perto do worm, aparece também sem
nenhuma arma escolhida e não foi atribuída a nenhuma arma.

Regras 35: granada medida no GOG com a arma confirmada pelo HUD ("Grenade, 3 Sec"; F2 duas vezes, teclas 1 a 5 para o pavio). Os ticks do GOG correm a 50 por
segundo: com disparo em 250, a explosão veio em 302 (pavio 1 s), 403 (3 s, o padrão) e 504 (5 s, disparo em 252). A cratera tem raio 50 nas três, igual à medida
por pixels da regra 15 (disco de 46,5 a 50,8) e ao bazuca; o 40 da regra 33 vinha de uma gravação cuja arma não foi confirmada e fica corrigido. O motor passa a usar
base 50 e pavio padrão de 3 s (180 ticks) para `charge`; as teclas 1 a 5 já multiplicavam o ajuste por 60 ticks.

Regras 36: bomba de fragmentação medida no GOG com a arma confirmada pelo HUD ("Cluster Bomb (3), 3 Sec"; F3 três vezes, teclas 1 a 5 para o pavio). Disparo
(soltar o espaço) no tick 310; o portador explode com cratera r20 52, 152 e 252 ticks depois (pavios de 1, 3 e 5 s) e cinco bombinhas r20 explodem de 38 a 63 ticks
depois do portador. O motor usava pavio de 2,5 s, sem explosão do portador e filhos do tipo fragmento (r60). Agora: pavio padrão de 3 s, explosão do portador
(base 20) e cinco bombinhas do tipo pequeno (base 20). A mesma regra elevou a base do ataque aéreo a 20 de forma explícita (já era 20). A cratera r50 extra que aparece
um tick depois do portador (c0, tick 526) é a mesma anomalia das outras gravações e não foi atribuída à arma.

Regras 37: mina plantada medida no GOG numa partida personalizada (multijogador local, esquema Armageddon; a partida rápida do modo um jogador tem esquema fixo e não
oferece estas armas). F5 três vezes escolhe a mina (id 22 no registro de troca de arma do replay; o primeiro toque é perdido porque o turno ainda não começou),
disparo no tick 705 e uma cratera r50 no tick 1059, em (735,434) na escala 1920, a mesma nas gravações com as teclas 1 e 3 do ajuste de pavio: o pavio da mina vem
do esquema, não das teclas. O motor usava base 60 para `mine`; agora 50 (regras 37). O intervalo entre plantar e explodir (354 ticks do GOG) não foi calibrado:
mistura armar, cair e o pavio do esquema. Outras armas da linha F5 deste esquema: dinamite 21, mina 22, ovelha 23, toupeira 26.

Regras 38: banana medida no GOG numa partida personalizada com o esquema Blast Zone (o único dos doze esquemas locais com banana, míssil guiado, ataque
aéreo e barris no mapa). Ids de arma desse esquema no registro `33 11 <id> 01`: F1 3,4,5,1; F2 6 granada, 7 fragmentação, 8 banana, 9; F3 11 a 15; F4 16,17,18,20;
F5 21 dinamite, 22 mina, 23 ovelha, 24, 26 toupeira; F7 32 a 35 (ataque aéreo e afins); F8 37 a 40. O Blast Zone aumenta as explosões por 1,2 (a granada faz r60
nele contra r50 no Armageddon), então os raios medidos são divididos por 1,2. Banana: explosão própria r67 (base 56) 152 ticks de referência depois do disparo
(3 s), e os filhos saem com cratera r67 (base 56) cerca de 22 ticks depois. O motor usava pavio de 2,5 s, sem explosão própria, e filhos r60 (valor das regras 33,
medido com id forjado, que na verdade tinha sido uma granada). Agora a banana explode r56 aos 3 s e solta cinco filhos r56. Atraso de 22 ticks dos filhos, número
exato de filhos e mina do Blast Zone (barril r? ainda não medido) ficam para depois.

Correção às regras 38 (23/12): no Blast Zone a bazuca faz r50, igual ao Armageddon, então a escala 1,2 que usei para dividir o r67 da banana vale só para algumas armas (a granada faz r60 nele); não é um fator geral do esquema. O r56 da banana é uma estimativa pela razão banana/granada medida no mesmo esquema (67/60 × 50), não uma medida direta; refazer quando houver um esquema com banana e escala conhecida. Barril: oito disparos de bazuca no Blast Zone (força 25 a 80, mira para baixo 5 a 40) caíram no terreno perto do worm (r50 em x 640 a 1320, na escala 1920) e não chegaram ao barril da plataforma de baixo; falta um disparo com granada lançada ou uma partida com o barril ao alcance.

Velocidade de andar medida no GOG (23/12, `wk1`, `wk2`: partida personalizada Blast Zone, worm ativo andando com a tecla direita ou esquerda mantida; posição lida na árvore de tarefas, nó de unidade de 123 campos, x e y em ponto fixo 16.16 nos índices 7 e 8, as mesmas coordenadas das chamadas de cratera). Andando para a esquerda de x = 712,5 a 640,25 em 170 ticks de referência: 0,43 px por tick (≈ 21 px/s na escala 1920); para a direita em trecho plano 0,45 px por tick (732,5 a 746 em 30 ticks). O motor anda 1,15 px por tick de 60 Hz no mundo de 960 de largura (≈ 138 px/s na escala 1920), cerca de seis vezes mais rápido. NÃO alterado: a escala entre a tela e as coordenadas do mapa da referência ainda não foi conferida por captura (uma cratera r60 ocupa cerca de 37 px da tela de 640, o que sugere que a tela mostra uns 1000 px de mapa), e a lentidão medida precisa de uma segunda confirmação (por exemplo, o deslocamento do cenário entre dois quadros) antes de mexer na jogabilidade em novas regras.

Conferência da velocidade de andar por captura (`wk3`, mesma caminhada, quadros a cada 5 apresentações; a tecla desceu na apresentação 3019 e subiu na 3253, 234 apresentações para 200 ticks de referência): a tela de 640 mostra o mapa inteiro sem rolar, e o worm foi de cerca de 248 a 218 px (escala 512) entre as apresentações 3050 e 3200, cerca de 37 px na tela de 640 ou ≈ 110 px na escala 1920 do mapa, contra 51 a 66 unidades lidas na árvore de tarefas no mesmo intervalo. As duas leituras não batem (fator ≈ 2), então as unidades do nó do worm não são as das chamadas de cratera, ou a conversão entre apresentações e ticks está errada. Medida de velocidade em aberto; o motor continua com 1,15 px por tick. Não usar os 0,43 px por tick como valor de calibração até isto ser resolvido.

Regras 39: velocidade de andar do worm reduzida de 1,15 para 0,345 px por tick de 60 Hz (×0,3; a corrida rápida mantém a razão de 2). Critério: a árvore de tarefas e a captura deram o GOG andando 1,1 % (0,43 px/tick de 50 Hz em 1920) a 2,3 % (captura) do mapa por segundo, contra 7,2 % do motor; também a razão andar/gravidade (mesmas unidades da árvore, 0,43 e 0,24 px/tick²) é cerca de 1,8 ticks no GOG e 22 no motor. As duas medidas não concordam entre si (fator ≈ 2), então 0,345 px por tick (2,2 % do mapa por segundo) é um valor intermediário e não uma calibração exata; refinar quando houver um cronômetro externo. O teste de goldens ganhou limite de 6000 s: as partidas ficaram mais longas e passaram dos 1500 s padrão do ctest com a suíte em paralelo.

Regras 40: pavio da mina plantada. No GOG (esquema Armageddon, três gravações idênticas, `mn1`, `mn02`, `mn04`) a mina plantada no tick 705 explodiu no tick 1059, 354 ticks de referência depois (7,08 s), sem relação com as teclas 1 e 3 do ajuste de pavio. O motor usava 3 s; agora 425 ticks de 60 Hz. Fica sem medir se esse tempo é pavio, armar ou gatilho por proximidade (o worm ficou parado ao lado), e se muda com o esquema.

Regras 41: pulo medido no GOG (`jp1`, Blast Zone, Enter pressionado 2 ticks com o worm virado para a direita; posição do nó do worm a cada 10 ticks). Subida de 29 unidades até o ponto mais alto, cerca de 15 ticks depois de sair do chão (velocidade inicial ≈ 3,9 unidades por tick, coerente com os 0,24 unidades/tick² medidos na queda), e avanço de 2,25 unidades por tick enquanto está no ar (112 por segundo). O motor tinha só pulo vertical, com 140 px/s e gravidade 300 no mundo de 960, ou seja, 32,7 px de altura (a escala 1920 dá 14,5 para as 29 unidades do GOG), e sem velocidade horizontal. Agora: velocidade inicial −93 (altura 14,5) e velocidade horizontal de 56 px/s na direção do worm, zerada ao pousar ou bater numa parede (campo novo `horizontal_velocity`, no hash só a partir das regras 41). Usa a mesma suposição de escala 1920 dos nós que o andar; o salto para trás (Enter duas vezes) não foi medido.

Dano de queda (23/12, `jp2`, mesma gravação do pulo com capturas a cada 20 apresentações): depois do pulo para a frente, o worm caiu de y = 384 para y = 530 (146 unidades, escala dos nós) e a etiqueta de vida mudou de 200 para 197, ou seja, 3 de dano, sem nenhuma outra explosão na partida. É um único ponto: não dá para separar o limite sem dano da inclinação. O motor não tem dano de queda nenhum (só a condição de água). Fica para uma gravação com queda maior (e uma menor) antes de abrir regras novas.

Painel de armas no laboratório (23/12): o botão direito do host é o índice 1 em `button 1 1` / `button 1 0` (os índices 2 e 3 eram ignorados, por isso os cliques direitos antigos nunca abriam o painel); o esquerdo é 0. Com o painel aberto (`rp1`) dá para ler a grade por captura: cinco colunas, linhas F1 a F12, mais uma linha "Util." em alguns esquemas (Beginner). No Blast Zone o míssil guiado aparece quadriculado (bloqueado, atraso 1 rodada; ele continuou fora do ciclo de F1 por sete rodadas) e a linha F6 (ataques aéreos) vem vazia. No Beginner o míssil guiado está liberado desde o início (atraso 0). Falta escolher a célula: `mouse X Y 0 0` com X, Y absolutos em 640x480 não caiu na célula pretendida (cliques em (553,249) e (568,249) deram os ids 5 e 65, os da última célula da linha), o que sugere que o host trata o par como movimento relativo com limite do cursor. Míssil guiado e ataque aéreo continuam sem medida.

Regras 42: ovelha medida no GOG (`sh2`, partida personalizada, esquema Armageddon, F5 com quatro toques porque o primeiro se perde: ids 21, 22 e 23). Cratera r75 no tick 1902, 997 ticks de referência (19,9 s) depois do disparo no tick ~905, em (803, 495), a cerca de 57 unidades do ponto de partida, então a ovelha quase não andou (provavelmente presa no degrau). O motor usava o tipo `sheep` com 2,5 s de pavio e raio padrão; agora raio base 75 e pavio de 1196 ticks de 60 Hz. Não foi medido se o pavio muda quando a ovelha encontra um inimigo nem a velocidade de caminhada dela. Outro dado: `sh1` confirmou o pavio da mina (disparo 905, explosão 1259: 354 ticks de novo).

Regras 43: bomba-toupeira (id 26, no motor `molebomb`, "Burrower") medida no GOG (`ml1`, partida personalizada, esquema Armageddon, F5 com cinco toques, ids 21, 22, 23 e 26). Uma única chamada de cratera, r30, no tick 1626, cerca de 701 ticks de referência (14 s) depois do disparo no tick ~925, em (1385, 529). O motor tinha raio 45 e 2,5 s de pavio; agora raio base 30 e pavio de 841 ticks de 60 Hz. A trajetória da toupeira (andar, cavar) e se ela explode antes ao tocar um inimigo não foram medidas.

Armas de tiro medidas de novo no GOG por gravação em partida personalizada (Armageddon, F3 com toques extras porque o primeiro se perde): pistola (id 12, `hg1`): seis chamadas de cratera r5, uma a cada 30 ticks de referência (do tick 901 ao 1051, ou seja, os seis tiros levam 3 s); metralhadora giratória (id 14, `mg1`): vinte chamadas r5, uma a cada 4 ticks (do 901 ao 977, 1,6 s); arco (id 15, `lb1`): nenhuma cratera até o tick 1700 (a flecha não encontrou terreno no disparo escolhido). O raio r5 e as contagens 6 e 20 já estavam nas regras 20; o que não está no motor é o espaçamento no tempo, que dispara todos os tiros no mesmo instante. Modelar o intervalo exige uma fila de tiros por unidade (estado novo no hash), fica para uma regra futura.

Comparação de HUD por captura (23/12; GOG: quadros `wk3`, `jp2` e `hh1`; motor: partida demonstrativa com os recursos locais). O que já existe nos dois: relógio do turno em quadro no canto inferior esquerdo, barras de vida por time no centro inferior com a bandeira, barra de vento no canto inferior direito, nome e vida sobre cada unidade e seta sobre a unidade ativa. Diferenças vistas: o motor tem uma faixa superior de texto (equipe, tempo, vento, ajuda de teclas) e o nome da arma ali, o GOG não tem faixa e mostra a arma e a munição no canto inferior direito, junto do painel de armas aberto com o botão direito (grade de cinco colunas, linhas F1 a F12); o GOG mostra também o relógio da partida (00:00) acima do relógio do turno; a mira do GOG é uma cruz presa à unidade; o motor desenha o terreno com contorno e textura próprios do conjunto de recursos e o GOG usa o cenário do tema. Itens de comportamento (painel por botão direito, relógio de partida) estão como pendência de interface, sem mudar regras do jogo.

Regras 44: tiros espaçados no tempo. No GOG (`hg1`, `mg1`) a pistola dispara um tiro a cada 30 ticks de referência e a metralhadora giratória um a cada 4. O motor passa a disparar o primeiro tiro na hora e os demais a cada 36 ticks (pistola) e 5 ticks (metralhadora) de 60 Hz, e o turno só termina depois do último tiro. Novo estado no hash (tiros restantes e espera). Uzi e espingarda não foram medidas e continuam disparando tudo de uma vez.

Visual (sem mudança de regras): a faixa de texto do topo saiu; a janela mostra só o campo de jogo (960x540). A faixa antiga volta com ARTILLERY_DEBUG_HUD=1. A barra de força aparece só enquanto se carrega o tiro.

Gráficos da instalação (23/12, notas para o visual): a água do GOG fica em `DATA/Water/<cor>/Water.dir` (Blue, Green, Purple, Red, yellow; `colour.txt` dá a cor RGB). O banco 0 (a onda, ~100 KB) usa uma codificação diferente da do `Gfx.dir` e o decodificador atual o recusa; os bancos 1 a 11 (respingos, 32x32 a 44x33 px) são lidos normalmente. Por isso a água do motor ainda é desenho próprio. Os ícones do painel de armas não estão em nenhum banco de `DATA/Gfx/Gfx.dir` (nenhum banco tem 58 quadros pequenos) nem em `graphics/WeaponEditor`; podem estar no `resource.dat` ou no executável. A mira do GOG também não apareceu como banco pequeno com várias posições.

Tentativa de ler o banco 0 de `DATA/Water/Blue/Water.dir` (23/12): o banco tem um pré-cabeçalho de 10 bytes antes da contagem de quadros (12 quadros, tabela de 12 bytes por quadro com o deslocamento do fluxo no campo 7, deslocamentos 0, 31, 64, 98, 131, ...). Mesmo lendo a contagem e a tabela nesses lugares, o decodificador de fluxos atual não reconhece o conteúdo; a mudança foi desfeita. Fica para uma análise com o REA do código do jogo que desenha a água.

Água no executável (REA, 23/12, só endereços e nomes; nada de código copiado): a função em 0x57acb0 abre `data\Gfx\Water.dir` e, se falhar, `<pasta do tema>\Water.dir` (a água de `DATA/Water/<cor>`), e depois `Level.dir`; os três passam por uma rotina de leitura de índice (0x5663e0). A água é um objeto próprio que guarda o arquivo aberto (campo em +0x198 do objeto de 0x1bc bytes). Para ler o banco da onda é preciso seguir essa rotina de leitura e o desenho da água; não foi feito.

Regras 45: uzi espaçada no tempo. No GOG (`uz1`, Armageddon, F3 com quatro toques: ids 11, 12 e 13) a uzi dá dez crateras r5, uma a cada 6 ticks de referência (do tick 901 ao 955), ou seja, 7 ticks de 60 Hz; o motor passa a espaçar os tiros assim (a pistola e a metralhadora já eram espaçadas nas regras 44). Espingarda (`sg1`, id 11): uma cratera r25 no tick 945 em (1074, 384); o motor usa r20 desde as regras 29 (medida anterior), e como as duas medidas diferem não mexi no raio; o segundo cartucho não deixou cratera (erro de terreno ou sem alvo). Raios r5 da uzi nesta gravação contra r4 nas regras 28: também não alterado.

Regras 46: super ovelha r75. No GOG (`ss1`, partida personalizada com o esquema Blast Zone, F5 quatro vezes: ids 21, 22, 23, 24; Espaço nos ticks ~900 e ~1000) a super ovelha deixa uma cratera r75 no tick 1025 em (952, 346). O motor passa a usar r75 (voo reto e impacto inalterados).

Regras 47: dano de queda próprio do motor (parâmetro de jogo, não medido no GOG). Pouso com velocidade vertical acima de 260 px/s tira 1 ponto por 12 px/s excedentes (mínimo 1, máximo 25). Valores são ajustáveis em src/world.cpp (update_units).

Regras 48: dano de queda medido no GOG, substituindo o palpite das regras 47. Origem: a rotina de pouso da minhoca (esquema com versão 500, fator 50, constante 15728) dá, com v a velocidade vertical em unidades de 16.16 por tick de referência, dano = ((50 * (v - 540015)) >> 16) / 18 + 1 para v >= 540015 (8,24 px por tick) e zero abaixo. Confirmado no jogo rodando, forçando a velocidade logo antes do pouso: 9 px/tick caiu 7 pontos (a fórmula dá 7 para o pouso em 10,4 a 10,75) e 14 px/tick caiu 20 (a fórmula dá 20 para 15,1 a 15,4). Gravidade do nó da minhoca: 0,24 px por tick ao quadrado (queda livre medida). Convertido para o motor (960 de largura, 60 Hz): dano começa em 206 px/s e sobe um ponto a cada 9 px/s, sem teto além da vida. Vida da minhoca no GOG: mundo + 0x40ec + time * 0x51c + minhoca * 0x9c (leitura por tick). As quedas de 31 e 107 unidades nas gravações fd1/fd2 ficaram abaixo do limiar (141 px), coerente com a fórmula.

## Regras 49 (24/12): ovelha, toupeira, pavios e teclado — medido no GOG 3.8.1

Origem: revisão independente de 24/12 (OMM `sources/worms-armageddon-vita/references/2026-12-24-engine-review-pc.md`).
Tempos em ticks de 60 Hz; o GOG roda a 50 ticks/s (multiplicar por 1,2).

**Critério de aceitação:** a tolerância de ±40 % citada nas notas acima (regras 28 a 45) fica **aposentada**. Valia como
atalho de trabalho e não é critério de aceitação; cada regra é comparada com a medida do GOG, caso a caso, e o que não
bate fica listado como pendente.

Observado no GOG (replays no Wine, cada caso com a arma confirmada pelo id gravado no replay):

| Caso | Observado | Motor antes (48) | Motor (49) |
|---|---|---|---|
| ovelha, tempo até explodir | 997 ticks GOG = 1196 a 60 Hz | 600 (limite genérico) | 1196 |
| toupeira, tempo até explodir | 701 ticks GOG = 841 a 60 Hz | 600 | 841 |
| teclas 1 e 5 na granada | explode 58 ticks depois com 1 s e 258 com 5 s (3 s = 152) | segue | segue |
| teclas 1 e 5 no cacho (cluster) | idem granada (1 s: tick 1358; 5 s: tick 1558) | segue | segue |
| teclas 1 e 5 na banana | idem (1 s: 1358; 5 s: 1558) | segue | segue |
| teclas 1 e 5 na dinamite | sem efeito: tick 1552 nos dois | já fixa desde as regras 34 | igual |
| teclas 1 e 5 na mina plantada | sem efeito: tick 1659 nos dois | encurtava para 60 | fixa (425) |
| teclas 1 e 5 na ovelha e na toupeira | sem efeito: cratera no mesmo tick sem tecla, com 1 e com 5 | encurtava para 60/300 | fixa |
| ajuste entre turnos | o 5 s da granada **não** persiste: no turno seguinte volta ao padrão | zera a cada turno | igual |
| ovelha, segundo disparo | explode na hora (cratera no tick do segundo Espaço) | só no pavio | explode na hora |
| super ovelha | lançamento com queda e salto, anda no chão a 2 px/tick, **segundo Espaço** decola **sempre para cima** (ângulo 0, não segue a mira) a 8 px/tick (unidades de referência, 50 Hz; 4 abaixo da linha d'água), seta esquerda/direita gira o rumo (explosão em x=917 e x=961 contra 939 sem tecla), tecla para baixo sem efeito; colisão com o terreno explode | voo reto desde o disparo | **pendente** (rotina de voo lida no assembly em `0x50ac60`, giro de 0x5b0 em 65536 por tick de tecla, ou 8°, mensagens `0x2d`/`0x2e` em `0x50b400`; falta fixar duração do voo e o segundo disparo em voo) |
| corda | ainda não gravada | deslocamento instantâneo | **pendente** |

Motor: o limite genérico passa de 600 para 3600 ticks a partir das regras 49 (mantém a proteção contra projétil eterno
e preserva os replays antigos); `calibrate` observa até 1500 ticks e escreve o tempo **negativo** quando a observação
terminou sem explosão, para não registrar uma interrupção como explosão. Teclas 1 a 5 ligadas no PC (`XK_1..XK_5`), com
o L2 do Vita (ciclo) preservado; o painel mostra o pavio escolhido nas armas que o aceitam. Testes novos:
`artillery_timing` (tempo de explosão ovelha/toupeira/mina/dinamite, pavio por arma, segundo disparo da ovelha) e
`keyboard_fuse` em `controls_tests`.

Pendente / dúvida registrada: o raio da cratera no pavio de 1 s não foi comparado; a taxa de desvio da super ovelha com
as setas (o desvio medido foi de ±22 px em cerca de 6 ticks, sem a curva completa) e a explosão da super ovelha 26 ticks
após a decolagem (por tempo ou por choque) precisam de mais um cenário antes de mudar a regra; a corda não foi medida.

## Regras 50 (24/12): super ovelha — GOG 3.8.1, assembly (`WA.s`) e Wine

Observado no GOG (replay no Wine, estado por tick sob gdb, Blast Zone, id de replay 24 com 4 toques de F5):
lançada, a super ovelha cai e anda no chão a 2 px/tick de referência (1920 de largura); o **segundo Espaço** a faz decolar
sempre **para cima** a 8 px/tick (400 unidades/s a 50 Hz), sem seguir a mira; esquerda/direita giram o rumo; a explosão
ocorre ao encostar no terreno (r75). Duas decolagens (tick 1400 e tick 1500) deram explosões a 26 e 19 ticks, ambas contra
o relevo; não houve fim por tempo. Pontos de escrita da velocidade e da posição vistos por watchpoint de hardware: `0x50ad17`/`0x50ad1d`
(rotina `0x50ac60`).

Lido no assembly (só números e condições; nada copiado): velocidade 8 (4 abaixo da linha d'água); vx = sen(rumo)·v e
vy = −cos(rumo)·v com tabela de 1024 passos; rumo zerado na decolagem (`0x50af40`); mensagens de seta `0x2d`/`0x2e`
(`0x50b400`) somam ∓0x5b0 em 65536 do círculo por tick de tecla, ou 8° por tick a 50 Hz.

Motor (regras 50): o disparo anda como a ovelha (pavio 1196 ticks); o segundo disparo decola reto para cima a 200 px/s
(8 × 50 / 2 por causa da escala de 1920); as setas giram 400° por segundo; terreno ou unidade encostando explode;
estado `airborne`/`heading` no hash. Teste novo em `artillery_timing`: anda 90 ticks, decola, esquerda e direita desviam
o voo. Pendente: segundo disparo em voo (rotina `0x50b020`, modo 2), velocidade pela metade debaixo d'água, pavio exato
da super ovelha (usei o da ovelha) e a **corda** (arma ainda não identificada; id 19 do Beginner em F4 não é a corda).

### Tabela de armas do GOG lida da memória (24/12, ids de replay = índices da tabela)

Achada pelo assembly (`0x50ca1f`/`0x51af14`: entrada da arma = tabela em `mundo+0x510` + id × 0x1d0 bytes) e lida sob gdb
com a partida rodando no Wine (arquivos derivados ficam fora do Git). Cada entrada guarda classe (+0x30) e subtipo (+0x34)
seguidos dos parâmetros da arma. Classes: 1 arremesso/disparo, 2 arma que anda ou explosivo plantado, 3 tiro instantâneo,
4 ferramenta/utilidade. Valores já usados pelo motor conferem com a tabela: o campo de ajuste de pavio vale 1 em
granada (6), cacho (7) e banana (8) e 0 em ovelha (23), super ovelha (24) e toupeira (26), o que explica as teclas 1 a 5
medidas. **A corda é o id 37: classe 4, subtipo 6.** No assembly, a classe 4 subtipo 6 entra nos tratadores de
estado do worm `0x51d100` (estado 0x67, setas somam ∓0x200 numa variável de 16.16 limitada por uma opção do esquema) e
`0x51b7f0` (estado 0x70 ao lançar). Pendente: ler a rotina da corda propriamente dita (ancoragem, balanço, comprimento)
antes de gravar o próximo teste no Wine; a gravação feita só com F8 prova que o id 37 é selecionável, que a corda
prende (a tecla para cima puxou o worm de 722,386 até 852,297 em cerca de 70 ticks, 2,3 px/tick de referência, e
parou ao chegar) e que com o worm no chão a seta lateral não balança.

## Corda (id 37): estrutura e medições de estado no GOG 3.8.1 (24/12)

Fonte: rastro de estado do replay `rq_u` (tree de 0x1ac bytes do worm por tick, sem código do jogo). Números
derivados, sem trecho de assembly. Unidades de posição: as mesmas do rastro (x,y do nó); converter antes de usar no motor.

- Estado do worm na corda: 0x7b (123) durante o balanço; o lançamento passa por 0x70.
- Comprimento do caminho em +0xc8 (16.16): começou em 166,0 px e ficou em 166,0 até o início do encurtamento.
- Encurtamento com a seta para cima: 166 → 146 → 126 → 106 → 86 → 66 → 46 → 26 → 10 px, uma redução de 20 px a cada 5 ticks
  (4 px por tick, 0x40000 por tick). Parou em 10,0 px (mínimo observado).
- Balanço: após encurtar, a posição oscila de (849,2; 281,8) para (850,6; 296,4) e a velocidade cai a zero em cerca de 60 ticks.
  Ângulo em +0x8c (unidades de 65536 por volta): 23916 → 16138 → 10073 → 6821 entre os ticks 1440 e 1500.
- Constantes de código (a confirmar no motor): passo do raio de lançamento de 20 px por tick (+0xc9 += 0x140000 em 0x519a60);
  caminho com segmentos de 8 px (0x5008d0, 0x4fd360); impulso lateral com fator 0x1999 e vertical de 4 px por tick (0x513f00).
- Rotinas de estado e de caminho: 0x519a60, 0x513f00, 0x500d00, 0x5008d0, 0x4fd360, 0x4fd4c0 (varredura de colisão ao longo
  do arco), 0x4fcdf0/0x4fd640/0x4fc280/0x4fe070 (atualização geral do objeto). Não confirmado: o integrador do pêndulo
  (quem escreve +0x8c a cada tick) e o máximo do comprimento (campo +0x260, fora do rastro atual).
- Pendente: validar o pêndulo contra a sequência de ângulos acima antes de implementar; medir o máximo de comprimento.

## Regras 51 (24/12): corda implementada no motor

Implementação própria, sem código do jogo:
- Escala: as unidades do nó do GOG valem 2 px do motor (ver a nota de gravidade em world.cpp). As constantes abaixo
  já estão em px do motor: ponta a 500 px/s (1000 ref.), reel a 100 px/s (200 ref.), mínimo 5 px (10 ref.), máximo 189 px (378 ref.).
- Lançamento: a ponta voa na direção da mira a 500 px/s do motor (1000 unidades do nó, 20 por tick de 50 Hz). Fixa-se ao tocar o terreno (`terrain_.solid`).
  Sem terreno ao alcance de 960 px ou fora do mundo, a corda não prende.
- Encurtar (seta para cima, `aim > 0`) e alongar (`aim < 0`): 100 px/s do motor (200 unidades do nó, 4 por tick de 50 Hz), mínimo de 5 px.
  Medido no GOG: 166 → 10 px em 4 px por tick (rastro `rq_u`).
- Balanço: pêndulo sob a gravidade do motor (`gravity_for`, com fator de pouca gravidade), mais torque de 4 rad/s² por unidade
  de seta para a esquerda/direita (valor próprio, sem medida). Amortecimento de 19/20 a cada cruzamento da vertical
  (fator lido no assembly, rotina `0x4fcdf0`).
- Terreno que bloqueia a posição do balanço fixa a minhoca na corda (zera a velocidade angular). Só o pulo solta a corda.
  O rastro `rq_u` mostra a corda mantendo a minhoca encostada a 10 px sem soltar; por isso a corda não se solta ao tocar o chão.
- Pulo solta a corda e mantém a velocidade tangencial.

Pendente (não medido no GOG, não é dado de referência ainda):
- Comprimento máximo da corda: o campo +0x260 recebe byte(+0x4349) × 21/5 px (rotina 0x5199b0). O byte é inicializado com 100
  no padrão (0x539100, daria 420 px) e sobrescrito pelo valor do esquema carregado (0x53ad80, byte +0xd8a3 do bloco de
  opções). Lido no GOG (rastro do replay rq_u, tick 700, esquema Blast Zone): byte = 90, máximo = 378 px.
  O motor usa 378 px; esquemas Beginner e Armageddon ainda não foram lidos (o motor não tem seleção de esquema).
- Torque do balanço por seta (valor 4 rad/s²) e o fator de amortecimento aplicado de fato no GOG.
- Período do balanço livre (replay `rq_air`: salto no tick 1400, corda no 1430, sem tecla depois): a corda fixa em 122 unidades
  do nó e a minhoca oscila com meio período de 65 a 68 ticks de 50 Hz (período ≈ 134 ticks = 2,67 s). Um pêndulo com g = 600
  unidades/s² (300 px/s² do motor) e L = 122 daria ≈ 2,92 s com a correção de ângulo grande; o GOG está cerca de 9 % mais
  rápido. Pendente: explicar a diferença (gravidade da corda, massa ou amortecimento) antes de fechar o torque.
- Se a corda entra no estado de balanço direto ao prender, ou passa por um estado intermediário.

## Regras 52 (24/12, Haiku): super ovelha — nível da água e duração do voo (só leitura, sem mudança de código)

Lido no disassembly (`0x50ac60`, `0x526500`, `0x537320`; só números e condições):

- Velocidade do voo: 8 unidades de referência por tick acima da linha d'água e 4 abaixo dela (já implementado no
  motor como 200 px/s; a metade debaixo d'água ainda não).
- A linha d'água é o campo `+0x5e0` do mundo, calculada em `0x526500` como `(100 − X) × H / 100`, onde `H` (`+0x77c4`)
  é a altura do mapa e `X` (`+0x7780`) um percentual. Com `X = 0` a linha fica no fundo do mapa, ou seja, a ovelha só
  fica debaixo d'água depois que a água sobe. O valor inicial é 100 (`0x537320`).
- Não achei a rotina que altera `X`. O decompilado só tem uma referência a `+0x7780`, e o `WA.s` o usa como base de
  tabela (`0x7780(%eax,%edx,4)`, em `0x520654`), não como escalar. Por isso não implementei a metade da velocidade
  dentro d'água: a condição depende de um estado da água que ainda não foi identificado.
- Duração do voo: a rotina `0x50ac60` não tem limite de tempo. O voo termina no impacto (terreno ou unidade), o que
  coincide com as medidas de 24/12 (explosões a 26 e 19 ticks, sem fim por tempo). O motor já faz isso.
- Dúvida de escrita: o timer `+0x7790` (50 ticks) é ajustado em `0x50ac60` quando a ovelha está abaixo da linha d'água.
  Não sei ainda se é a morte por afogamento ou outra coisa.

Próximo passo (disassembly primeiro): achar quem escreve no estado de água (`X`, `+0x7780`) em `WA.s`, pelos
endereços que usam `0x7780` com `mov`/`add` e pela tabela indexada, e confirmar o que o timer `+0x7790` faz.

### Linha d'água: origem de X (+0x7780), 24/12, só leitura

- O campo X (`+0x7780`) não é escrito por código no mundo: é lido do arquivo da fase. A chamada em `0x57ba1b` passa
  os endereços de `+0x777c` (Y) e `+0x7780` (X) como saídas para o leitor `0x575bc0`, que abre o arquivo binário e lê
  quatro inteiros de cabeçalho (16 bytes), depois Y (bytes 16 a 19) e X (bytes 20 a 23), depois a contagem e a tabela.
- Ou seja, a linha d'água de cada fase vem dos dados da própria fase, e o motor precisaria ler esses valores (ou
  guardar a tabela das fases do GOG) para reproduzir a metade da velocidade debaixo d'água.
- Não identifiquei o nome do arquivo de fase (o caminho sai de `[+0x24] + 0xdaac`, montado em tempo de execução) nem
  o valor de X para cada fase. A rotina que chama o leitor não está no decompilado (faixa 0x57b950–0x57bd1f).
- Decisão: não implementar a metade da velocidade debaixo d'água enquanto o formato da fase e o valor de X não estiverem
  confirmados; a regra ficaria presa a um dado que o motor ainda não lê.

### Corda: gravidade no modo de caminho (24/12, só leitura)

- `0x4fc280`: quando o objeto está em modo de caminho (`+0xbc != 0`, como na corda presa), a velocidade recebe
  `+0x22c(mundo) × +0x60(objeto)` em 16.16 (ou seja, a gravidade é um fator por objeto vezes um valor do mundo).
  Fora do caminho, o ramo chama `0x4fcb30`.
- `+0x22c` é escrito por `0x4fc6d0` e outras rotinas a partir de valores do estado da fase (`+0x528`, `+0x2c`). Ainda
  não medi o valor usado pela corda nem `+0x60` durante o balanço. Esses dois números definem a gravidade efetiva do
  pêndulo e são o candidato mais provável para os ~9% de diferença no período (motor usa g = 300 px/s²).
- Próximo passo: medir `+0x22c` e `+0x60` no trace do balanço livre (`rq_air`) e comparar com o período medido.

## Regras 53 (24/12): balanço da corda, fator de rigidez calibrado

Medida no GOG (trace de 50 Hz, `rq_air`, um tick por linha, `gog-dyn1`): corda presa em 122 unidades do nó (61 px do
motor, pelo fator 2), balanço sem entrada. Picos de |θ| em 1500, 1565, 1633, 1698 e 1765 (0,50; 0,36; 0,18; 0,14;
0,06 rad). Meias oscilações de 65, 68, 65 e 67 ticks: **meio período ≈ 66,25 ticks = 1,325 s**, quase independente da
amplitude entre 0,06 e 0,5 rad.

Com a gravidade de queda livre medida no mesmo trace (vy +15728 por tick em 16.16, ou 600 unidades/s² = 300 px/s²) e
o comprimento de 122 unidades (confirmado: distância minhoca–âncora = `+0xc8` em todos os ticks presos), o pêndulo
exato dá meio período de π√(L/g) = 70,8 ticks (1,417 s). O GOG é ~6 % mais rápido em meio período, ou seja ~14 % mais
rígido. A diferença não cresce com a amplitude, o que favorece um fator constante em vez de erro de integração.

Motor (regras 53): `rope_restoring_scale = 1,14` multiplica a gravidade só no balanço da corda
(`src/world.cpp`, `update_rope`). Mecanismo no GOG não identificado.

Dúvida aberta: a causa física do fator 1,14. Hipóteses testadas e descartadas: (a) gravidade de caminho diferente da
queda livre (`+0x60 = 65536`, então o termo de `0x4fc280` é igual à queda livre); (b) comprimento efetivo menor (a
distância mede exatamente 122); (c) integração com velocidade não projetada (simulação não reproduz o balanço). Não
testei a escala do seno (tabela de 1024 passos) nem o ganho de energia na colisão com o terreno.

Teste automático do período não foi incluído: com a geometria de disparo da corda (a 50°, presa a um muro de 20 px) o
arco inferior sempre encosta no chão, e o motor zera a velocidade angular. Validação do período fica nos dados acima.

Torque do balanço (`swing_torque = 4 rad/s²`) continua sem medida: pendente de um replay com a tecla de lado durante o
balanço.

### Correção (24/12): a origem de X não é o Level.dir

- A nota anterior dizia que X vem dos bytes 20 a 23 do arquivo da fase. Conferi nos `DATA/Level/*/Level.dir` do GOG
  (Forest, Desert, Hell, Snow, Jungle, Space) e não bate: o arquivo começa com o número 441600324 e depois o próprio
  tamanho do arquivo, ou seja, é um contêiner de diretório (formato parecido com o `Gfx.dir`), não o cabeçalho lido
  por `0x575bc0`.
- Logo, o arquivo que `0x575bc0` abre ainda não está identificado, e X (`+0x7780`) continua sem origem confirmada.
- Pendência: identificar o arquivo lido por `0x575bc0` (o caminho sai de `[+0x24] + 0xdaac`) e só então decidir como
  o motor obtém X. Até lá, a metade da velocidade debaixo d'água não entra no motor.

### Torque do balanço da corda (24/12, preliminar, sem mudança de regras)

- Dúvida: com a tecla de lado pressionada durante o balanço, qual aceleração angular extra o GOG aplica? O motor usa
  `α += move × 4 rad/s²` (provisório).
- Dois replays do GOG com o mesmo gancho de disparo: tecla de esquerda (cb) e de direita (cd), ticks 1460 a 1468, trace
  de 50 Hz por tick. Dentro de cada execução: ajuste linear do resíduo `α − (a + b·θ)` nos ticks 1442 a 1456 (antes da
  tecla) e média do resíduo durante a tecla (ticks 1461 a 1467).
- Resultado: esquerda −1,2 rad/s² (âncora 120 px), direita +2,4 rad/s² (âncora 122 px). Média de módulo ≈ 1,8 rad/s².
- Limites: duas execuções com ganchos diferentes (a mesma entrada gera âncoras diferentes, 856,78/287,62 e 856,75/284,04),
  o modelo do pêndulo não ajusta bem antes da tecla (resíduo deriva) e o efeito pode depender do comprimento da corda.
  Por isso não troquei o valor no motor; o torque continua 4 rad/s² até uma medida reproduzível.
- Próximo passo: repetir a mesma tecla várias vezes na mesma execução (ou com ganchos iguais) e ver se o resultado se
  estabiliza entre ~1 e ~2,5 rad/s².

### Torque do balanço: pista na rotina do estado 0x7b (24/12, sem mudança de regras)

- `0x513f00` (lido no disassembly): com a tecla de lado pressionada, chama `vtable+0x44` com
  `((x78 − x77) × 0x1999, 0x1999)`, ou seja, um impulso lateral de ±0,1 nó por tick (0x1999 em 16.16) e uma componente
  vertical constante de 0,1, a cada tick com a tecla segurada. Sem tecla, não chama. Não confirmei se `vtable+0x44`
  soma à velocidade ou é uma aceleração.
- Previsão: aceleração lateral de 0,1 nó/tick² = 250 nó/s² (125 px/s²) dá α = a/L = 250/122 ≈ 2,05 rad/s². Nesse caso o
  efeito depende de 1/L, e não é um torque constante como o motor usa hoje (4 rad/s²).
- Medida em uma execução com três janelas de tecla (esquerda 1460–1468, direita 1520–1528, esquerda 1580–1588): resíduos
  −1,27, −0,46 e +0,06 rad/s². Não concordam com a previsão nem entre si. O método de resíduo (ajuste linear do pré-tecla)
  não isola o efeito entre janelas separadas por travessias de zero.
- Conclusão: o mecanismo provável é o impulso lateral de 0x513f00, mas não está verificado. Não troquei o modelo do motor.
  Próximo passo: medir o efeito com uma tecla curta em um ponto do balanço sem travessia por zero, e checar se a
  velocidade do objeto muda pelo impulso (ou se o efeito é aceleração) lendo `vtable+0x44`.
