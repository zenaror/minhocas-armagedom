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
