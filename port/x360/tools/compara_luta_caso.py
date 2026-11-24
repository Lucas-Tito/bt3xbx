#!/usr/bin/env python3
"""compara_luta_caso.py CASO: a luta da x86 crua contra a da PPC tolerante (BT3_HASH coluna 3 e imagens PPM).

Lê $LUTA_SAIDA/CASO (padrão ~/luta/out/CASO), onde o luta_caso.sh deixou hx.txt (x86) e hp.txt (PPC). Sai com 1 se a
coluna 3 diferir em algum vblank, se faltar um dos dois arquivos ou se nenhum vblank tiver valor de luta. Difere do
compara.py (F1), que compara dois hash.txt de duas builds por quadro de luta. As imagens .ppm só são listadas.
"""
import os
import sys

if len(sys.argv) != 2:
    sys.exit(__doc__)
d = os.path.join(os.environ.get('LUTA_SAIDA') or os.path.expanduser('~/luta/out'), sys.argv[1])


def ler(f):
    if not os.path.isfile(f):
        sys.exit(f'{sys.argv[1]}: falta {f}')
    r = {}
    for l in open(f):
        p = l.split()
        if len(p) == 3:
            r[int(p[0])] = p[2]
    return r


x, p = ler(d + '/hx.txt'), ler(d + '/hp.txt')
if not x or not p:
    sys.exit(f'{sys.argv[1]}: hash vazio (x86 {len(x)} linhas, PPC {len(p)})')
n = min(max(x), max(p))
luta = [k for k in range(1, n + 1) if x.get(k, '0' * 16) != '0' * 16 and set(x[k]) != {'0'}]
dif = [k for k in range(1, n + 1) if x.get(k) != p.get(k)]
print(f'{sys.argv[1]}: vblanks comparados {n}; com valor de luta {len(luta)}; coluna 3 diferente em {len(dif)}'
      + (f' (primeiro {dif[0]})' if dif else ''))
for f in sorted(os.listdir(d)):
    if f.endswith('.ppm'):
        print('  imagem', f, os.path.getsize(d + '/' + f), 'bytes (um lado só)')
sys.exit(1 if dif or not luta else 0)
