#!/usr/bin/env python3
"""A conferência contra o mapa (conv_tool --mapa, contra_mapa) aceita a leitura de 4 bytes sobre byte só pelo valor.

Uso: teste_mapa_simetrica.py [--pasta PASTA]

Conversor global, frente C (item C1): o Flash_ClipSetUv e o TeamSel_Draw leem 0xFFFFFFFF num campo que a receita marca
como byte. Se os quatro bytes são palíndromos (b0 == b3 e b1 == b2), o u32 do PS2 (little-endian) e o do 360
(big-endian) é o mesmo número, e a leitura não é divergência; um valor assimétrico, ou bytes que o conversor trocou
com outra largura, continuam sendo erro. O teste inclui o conv_tool.c num programa de prova e chama contra_mapa com um
arquivo sintético e um mapa de leituras de 4 bytes:
  - bytes FF FF FF FF marcados como byte: iguais, contados "com o mesmo valor nas duas ordens", sem divergência;
  - bytes 01 02 03 04 marcados como byte: "tratou como byte" (uma não trocada);
  - bytes 01 02 02 01 (palíndromo): aceitos;
  - bytes FF FF FF FF com um byte não marcado como byte (livre): "não reconheceu";
  - bytes FF FF FF FF marcados como número de 2 bytes: "trocou com outra largura".
Mutante: a comparação b0 == b3 sem a b1 == b2 tem de ser acusada (o caso 01 02 03 01 passa a ser aceito).
"""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

RAIZ = Path(__file__).resolve().parents[3]

HARNESS = r'''
#define main conv_tool_main
#include "conv_tool.c"
#undef main
int main(int argc, char **argv) {
    enum { N = 40 };
    conv_u8 buf[N], feito[N];
    unsigned long ini = 0;
    int rc;
    (void)argc; (void)argv;
    mapa = argv[1];
    memset(buf, 0, sizeof(buf));
    memset(feito, CONV_BYTE, sizeof(feito));
    /* 0: FF FF FF FF byte; 4: 01 02 03 04 byte; 8: 01 02 02 01 byte; 12: FF FF FF FF com um byte livre;
       16: FF FF FF FF marcado como número de 2 bytes; 20: 01 02 03 01 byte (só a metade da simetria) */
    memset(buf + 0, 0xFF, 4);
    buf[4] = 1; buf[5] = 2; buf[6] = 3; buf[7] = 4;
    buf[8] = 1; buf[9] = 2; buf[10] = 2; buf[11] = 1;
    memset(buf + 12, 0xFF, 4); feito[14] = CONV_LIVRE;
    memset(buf + 16, 0xFF, 4); feito[16] = 2; feito[17] = CONV_CONT; feito[18] = 2; feito[19] = CONV_CONT;
    buf[20] = 1; buf[21] = 2; buf[22] = 3; buf[23] = 1;
    (void)ini;
    rc = contra_mapa("x", buf, feito, N, 0, N);
    printf("rc %d\n", rc);
    return 0;
}
'''


def compilar(pasta, fonte):
    h = pasta/'harness.c'
    h.write_text(HARNESS)
    exe = pasta/'prova'
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c')) if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=gnu89', '-O1', '-w', '-I'+str(fonte.parent), '-I'+str(RAIZ/'port/x360/conv'), str(h)] +
                   fontes + ['-o', str(exe)], check=True)
    return exe


def rodar(exe, pasta, leituras):
    mapa = pasta/'mapa.tsv'
    mapa.write_text(''.join(f'x\t{ofs}\t4\t1\n' for ofs in leituras))
    return subprocess.run([str(exe), str(mapa)], capture_output=True, text=True, timeout=60).stdout


def provas(exe, pasta):
    falhas = []
    # cada leitura sozinha, para ver o veredito de cada uma
    esperado = {0: 'simetrica', 4: 'erro', 8: 'simetrica', 12: 'erro', 20: 'erro'}
    for ofs, quer in esperado.items():
        out = rodar(exe, pasta, [ofs])
        sim = re.search(r'(\d+) leituras de 4 bytes sobre byte com o mesmo valor', out)
        erro = 'rc 1' in out
        if quer == 'simetrica' and not (sim and sim.group(1) == '1' and not erro):
            falhas.append(f'leitura em {ofs}: devia ser aceita pelo valor: {out.strip()}')
        if quer == 'erro' and (sim or not erro):
            falhas.append(f'leitura em {ofs}: devia ser divergência: {out.strip()}')
    # marcada como número de 2 bytes: a leitura de 4 sobre outra largura é erro (e não é do caso do byte)
    out = rodar(exe, pasta, [16])
    if 'rc 1' not in out or 'leituras de 4 bytes sobre byte com o mesmo valor' in out or 'trocou com outra largura' not in out:
        falhas.append(f'leitura em 16 (número de 2 bytes): devia ser outra largura: {out.strip()}')
    return falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--pasta', type=Path)
    p.add_argument('--fonte', type=Path, default=RAIZ/'port/x360/conv/conv_tool.c')
    a = p.parse_args()
    pasta = a.pasta or Path(tempfile.mkdtemp(prefix='mapa-sim-'))
    pasta.mkdir(parents=True, exist_ok=True)
    try:
        falhas = provas(compilar(pasta, a.fonte), pasta)
        for f in falhas:
            print('FALHA:', f)
        if falhas:
            return 1
        print('mapa: 4 bytes sobre byte com o mesmo valor nas duas ordens aceitos; valor assimétrico, byte livre e '
              'outra largura continuam divergindo', flush=True)
        fonte = a.fonte.read_text()
        acusados = 0
        for nome, antes, depois in [
                ('só a metade da simetria', 'return buf[a] == buf[a + 3] && buf[a + 1] == buf[a + 2];',
                 'return buf[a] == buf[a + 3];'),
                ('sem a conferência de byte', 'if (feito[a + k] != CONV_BYTE) {\n            return 0;',
                 'if (0) {\n            return 0;')]:
            if fonte.count(antes) != 1:
                print(f'FALHA: mutante "{nome}" sem alteração')
                return 1
            m = pasta/('mutante-'+str(acusados))
            m.mkdir(exist_ok=True)
            (m/'conv_tool.c').write_text(fonte.replace(antes, depois))
            if provas(compilar(m, m/'conv_tool.c'), m):
                acusados += 1
                print(f'ACUSOU o mutante: {nome}', flush=True)
            else:
                print(f'FALHA: o mutante "{nome}" passou')
                return 1
        print(f'teste_mapa_simetrica: tudo certo; {acusados} mutantes acusados')
        return 0
    finally:
        if a.pasta is None:
            shutil.rmtree(pasta, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
