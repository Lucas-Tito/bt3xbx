#!/usr/bin/env python3
"""O sentinela externo atrasado do Disc Fusion, por estrutura (conversor global, item B3, R4).

Uso: teste_disc_fusion_sentinela.py [--pasta PASTA]

Conv_MenuDiscFusion trata a palavra 13 como sentinela externo (e deixa a última seção ir até o fim real) quando a
tabela passa dela: o primeiro início cai em 56 ou depois, alinhado a 4. Não é o valor 0x40 (o da USA e o da primeira ISO
modificada). A prova é a etapa da tabela: com o sentinela antes do fim real e bytes não nulos depois dele, o erro
"cauda depois da tabela" só pode aparecer quando a palavra 13 NÃO é tratada como sentinela (primeiro início desalinhado
ou antes de 56). Mutante: a condição de volta a "== 0x40" é acusada (o início 0x44 e o 0x38 voltam a dar o erro da cauda).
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
    static conv_u8 buf[0x200], feito[0x200];
    FILE *f;
    ConvCtx c;
    if (argc != 2) return 2;
    f = fopen(argv[1], "rb");
    if (!f || fread(buf, 1, sizeof(buf), f) != sizeof(buf)) return 2;
    fclose(f);
    Conv_Iniciar(&c, "teste", buf, sizeof(buf), feito);
    Conv_MenuDiscFusion(&c, 0, sizeof(buf));
    printf("%d %d\n", c.erro, strstr(c.msg, "cauda depois da tabela") != NULL);
    return 0;
}
'''


def tabela(inicio):
    """12 entradas todas em `inicio` (vazias), o sentinela 8 bytes adiante e bytes não nulos depois dele"""
    t = [12] + [inicio] * 12 + [inicio + 8]
    dados = bytearray(struct.pack('<14I', *t)) + bytes(0x200 - 56)
    for i in range(inicio + 16, 0x200):
        dados[i] = 0x5A
    return bytes(dados)


def compilar(pasta, fonte):
    h = pasta/'harness.c'
    h.write_text(HARNESS)
    exe = pasta/'df'
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c')) if f.name not in ('conv_tool.c', 'conv_jogo.c')
              and f.name != fonte.name]
    subprocess.run(['gcc', '-std=gnu89', '-O1', '-w', '-I'+str(RAIZ/'port/x360/conv'), str(h), str(fonte)] + fontes +
                   ['-o', str(exe)], check=True)
    return exe


def provas(exe, pasta):
    falhas = []
    # (início, o erro da cauda da tabela tem de aparecer?)
    casos = [(0x40, False), (0x44, False), (0x38, False), (0x42, True)]
    for ini, cauda in casos:
        arq = pasta/'tabela.bin'
        arq.write_bytes(tabela(ini))
        r = subprocess.run([str(exe), str(arq)], capture_output=True, text=True, timeout=30).stdout.split()
        if len(r) != 2 or (r[1] == '1') != cauda:
            falhas.append(f'primeiro início 0x{ini:X}: {r}, erro de cauda esperado={cauda}')
    return falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--pasta', type=Path)
    p.add_argument('--fonte', type=Path, default=RAIZ/'port/x360/conv/menus_ub.c')
    a = p.parse_args()
    pasta = a.pasta or Path(tempfile.mkdtemp(prefix='dfsent-'))
    pasta.mkdir(parents=True, exist_ok=True)
    try:
        falhas = provas(compilar(pasta, a.fonte), pasta)
        for f in falhas:
            print('FALHA:', f)
        if falhas:
            return 1
        print('Disc Fusion: sentinela atrasado aceito com o primeiro início 0x38, 0x40 e 0x44; desalinhado não')
        fonte = a.fonte.read_text()
        antes = 'Conv_Ler32(c, base + 4) >= 56 && !(Conv_Ler32(c, base + 4) & 3)'
        if fonte.count(antes) != 1:
            print('FALHA: mutante sem alteração')
            return 1
        m = pasta/'mutante'
        m.mkdir(exist_ok=True)
        (m/'menus_ub.c').write_text(fonte.replace(antes, 'Conv_Ler32(c, base + 4) == 0x40'))
        if not provas(compilar(m, m/'menus_ub.c'), m):
            print('FALHA: o mutante "== 0x40" passou')
            return 1
        print('ACUSOU o mutante: a condição de volta a == 0x40')
        print('teste_disc_fusion_sentinela: tudo certo; 1 mutante acusado')
        return 0
    finally:
        if a.pasta is None:
            shutil.rmtree(pasta, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
