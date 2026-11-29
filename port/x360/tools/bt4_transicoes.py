#!/usr/bin/env python3
"""Pendência 41: as transições de troca de cenário de uma árvore extraída, só números (nenhum byte do jogo sai).

Uso: bt4_transicoes.py DADOS [--bt3]
  DADOS: a raiz extraída (pzs4us1/ do B14, ou pzs3us1/ do BT3 com --bt3).

Mostra, para cada arquivo de transição, os grupos do modelo (a bandeira 0x800 liga a luz e a segunda passada do
planeta no EftBurst_DrawModel) e, das sete texturas das partículas (entrada 3), o alfa da CLUT: CLUT toda zerada é
partícula invisível. Mostra também, para cada cenário, o byte +0xC (o tipo: o B14 carrega 0x1BB + tipo, SLUS_219.78
0x240940) e o +0xD (o destino, BtlStage_GetChangeTarget) do registro env da entrada 2.
O arquivo id N fica no índice N - 1 da partição 1 (446 e 447 são 0x1BF e 0x1C0 no BT3; 442..447 os seis do B14).
"""
import hashlib
import struct
import sys
from pathlib import Path


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def md5(b):
    return hashlib.md5(b).hexdigest()[:8]


def clut_alfa(b, base, e):
    """O alfa da CLUT de um registro TexFile (deslocamentos em palavras; pacote com 96 bytes antes e 32 depois)."""
    clut, n = u32(b, e + 4), u32(b, e + 12)
    if not clut:
        return None
    a = b[base + clut * 4 + 96: base + clut * 4 + n - 32][3::4]
    return min(a), max(a), a.count(0), len(a)


def transicao(caminho):
    b = caminho.read_bytes()
    n = u32(b, 0)
    ent = [u32(b, 4 + 4 * i) for i in range(n + 1)]
    m, t = ent[1], ent[2]
    if n != 3 or b[m:m + 4] != b'cmdl':
        print(f'{caminho.name}: não é transição ({n} entradas)')
        return
    grupos = [(u32(b, m + u32(b, m + 8) + 24 * i), struct.unpack_from('<h', b, m + u32(b, m + 8) + 24 * i + 20)[0])
              for i in range(u32(b, m + 4))]
    texturas = []
    for i in range(u32(b, t)):
        r = clut_alfa(b, t, t + u32(b, t + 4) * 4 + 64 * i)
        texturas.append('sem CLUT' if r is None else f'{r[0]}..{r[1]}' + (' (zerada)' if r[2] == r[3] else ''))
    print(f'{caminho.name}: modelo {md5(b[m:t])}, grupos ' + ', '.join(f'{f:#x}/{k} triângulos' for f, k in grupos) +
          f'; partículas {md5(b[t:ent[3]])}, alfa das CLUT: ' + '; '.join(f'[{i}] {x}' for i, x in enumerate(texturas)))


def cenarios(pasta, primeiro, quantos):
    for st in range(quantos):
        f = pasta / f'{primeiro + st:05d}.bin'
        if not f.exists():
            continue
        b = f.read_bytes()
        if len(b) < 0x100 or u32(b, 0) > 40:
            continue
        a = u32(b, 8)
        if u32(b, a + 16) == 0:
            continue
        r = a + u32(b, a + 20)
        tipo, destino = struct.unpack_from('<bb', b, r + 0xC)
        if destino >= 0:
            print(f'cenário {st:3d} ({f.name}): tipo {tipo} (B14: id {0x1BB + tipo:#x}, índice {0x1BA + tipo}), destino {destino}')


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    raiz = Path(sys.argv[1])
    if '--bt3' in sys.argv:
        for i in (446, 447):
            transicao(raiz / 'pzs3us1' / f'{i:05d}.bin')
        return 0
    for i in range(442, 448):
        transicao(raiz / 'pzs4us1' / f'{i:05d}.bin')
    cenarios(raiz / 'pzs4us1', 1522, 99)  # BTL_STAGE_MODEL do B14: id 1523 + estágio
    return 0


if __name__ == '__main__':
    sys.exit(main())
