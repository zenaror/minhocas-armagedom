# Roteiro de equivalência com o jogo de referência (PC)

Pedido do Operador (22/12): o motor deve usar os recursos do jogo (carregamento local opcional, sem
distribuir mídia comercial) e ter comportamento equivalente, não só um protótipo com arte própria.
Estado real em 22/12, por área, contra o jogo de referência:

| Área | Hoje no motor | Falta |
| --- | --- | --- |
| Recursos de som | Carrega WAV PCM por evento (`sound.*`) e música WAV; o GOG tem 126 efeitos WAV (`DATA/Wav/Effects`) e 20+ músicas (`DATA/Streams`) | manifesto completo mapeando efeitos por arma/evento; formatos 11–22 kHz já aceitos |
| Sprites e fundos | Arte própria embutida; atlas BMP opcional; fundo BMP | decodificar `Gfx.dir` (`DIR`/`SPR`) e `.IMG` do jogo (formatos próprios) para minhocas, armas, água, fundos e texturas |
| Mapas aleatórios | 3 arenas procedurais por semente | gerador equivalente (cavernas, ilhas, objetos, temas de `DATA/Level`), texturas do tema, água |
| Mapas customizados | não | carregar mapa de imagem (bitmap do jogador e `DATA/Image/*.IMG`), tamanho variável |
| Menus | início, partida personalizada, desafios, replays | fluxo do jogo: partida rápida, um jogador, multijogador local, treinamento, missões, editor de equipes e esquemas, menu de opções |
| Treinamento | modo `practice` (turno ilimitado) | modos de treino do jogo |
| Missões | modo `challenge` com limite de turnos e desafios próprios | ler as missões do jogo (`DATA/Mission/*.wam` e `.img`), objetivos e cenários |
| Partida rápida | partida padrão pelo menu | configuração equivalente (equipes, esquema, mapa sorteado) |
| Opções | nenhuma | volume, controles, esquemas de armas, resolução |
| Armas | 53 armas próprias + 5 novas; 11 calibradas no GOG | calibrar as demais; comportamentos finos (minas por proximidade, corda real, etc.) |

Ordem de execução: (1) recursos de som e decodificação de sprites/fundos; (2) mapas aleatórios,
temas e mapas customizados; (3) menus, partida rápida, treinamento, opções; (4) missões do jogo;
(5) restante da calibração das armas. Cada passo com teste, commit local e registro na OMM.
