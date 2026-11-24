#!/usr/bin/env python3
"""O arquivo de menu que declara várias seções e traz só a primeira (conversor global, item B3, R3).

Uso: teste_menu_pacote.py [--pasta PASTA]

Conv_MenuPacote aceita a forma, não um arquivo nem uma contagem: a tabela de 32 palavras com a declaração de 3 a 31
seções, o início em 128, o fim da primeira em ent[2] e todas as palavras seguintes zero (a de 28 no 00463 foi a primeira
vista, numa ISO modificada). Tem de ser a mesma com qualquer nome de arquivo, recusar a declaração de 2 e a de 32,
o início fora de 128, uma palavra seguinte não nula e a cauda depois do fim não nula, e deixar a tabela normal de 1 a 3
seções como estava. Mutante: a condição de volta a "só o 00463 com 28 declaradas" é acusada.
"""
import argparse
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

RAIZ = Path(__file__).resolve().parents[3]

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "conv.h"
#include "conv_menus.h"
int main(int argc, char **argv) {
    static conv_u8 buf[0x400], feito[0x400];
    FILE *f;
    ConvCtx c;
    conv_u32 n;
    if (argc != 3) return 2;
    f = fopen(argv[1], "rb");
    if (!f || fread(buf, 1, sizeof(buf), f) != sizeof(buf)) return 2;
    fclose(f);
    n = Conv_MenuPacoteN(argv[2], buf, sizeof(buf), 0);
    Conv_Iniciar(&c, argv[2], buf, sizeof(buf), feito);
    Conv_MenuPacote(&c, 0, sizeof(buf));
    printf("%lu %d\n", (unsigned long)n, c.erro);
    return 0;
}
'''


def contem(tam):
    """um contêiner BPE mínimo (rawSize, packSize) de tam bytes"""
    return struct.pack('<II', 4, tam - 8) + bytes(tam - 8)


def forma(declaradas, inicio=128, fim=0x100, extra=0, cauda=0):
    t = [declaradas, inicio, fim] + [0] * 29
    if extra:
        t[20] = extra
    dados = bytearray(struct.pack('<32I', *t)) + bytes(0x400 - 128)
    dados[128:fim] = contem(fim - 128)
    if cauda:
        dados[fim + 4] = 1
    return bytes(dados)


def normal(secoes):
    """tabela normal: declaradas, inícios e o fim (compacta não: n+1 palavras), seções de 0x40 bytes"""
    ini = 128
    t = [secoes] + [ini + 0x40 * i for i in range(secoes + 1)]
    t += [0] * (32 - len(t))
    dados = bytearray(struct.pack('<32I', *t)) + bytes(0x400 - 128)
    for i in range(secoes):
        dados[ini + 0x40 * i:ini + 0x40 * (i + 1)] = contem(0x40)
    return bytes(dados)


def compilar(pasta, fonte):
    h = pasta/'harness.c'
    h.write_text(HARNESS)
    exe = pasta/'pacote'
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c')) if f.name not in ('conv_tool.c', 'conv_jogo.c')
              and f.name != 'menus.c']
    subprocess.run(['gcc', '-std=gnu89', '-O1', '-w', '-I'+str(RAIZ/'port/x360/conv'), str(h), str(fonte)] + fontes +
                   ['-o', str(exe)], check=True)
    return exe


def veredito(exe, pasta, dados, nome):
    arq = pasta/'pacote.bin'
    arq.write_bytes(dados)
    r = subprocess.run([str(exe), str(arq), nome], capture_output=True, text=True, timeout=30)
    return r.stdout.split()


def provas(exe, pasta):
    """a forma: (contagem efetiva, erro); a efetiva é 1 e sem erro quando aceita"""
    falhas = []
    casos = [('28 declaradas no 00463', forma(28), 'pzs3us1/00463.bin', ('1', '0')),
             ('28 declaradas em outro arquivo', forma(28), 'pzs3us1/00449.bin', ('1', '0')),
             ('3 declaradas', forma(3), 'pzs3us1/00473.bin', ('1', '0')),
             ('31 declaradas', forma(31), 'pzs3us1/00473.bin', ('1', '0')),
             ('2 declaradas', forma(2), 'pzs3us1/00463.bin', None),
             ('32 declaradas', forma(32), 'pzs3us1/00463.bin', None),
             ('início fora de 128', forma(28, inicio=132), 'pzs3us1/00463.bin', None),
             ('palavra seguinte não nula', forma(28, extra=4), 'pzs3us1/00463.bin', None),
             ('cauda não nula', forma(28, cauda=1), 'pzs3us1/00463.bin', None),
             ('tabela normal de 3', normal(3), 'pzs3us1/00449.bin', ('3', '0')),
             ('tabela normal de 1', normal(1), 'pzs3us1/00449.bin', ('1', '0'))]
    for nome, dados, arq, quer in casos:
        v = veredito(exe, pasta, dados, arq)
        if quer is None:
            if len(v) != 2 or v[1] == '0':
                falhas.append(f'{nome}: aceito ({v}), tinha de ser recusado')
        elif tuple(v) != quer:
            falhas.append(f'{nome}: veredito {v}, esperado {list(quer)}')
    return falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--pasta', type=Path)
    p.add_argument('--fonte', type=Path, default=RAIZ/'port/x360/conv/menus.c')
    a = p.parse_args()
    pasta = a.pasta or Path(tempfile.mkdtemp(prefix='pacote-'))
    pasta.mkdir(parents=True, exist_ok=True)
    try:
        falhas = provas(compilar(pasta, a.fonte), pasta)
        for f in falhas:
            print('FALHA:', f)
        if falhas:
            return 1
        print('menu pacote: a forma aceita com qualquer nome e de 3 a 31; 2, 32, início, palavra e cauda recusados; '
              'tabela normal igual')
        fonte = a.fonte.read_text()
        antes = 'if (n < 3 || n > 31 || tam < 128 ||'
        if fonte.count(antes) != 1:
            print('FALHA: mutante sem alteração')
            return 1
        m = pasta/'mutante'
        m.mkdir(exist_ok=True)
        (m/'menus.c').write_text(fonte.replace(antes, 'if (strcmp(nome, "pzs3us1/00463.bin") || n != 28 || tam < 128 ||'))
        if not provas(compilar(m, m/'menus.c'), m):
            print('FALHA: o mutante "só o 00463 com 28" passou')
            return 1
        print('ACUSOU o mutante: a condição de volta a só o 00463 com 28')
        print('teste_menu_pacote: tudo certo; 1 mutante acusado')
        return 0
    finally:
        if a.pasta is None:
            shutil.rmtree(pasta, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
