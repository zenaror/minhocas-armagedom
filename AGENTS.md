# AGENTS.md

O repositório entrega o port de Worms Armageddon para PS Vita. Use [CONTRIBUTING.md](CONTRIBUTING.md) para gerar a tradução e o VPK e [vita/README.md](vita/README.md) para validar o hardware. O contexto, o handoff e os recibos de trabalho compartilhados ficam no escopo `worms-armageddon-vita` da OMM.

- Use a instalação GOG 3.8.1 fornecida pelo usuário. Mantenha arquivos do jogo, listagens, código traduzido, VPKs e capturas fora do Git.
- Preserve o commit fixado de `kit/`. A integração do Vita vive em `vita/CMakeLists.txt`. Compatibilidade Win32 própria do jogo vive em `native/`.
- Para investigar a tradução, use `tools/wa_function.py` ou consulte os trechos relevantes das listagens Ghidra e do código gerado. Mantenha as bases e os logs em diretórios ignorados.
- Use hardware real para comprovar cadência e estabilidade de gameplay. Registre build, cenário e medidas em condições equivalentes.
