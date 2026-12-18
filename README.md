# Worms Armageddon para PS Vita

Port nativo de Worms Armageddon para PS Vita em desenvolvimento. O port traduz o executável x86 da edição GOG 3.8.1 e usa o VitaSDK para gerar o VPK. O foco atual é jogar offline com controles do Vita.

## Instalação

1. Gere o VPK conforme o [guia de build](CONTRIBUTING.md) e instale-o em um Vita preparado para homebrew. O VPK inclui a arte da LiveArea.
2. Copie os arquivos da sua instalação GOG 3.8.1 para `ux0:data/WormsArmageddon/game/`. Mantenha `WA.exe` e os diretórios originais nesse caminho.
3. Abra a bolha do jogo. O perfil gravável fica em `ux0:data/WormsArmageddon/profile/`.

Veja [o guia do Vita](vita/README.md) para controles e diagnóstico e [o guia de arte da LiveArea](vita/livearea/README.md) para personalizar a bolha. O VPK distribui o port. Cada jogador fornece os arquivos do jogo da sua própria instalação.

O trabalho parte do [wa-web](https://github.com/dogukanduran/wa-web) e usa o [recomp-kit](https://github.com/veritr1x/recomp-kit) como dependência de tradução e de compatibilidade Win32. Veja [LICENSE](LICENSE) e [NOTICE](NOTICE).

## Licença do port

Os arquivos próprios do port em `vita/` são distribuídos sob a
[MPL 2.0](vita/LICENSE). O [aviso de licença do port](vita/NOTICE) descreve
as exceções, incluindo os shaders e a arte da LiveArea.

## Uso de IA

O desenvolvimento deste port para PS Vita contou com ferramentas de IA para
auxiliar na implementação, na investigação de problemas e na documentação.
A validação do port incluiu testes no PS Vita.
