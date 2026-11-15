#!/usr/bin/env python3
"""conta_regs.py LISTAGEM.cod [funcao...]: por funcao do .cod do cl (/FAcs), o __savegprlr_N chamado, os registradores
salvos (32-N) e o quadro de pilha (stwu r1)."""
import re, sys
txt = open(sys.argv[1], encoding="latin-1").read()
alvos = set(sys.argv[2:])
for m in re.finditer(r"^(\w+)\s+PROC NEAR.*?\n(.*?)\n\1\s+ENDP", txt, re.S | re.M):
    nome, corpo = m.groups()
    if alvos and nome not in alvos:
        continue
    s = re.search(r"bl\s+__savegprlr_(\d+)", corpo)
    q = re.search(r"stwu\s+r1,-([0-9a-f]+)h\(r1\)", corpo)
    ins = len(re.findall(r"^\s+[0-9a-f]{5}\t[0-9a-f]{8}\t", corpo, re.M))
    print("%-28s savegprlr_%-4s regs=%-3s quadro=%-6s instrucoes=%d" % (nome, s.group(1) if s else "-", 32 - int(s.group(1)) if s else 0, str(int(q.group(1), 16)) if q else "-", ins))
