# Calibração e diferenças aceitas

O motor não copia código nem dados de nenhum jogo. Os números abaixo são
próprios e ajustáveis; diferenças em relação a uma referência são aceitas desde
que registradas e medidas.

## Constantes da simulação (regras 7)

| Grandeza | Valor | Onde |
| --- | --- | --- |
| Passo | 1/60 s | `tick_seconds` |
| Gravidade | 190 px/s² | `gravity` em `src/world.cpp` |
| Vento | -12..12, sorteado por turno, soma na velocidade horizontal | `start_turn` |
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
