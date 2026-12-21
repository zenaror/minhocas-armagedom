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
| W | Alternar entre quatro armas |
| Espaço | Segurar para carregar, soltar para disparar |
| R | Começar uma partida em novo terreno (fora de gravação/replay) |
| Esc | Fechar |

## Organização

- `src/world.hpp` e `src/world.cpp`: núcleo portátil, passo fixo de 60 Hz,
  geração por seed, terreno destrutível, física, turnos, projéteis, dano,
  seleção de unidades, IA e estado observável.
- `src/audio.hpp` e `src/audio.cpp`: eventos de simulação, banco procedural de efeitos pré-calculado, vozes e mistura PCM estéreo.
- `src/main_x11.cpp`: adaptador PC temporário de janela, input e apresentação.
  O fundo do cenário é reconstruído quando o terreno muda.
- `tests/world_tests.cpp`: verificação de terreno, controles, disparo,
  avanço de turno, determinismo na mesma build e partidas completas com IA.

A opção `-DARTILLERY_BUILD_PC=OFF` permite compilar o núcleo sem X11. O código
de simulação não chama APIs de janela ou áudio. Ainda faltam a arquitetura de
recursos, treinamento, missões, arsenal adicional e os adaptadores Vita. A saída de áudio do PC é opcional via SDL3. A fidelidade de experiência será
avaliada por situações representativas e ajustes, incluindo conflitos densos.


## Replays e retomada de partidas

O núcleo grava ações semânticas por tick em um formato próprio (`.artr`) com
configuração inicial, sequências compactadas, checkpoints periódicos e hash
final. A leitura valida os limites, a versão das regras, a integridade dos
dados e o estado reconstruído. A gravação de uma partida em andamento também
serve como save: a retomada reexecuta a sequência a partir da seed e continua
a simulação do mesmo ponto. O formato não exige um arquivo de memória do host.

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
de ticks; não há recuperação de gravação não finalizada após queda do
processo ou perda de energia. A comparação de hash foi qualificada na mesma
build PC. A portabilidade numérica entre x86 e ARM e a compatibilidade entre
versões distintas de regras ainda requerem validação. Formato e regras têm
versões independentes, para que alterações incompatíveis sejam identificadas.


## Arsenal e áudio

A versão 2 das regras inclui quatro armas: Shell (impacto direto), Mortar
(cratera maior e velocidade menor), Timed charge (ricochete no terreno e
fusível de 2,5 s) e Burst capsule (abre na descida e solta cinco fragmentos
independentes). Os replays de regras 1 continuam usando as duas armas e a
simulação original, com duas gravações antigas verificadas automaticamente.

Os eventos da simulação acionam efeitos sonoros procedurais próprios. O mixer
calcula o banco mono durante a inicialização, depois combina até 16 vozes em
blocos estéreo de 48 kHz com saída limitada suavemente. No PC, se o CMake
encontrar SDL3, a aplicação toca os blocos por uma fila limitada; use
`--mute` para desativar. Um build sem SDL3 mantém simulação, replay e mixer.
Para conferir a saída PCM de um replay fora da janela:

```sh
./build/engine-pc/artillery_replay audio partida.artr partida.wav
```

O arquivo WAV é estéreo PCM16 a 48 kHz com a cauda de áudio incluída.
