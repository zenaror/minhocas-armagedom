#!/usr/bin/env python3
"""Copia a instalação do GOG para um diretório de laboratório e regrava os
esquemas (.wsc) de modo que todas as armas tenham munição e atraso zero.
Uso: make_scheme_lab.py ORIGINAL DESTINO
O original nunca é alterado. Symlinks no destino quebram o host headless; a
cópia precisa ser real (cerca de 650 MB)."""
import glob, shutil, sys
src, dst = sys.argv[1], sys.argv[2]
shutil.copytree(src, dst, symlinks=False)
base_file = glob.glob(dst + "/User/Schemes/*Pro.wsc")[0]
b = bytearray(open(base_file, "rb").read())
base = len(b) - 45 * 4          # tabela: 45 armas x 4 bytes (munição primeiro; o significado dos outros três não foi confirmado)
for i in range(45):
    if i == 0:
        b[base] = 10
    elif b[base + 4 * i] == 0:
        b[base + 4 * i] = 3
    # Zerar os três bytes restantes tirou o tracejado do míssil guiado e do ataque
    # aéreo no painel; zerar só o terceiro não bastou.
    b[base + 4 * i + 1] = b[base + 4 * i + 2] = b[base + 4 * i + 3] = 0
for f in glob.glob(dst + "/User/Schemes/*.wsc"):
    open(f, "wb").write(b)
