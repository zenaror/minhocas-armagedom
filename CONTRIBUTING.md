# Desenvolvimento para PS Vita

Use VitaSDK com `VITASDK` configurado, CMake 3.24 ou superior, Ninja, Python 3.11 ou superior e Ghidra 12.1.3 com Java 21.

## Gerar o VPK

Na raiz do checkout, inicialize o submódulo e prepare os dados da sua instalação GOG 3.8.1.

```sh
git submodule update --init
python3 -m venv .venv
.venv/bin/python -m pip install -r kit/requirements-dev.txt
.venv/bin/python kit/tools/setup.py --game-dir "$PWD" \
  --install "/caminho/para/Worms Armageddon" --link-only
GHIDRA_HOME=/caminho/para/ghidra_12.1.3_PUBLIC tools/export_listings.sh
.venv/bin/python vita/translate.py
cmake -S vita -B build/vita -G Ninja -DPOP_TRANSLATE=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DPython3_EXECUTABLE="$PWD/.venv/bin/python"
cmake --build build/vita --target wa-vita-startup.vpk
```

O modo `--link-only` aponta `original/` para a instalação local. A exportação gera as listagens em `analysis/`. A tradução fica em `build/recomp/gen/`. Repita a tradução quando houver mudanças nas entradas do tradutor.

Para verificar apenas a integração com o VitaSDK, use `-DPOP_TRANSLATE=STUB` em outro diretório de build. Para validar gameplay, use a edição GOG e o hardware real. Consulte o [guia do Vita](vita/README.md) para a coleta de logs.

## Mudanças e publicação

- Coloque código do Vita em `vita/`, compatibilidade específica do jogo em `native/` e configuração da tradução em `game.toml` e `globals.toml`.
- Preserve o commit fixado de `kit/`. Rode `python3 tools/check_kit.py` para verificar a dependência.
- Rode `python3 tools/check_publication.py` antes do push. Binários, arte comercial, arquivos da instalação, listagens, tradução gerada, capturas e VPKs ficam locais.
- Em correções de gameplay, informe a build, o cenário reproduzido e o resultado observado no Vita. Em otimizações, informe a carga comparada e os tempos de quadro.
