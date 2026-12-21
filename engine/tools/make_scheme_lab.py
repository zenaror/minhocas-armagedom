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
base = len(b) - 45 * 4          # tabela: 45 armas x 4 bytes (munição, ?, atraso, ?)
for i in range(45):
    if b[base + 4 * i] == 0:
        b[base + 4 * i] = 3
    b[base + 4 * i + 2] = 0
for f in glob.glob(dst + "/User/Schemes/*.wsc"):
    open(f, "wb").write(b)
