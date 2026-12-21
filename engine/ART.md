# Arte do motor

O estilo é pixel art próprio, gerado em `src/sprites.cpp` a partir de papéis de
cor (contorno, equipe, sombra, brilho, metal): minhocas de 24×24 com olho (esclera e pupila voltada para o lado em que olham, pupila deslocada no segundo quadro) e cor por
equipe, oito projéteis (um por direção) e quatro quadros de explosão. Nada vem
de mídia comercial. O estilo é considerado final para a versão PC; trocar a arte
não exige mudar código: `artillery_replay atlas out.bmp` exporta o atlas
192×48 (8×2 células de 24×24), e o manifesto `image.sprites` carrega outro
(`--resources`), com a cor magenta como transparência. Repintar é trabalho de
conteúdo, não de motor.
