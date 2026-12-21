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

Ainda sem medição: trajetória de projéteis (os nós de projétil não aparecem no
`tree` dos traces atuais), vento e raios/danos por arma.
