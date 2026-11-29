#!/usr/bin/env python3
"""compara_luta_caso.py CASO: a luta da x86 crua contra a da PPC tolerante (hp, posições, relógio e rnd do BT3_HASH).

Lê $LUTA_SAIDA/CASO (padrão ~/luta/out/CASO), onde o luta_caso.sh deixou hx.txt (x86) e hp.txt (PPC).

Cada linha do hash tem 3 campos fora da luta (vblank e 2 checksums) e 17 dentro dela:
    N CHK1 CHK2 hp A B pos P1 P2 P3 P4 P5 P6 clock T rnd R
Os checksums (campos 2 e 3) dependem da ordem dos bytes e nunca batem entre x86 e PPC: não valem aqui. Compara-se
p[3:15] (hp, pos, clock) e o rnd, que a PPC imprime com as metades de 32 bits trocadas (normalizado). Só as linhas de
luta entram; as de fora da luta (3 campos) são ignoradas.

Sai com 1 se: faltar um dos arquivos, um lado não tiver nenhuma linha de luta, os dois não tiverem vblank de luta em
comum, qualquer valor diferir num vblank comum, ou o rc.txt trouxer rc diferente de 0 (exceto o 124 da PPC, o limite de
tempo: dito como corte, não escondido). Diz quantos vblanks de luta são comuns e quantos um lado tem a mais (a PPC pode
parar antes pelo teto LUTA_TP_PPC). As imagens .ppm só são listadas; a comparação delas é do chamador.
Difere do compara.py (F1), que compara dois hash.txt de duas builds por quadro de luta.
"""
import os
import sys

if len(sys.argv) != 2:
    sys.exit(__doc__)
caso = sys.argv[1]
d = os.path.join(os.environ.get('LUTA_SAIDA') or os.path.expanduser('~/luta/out'), caso)
TAMANHO_LUTA = 17


def ler(f, ppc):
    """Devolve {vblank: 'hp... clock T rnd R'} só das linhas de luta e completas (com fim de linha)."""
    if not os.path.isfile(f):
        sys.exit(f'{caso}: falta {f}')
    r = {}
    with open(f) as fh:
        for l in fh:
            if not l.endswith('\n'):
                continue  # última linha cortada pelo timeout
            p = l.split()
            if len(p) != TAMANHO_LUTA or p[3] != 'hp' or p[15] != 'rnd':
                continue
            rnd = p[16]
            if ppc and len(rnd) == 16:
                rnd = rnd[8:] + rnd[:8]
            r[int(p[0])] = ' '.join(p[3:15]) + ' rnd ' + rnd
    return r


x, p = ler(d + '/hx.txt', False), ler(d + '/hp.txt', True)
rcs = {}
if os.path.isfile(d + '/rc.txt'):
    for l in open(d + '/rc.txt'):
        t = l.split()
        if len(t) == 3 and t[1] == 'rc':
            rcs[t[0]] = int(t[2])
falhas = []
if not x:
    falhas.append('x86 sem nenhuma linha de luta')
if not p:
    falhas.append('PPC sem nenhuma linha de luta')
comuns = sorted(set(x) & set(p))
if x and p and not comuns:
    falhas.append('nenhum vblank de luta em comum')
dif = [k for k in comuns if x[k] != p[k]]
if dif:
    falhas.append(f'{len(dif)} vblanks de luta com valor diferente')
so_x = len(set(x) - set(p))
so_p = len(set(p) - set(x))
print(f'{caso}: linhas de luta x86 {len(x)}, PPC {len(p)}; vblanks de luta comuns {len(comuns)}; '
      f'só na x86 {so_x}, só na PPC {so_p}; valores diferentes {len(dif)}'
      + (f' (primeiro {dif[0]})' if dif else ''))
if comuns:
    print(f'  faixa comum {comuns[0]}..{comuns[-1]}; última luta x86 {max(x)}, PPC {max(p)}')
if dif:
    k = dif[0]
    print(f'  x86 {x[k]}\n  PPC {p[k]}')
if so_x:
    print(f'  AVISO: a x86 tem {so_x} vblanks de luta a mais (a PPC parou antes: o que passou do corte não foi provado)')
if so_p:
    print(f'  AVISO: a PPC tem {so_p} vblanks de luta a mais que a x86')
if rcs:
    print('  rc: ' + ' '.join(f'{a} {b}' for a, b in rcs.items()))
    if rcs.get('ppc') == 124:
        print('  AVISO: a PPC estourou o limite de tempo (rc 124): comparação até o corte')
    for a, b in rcs.items():
        if b not in (0,) and not (a == 'ppc' and b == 124):
            falhas.append(f'{a} rc {b}')
for f in sorted(os.listdir(d)):
    if f.endswith('.ppm'):
        print('  imagem', f, os.path.getsize(d + '/' + f), 'bytes (um lado só)')
for f in falhas:
    print('  FALHA:', f)
sys.exit(1 if falhas else 0)
