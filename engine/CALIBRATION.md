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
