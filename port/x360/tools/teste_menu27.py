#!/usr/bin/env python3
"""A tabela do menu de 27 seções (Duelo e Torneio) com a contagem declarada maior (conversor global, item B3, R2).

Uso: teste_menu27.py [--pasta PASTA]

Conv_SecoesMenu27 aceita a forma, não uma contagem: a declaração de 29 a 31 seções com o fim em 28 e as palavras 29 a
31 zero (a de 30 foi a primeira vista, de uma ISO modificada). Tem de recusar a declaração de 28 e a de 32 em diante com
essa estrutura, o fim fora de 28, a palavra extra não vazia e o início fora de 0x80, e aceitar a de 27 pela receita
estrita. Mutante: o limite de volta a "== 30" é acusado.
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
    conv_u32 ent[40];
    FILE *f;
    ConvCtx c;
    int ok;
    if (argc != 2) return 2;
    f = fopen(argv[1], "rb");
    if (!f || fread(buf, 1, sizeof(buf), f) != sizeof(buf)) return 2;
    fclose(f);
    memset(ent, 0, sizeof(ent));
    Conv_Iniciar(&c, "teste", buf, sizeof(buf), feito);
    ok = Conv_SecoesMenu27(&c, 0, sizeof(buf), ent, "menu");
    printf("%d %d\n", ok, c.erro);
    return 0;
}
'''


def tabela(declaradas, inicio=0x80, fim=0x400, extra=0):
    """tabela de 32 palavras (little-endian, como no disco) num arquivo de 0x400 bytes"""
    t = [declaradas, inicio] + [0x100 + 8 * i for i in range(26)] + [fim, 0, 0, 0]
    if extra:
        t[30] = extra
    return struct.pack('<32I', *t[:32]) + bytes(0x400 - 128)


def compilar(pasta, fonte):
    h = pasta/'harness.c'
    h.write_text(HARNESS)
    exe = pasta/'menu27'
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c')) if f.name not in ('conv_tool.c', 'conv_jogo.c')
              and f.name != 'menus.c']
    subprocess.run(['gcc', '-std=gnu89', '-O1', '-w', '-I'+str(RAIZ/'port/x360/conv'), str(h), str(fonte)] + fontes +
                   ['-o', str(exe)], check=True)
    return exe


def veredito(exe, pasta, dados):
    arq = pasta/'tabela.bin'
    arq.write_bytes(dados)
    r = subprocess.run([str(exe), str(arq)], capture_output=True, text=True, timeout=30)
    return r.stdout.split()


def provas(exe, pasta):
    falhas = []
    casos = [('29 declaradas', tabela(29), '1'), ('30 declaradas', tabela(30), '1'), ('31 declaradas', tabela(31), '1'),
             ('28 declaradas', tabela(28), '0'), ('32 declaradas', tabela(32), '0'),
             ('fim fora de 28', tabela(30, fim=0x3FC), '0'), ('palavra extra não vazia', tabela(30, extra=4), '0'),
             ('início fora de 0x80', tabela(30, inicio=0x84), '0')]
    for nome, dados, quer in casos:
        v = veredito(exe, pasta, dados)
        if v[:1] != [quer]:
            falhas.append(f'{nome}: veredito {v}, esperado aceito={quer}')
    return falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--pasta', type=Path)
    p.add_argument('--fonte', type=Path, default=RAIZ/'port/x360/conv/menus.c')
    a = p.parse_args()
    pasta = a.pasta or Path(tempfile.mkdtemp(prefix='menu27-'))
    pasta.mkdir(parents=True, exist_ok=True)
    try:
        falhas = provas(compilar(pasta, a.fonte), pasta)
        for f in falhas:
            print('FALHA:', f)
        if falhas:
            return 1
        print('menu de 27: a forma com 29, 30 ou 31 declaradas aceita; 28, 32, fim, palavra extra e início recusados')
        fonte = a.fonte.read_text()
        antes = 'if (declaradas < 29 || declaradas > 31 || c->erro)'
        if fonte.count(antes) != 1:
            print('FALHA: mutante sem alteração')
            return 1
        m = pasta/'mutante'
        m.mkdir(exist_ok=True)
        (m/'menus.c').write_text(fonte.replace(antes, 'if (declaradas != 30 || c->erro)'))
        if not provas(compilar(m, m/'menus.c'), m):
            print('FALHA: o mutante "== 30" passou')
            return 1
        print('ACUSOU o mutante: a contagem de volta a == 30')
        print('teste_menu27: tudo certo; 1 mutante acusado')
        return 0
    finally:
        if a.pasta is None:
            shutil.rmtree(pasta, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
