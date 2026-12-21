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

O executável aceita `--seed N`, `--teams 2..6` e `--units 1..4`. Use
`--hotseat` para jogar com equipes humanas no mesmo PC ou `--demo` para
observar uma partida entre equipes controladas pela IA.

| Comando | Ação |
| --- | --- |
| ← / → | Caminhar e orientar a unidade |
| ↑ / ↓ | Ajustar a mira |
| J | Pular |
| Tab | Trocar de unidade antes do deslocamento |
| W | Selecionar uma das duas armas iniciais |
| Espaço | Segurar para carregar, soltar para disparar |
| R | Começar uma partida em novo terreno |
| Esc | Fechar |

## Organização

- `src/world.hpp` e `src/world.cpp`: núcleo portátil, passo fixo de 60 Hz,
  geração por seed, terreno destrutível, física, turnos, projéteis, dano,
  seleção de unidades, IA e estado observável.
- `src/main_x11.cpp`: adaptador PC temporário de janela, input e apresentação.
  O fundo do cenário é reconstruído quando o terreno muda.
- `tests/world_tests.cpp`: verificação de terreno, controles, disparo,
  avanço de turno, determinismo na mesma build e partidas completas com IA.

A opção `-DARTILLERY_BUILD_PC=OFF` permite compilar o núcleo sem X11. O código
de simulação não chama APIs de janela ou áudio. Ainda faltam a arquitetura de
recursos, áudio, persistência de partidas/replays, treinamento, missões,
arsenal adicional e os adaptadores Vita. A fidelidade de experiência será
avaliada por situações representativas e ajustes, incluindo conflitos densos.
