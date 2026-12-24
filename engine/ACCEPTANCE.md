# Aceite da meta do motor (estágio PC)

Cada critério da meta contra a evidência no repositório (branch `engine/rewrite`).

| Critério | Evidência |
| --- | --- |
| Núcleo portátil, passo fixo, estado verificável, build PC reproduzível | `artillery_core` C++17 a 60 Hz, hash FNV-1a; `cmake -S engine -B DIR -G Ninja && ninja -C DIR && ctest --test-dir DIR` (Release, 18/18, ~140 s); compila com clang 18 e `arm-vita-eabi-g++` sem avisos (`tools/portability_check.sh`) |
| Partida completa: terreno gerado e destrutível, unidades, turnos, armas, dano, vitória, IA, interface PC | `main_x11.cpp`, `world.*`; 7 armas, 3 arenas, IA com escolha de arma; fluxo menu → partida → replay verificado no binário X11 |
| Partidas personalizadas, múltiplas equipes, treino, missões, arsenal, saves/replays, câmera, áudio | páginas Custom/Practice/Challenges/Replays do menu; até 6×4; arsenal; saves parciais e fitas ARTR 1–3; `camera.*`; áudio 48 kHz e música em streaming |
| Determinismo e replay; cenários e jogos completos | `artillery_replay` (record/verify/run); 6 fitas e 161 cenários fixados; goldens idênticos em -O0..-O3 e GCC/clang; regras 1–17 versionadas, goldens nunca recalculados para esconder divergência |
| Comparativo com o GOG, tolerâncias e evidências explícitas | `CALIBRATION.md`: tick 50 Hz, gravidade, vento, carga (linear, 5 %), dano por disparo (45 contra 43), raio (cratera) por ajuste de disco (bazuca, granada, dinamite) e por limites/estimativas (morteiro meio disco, fragmentação, míssil guiado qualitativo, ataque aéreo por tamanho de remendo; tolerância ±40 % do raio), tabela final de cobertura; escala vertical única como diferença aceita |
| Pronto para camada Vita; controles preservados | `controls.*` espelha o mapeamento do Vita; núcleo sem E/S; orçamento medido em x86 (`artillery_bench`); desempenho/ARM real é a meta posterior, fora deste estágio |
| Código aberto, licença, sem dados comerciais | MPL-2.0; mídia do GOG só por caminho local opcional (`--resources`); arte própria (`ART.md`) |
| Registro na OMM | fonte `2026-12-21-engine-claude-progress.md` (marcos 1–25) e handoff |
| Branch local, sem push; Vita/MCP não acessado | commits locais só de Rafael Zenaro; nenhuma chamada Vita |

Fora deste estágio por decisão do Operador: execução, hash cruzado e desempenho
em ARM/Vita e adaptadores Vita (após o motor PC pronto e o MCP liberado); online
e ad hoc.

## Limites registrados (estágio PC)

- Áudio: validado por testes do mixer (32 explosões em 16 vozes) e do streaming de música;
  rodada do `artillery_pc` com áudio ligado pelo driver `disk` do SDL (900 quadros, 454 blocos,
  0 quedas, 1,46 MB S16LE 48 kHz estéreo, pico 5644, 79 014 amostras não nulas); nenhuma escuta em
  alto-falante neste ambiente (o SDL sob Xvfb não abre a saída HDMI e o
  motor cai para silêncio sem afetar a simulação).
- Raios do GOG: bazuca, granada e dinamite por ajuste de disco; morteiro (meio disco),
  fragmentação, míssil guiado (qualitativo) e ataque aéreo (tamanho do remendo) por limites,
  com tolerância ±40 % do raio (`CALIBRATION.md`); crateras sem disco único impedem ajuste.
- Push, publicação e integração dependem de autorização; Vita/ARM e online/ad hoc ficam
  para etapas futuras.

## Arsenal completo (regras 18)

Pedido do Operador: cobrir todas as armas do arsenal do jogo de referência, com implementações
próprias (`src/arsenal.inc`, tabela de dados `WeaponDef`; nomes e textos próprios). 53 armas
selecionáveis nas regras 18 (as 8 anteriores mais 45 novas), em onze comportamentos: balística,
com espoleta (quica, anda, voa, se divide), teleguiada, arma de fogo instantânea, corpo a corpo,
ataque aéreo, ferramenta de terreno (viga, maçarico, furadeira), movimento (teletransporte,
impulso, gancho, queda lenta), efeito global (tremor, chuva de blocos, perda de metade da vida,
igualar vida, cura), turno (pular, desistir, trocar de unidade) e alternâncias (baixa gravidade,
andar rápido, mira a laser, camuflagem). Teste `artillery_arsenal`: cada arma é usada em uma
partida própria, duas vezes, com o mesmo hash, e emite o evento de disparo; 27 de 53 têm efeito
visível no cenário padrão (mira para cima, sem inimigo ao alcance, para as demais). Diferenças
aceitas: valores de projeto sem calibração pelo GOG (exceto as armas já medidas); cordas,
jetpack e paraquedas são versões simplificadas (salto/impulso e queda lenta), minas explodem por
espoleta, sem proximidade; efeitos puramente visuais (laser, camuflagem) só alternam um estado.

IA (regras 18): além de bala, morteiro e cápsula, a IA considera arco, bala pesada e garrafa de fogo
(armas balísticas de impacto); as demais exigem alvo ou espoleta e ficam só para o jogador.

Arte (regras 18): seis sprites próprios novos para as famílias do arsenal (flecha, ave, mina, chama,
andador, peso) além dos oito anteriores; as demais armas reutilizam o sprite da carga ou da bala.
Sons por arma continuam compartilhados (explosão, disparo e quique).

Regras 21: cinco armas a mais (homicida de curto alcance, escavador, lança-chamas, botijão de gás e bala
teleguiada), 58 selecionáveis; teste `artillery_arsenal` com a mira abaixada: 38 de 58 com efeito visível.
O roteiro de equivalência com o jogo de referência (recursos, mapas, menus, missões) está em `ROADMAP.md`.

## Estado em 22/12 (commit d286c3c) e diferenças aceitas

Entregue: 58 armas próprias, 5 arenas procedurais com 4 temas de cor e objetos de cenário (só visuais),
mapa customizado a partir de imagem (`--map`, gravado na fita), opções de som, 6 desafios próprios,
leitor opcional de `.IMG`/BMP/WAV de uma instalação local (nada de mídia no repositório).

Diferenças aceitas, com tolerância de ±40 % do raio nas armas medidas:
- míssil guiado: medido em bloco plano (22/12): disco equivalente r ≈ 57 px, motor dentro de ±40 %;
- ataque aéreo: medido em bloco plano (22/12): r ≈ 45,5 px por bomba (largura 199 = 4·27 + 2r), motor 40 (−12 %);
- armas novas sem medida no GOG: valores de projeto, marcados como não calibrados;
- socos e bola de fogo: o GOG não escava terreno; o motor escava (diferença de projeto).

Pendente: campanha de missões com objetivos variados, fluxo de partida rápida/treino mais completo e
as rodadas de calibração no Wine das armas ainda sem medida.

Regras 22: desafios com arma travada (`Config::weapon_lock`, gravado na fita); dois desafios novos
("Bazooka only", "Mortar rain"), 8 no total. CTest 24/24 com 27 goldens r22.

Regras 23: objetivo de desafio "sem dano às suas unidades" (`Config::objective`, gravado na fita); dois desafios novos
("Clean run", "Careful caverns"), 10 no total. CTest 25/25 com 27 goldens r23.

Regras 24: o maçarico passa a base 27 (medida no Wine: remendo de 108x59, 3864 px). Medidas extras desta rodada:
granada com 3 s (dentro da tolerância), mina (-12 %, dentro). CTest 26/26 com 27 goldens r24.

## Cobertura da calibração e diferenças aceitas (22/12, commit e550cc2)

Medidas no GOG (Wine) com resultado quantitativo: bazuca, granada (e variante de 3 s), dinamite, morteiro (meio disco),
fragmentação, banana, kamikaze, escopeta, uzi, pistola/minigun, mina (-12 %), maçarico (ajustado nas regras 24),
corda (0 px, como o motor). Só limite inferior: ataque aéreo (≥~42 px por bomba, motor 40) e míssil guiado
(≥37 px, motor 45). Sem medida possível no esquema do laboratório (os índices 4, 22, 25 e 26 não disparam):
as demais armas novas; seguem com valores de projeto, marcadas como não calibradas, tolerância alvo ±40 % do raio.
Esse é o limite de evidência desta etapa, não uma afirmação de equivalência. A meta aceita diferenças desde
que registradas e calibráveis; novas medidas viram regras seguintes com goldens próprios.

Regras 25: raios de impacto da garrafa incendiária (base 7) e do botijão de gás (base 2), a partir das medidas do
Wine (134 px e 0 px); o dano passa a vir principalmente das chamas. CTest 27/27 com 27 goldens r25.

Regras 26: objetivo de desafio "manter viva a primeira unidade" (`Config::objective` = 2); dois desafios novos
("Escort duty", "Lone guard"), 12 no total. CTest 28/28 com 27 goldens r26.

Regras 28: raios medidos pela rotina de cratera do GOG (breakpoint no Wine, terreno plano): ataque aéreo vira 4 bombas r24
(eram 5 × r40), morteiro 18 (era 36), metralhadora de mão 4 (era 10). Banana (r60, motor 40) e granada (r40, motor 53)
ficam dentro de ±40 %. CTest com 27 goldens r28 e tabela `calibration_rules28.csv`.

Regras 29: escopeta com raio 20 (chamada de cratera medida no GOG: r20 por tiro; era 12). Bomba de fragmentação: GOG 5 × r16
contra fragmentos r40 do motor, diferença registrada (tipo de filho compartilhado com a banana).

Regras 30: os fragmentos da bomba de fragmentação usam o tipo pequeno (base 20, medido r16 no GOG); o ataque aéreo vai de 24 a 20.

Regras 31: barris explosivos no mapa (3 por partida de escaramuça, posições derivadas da semente, caem se o chão some, entram no
hash); qualquer explosão que os alcance os detona com uma explosão do tamanho da carga (base 50), e as cadeias se resolvem em ordem.
O tamanho da explosão do barril é valor de projeto: o barril do GOG ainda não foi medido pela rotina de cratera.

Regras 32: minas no mapa (3 por partida de escaramuça, afastadas das unidades iniciais): uma unidade a menos de 18 px a arma, e
ela explode um segundo depois com a explosão da arma "Mine"; qualquer explosão que a alcance a detona na hora. Entram no hash.
O tamanho vem da arma Mine já calibrada (base 60); o comportamento de gatilho do GOG ainda não foi medido.

Regras 33: raios medidos no GOG passam a valer: granada r40, bazuca r50, filhos da banana r60 (escala 1920; o motor usa metade).
Regras 34: dinamite r75 e pavio fixo de 5 s, medidos no GOG.
Regras 35: granada r50 e pavio padrão de 3 s, medidos no GOG com a arma confirmada.
Regras 36: bomba de fragmentação com explosão do portador r20, cinco bombinhas r20 e pavio padrão de 3 s, medidos no GOG.
Regras 37: mina r50 medida no GOG em partida personalizada.
Regras 38: banana r56 com explosão própria e pavio de 3 s, medida no GOG (Blast Zone).
Regras 39: andar do worm ~3x mais lento (estimativa entre duas medidas do GOG que divergem).
Regras 40: mina plantada explode 7,08 s depois (medido no GOG, Armageddon).
Regras 41: pulo mais baixo (14,5 px) e salto para a frente de 56 px/s, medidos no GOG.
Regras 42: ovelha r75 explode 19,9 s depois (medido no GOG, Armageddon).
Regras 43: bomba-toupeira r30 explode 14 s depois (medido no GOG, Armageddon).
Regras 44: pistola (30 ticks) e metralhadora (4 ticks) com tiros espaçados no tempo (medido no GOG).
Regras 45: uzi com tiros espaçados no tempo (7 ticks, medido no GOG).
Regras 46: super ovelha com cratera r75 (medida no GOG, Blast Zone).
Regras 47: dano de queda próprio do motor (limiar 260 px/s, máximo 25).
Regras 48: dano de queda com a curva medida no GOG (limiar 206 px/s, um ponto a cada 9 px/s).
Regras 49: ovelha e toupeira com o pavio medido (1196/841 ticks), teclas 1-5 só nas armas que as aceitam, segundo disparo da ovelha; super ovelha e corda pendentes. A tolerância de ±40 % está aposentada como critério.
Regras 50: super ovelha anda como a ovelha, decola reto para cima no segundo disparo e as setas giram o rumo (GOG + assembly); corda pendente.
Regras 51: corda (id 37) com lançamento da ponta a 1000 px/s, fixação no terreno, encurtar/alongar a 200 px/s com mínimo de 10 px, balanço sob a gravidade do motor, pulo solta; GOG medido no encurtamento e na fixação; velocidade de lançamento, comprimento máximo e torque do balanço ainda sem medida direta no GOG (ver CALIBRATION.md).
