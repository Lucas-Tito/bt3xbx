#!/usr/bin/env python3
"""Prova de host da capacidade que o src/battle/btl_obj.c passa a File_Request (conversor global, frente D, item D1).

Uso: teste_btl_res_cabe.py [--ppc] [--pasta PASTA]   (com --ppc, dentro do ~/vez.sh)

O btl_obj.c real, compilado como o 360 (PORT_BIG_ENDIAN, PORT_TEST_X360), contra um File_Request que anota o terceiro
argumento. As chamadas com buffer do próprio registro (BtlRes_Request de slot fixo, BtlRes_Reload, BtlRes_LoadSingle
do visualizador) têm de passar a capacidade do buffer que a BtlRes_Init e o ChrView_Init alocam (modelo 0xCE000 ou
0xE6800 no BT4, anim0 0x160800, anim1 0xCE800 ou 0xD3800 no BT4), não o tamanho do arquivo (File_GetSize), que era o
que fazia a guarda do File_Request nunca disparar. A carga pelo heap (slot comum) segue sem capacidade (0).
Dois mutantes (a capacidade volta a ser o tamanho do arquivo; a anim1 com a capacidade da anim0) têm de ser acusados.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

RAIZ = Path(__file__).resolve().parents[3]

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef int s32;
typedef struct F { void *buf; s32 size; s32 id; void *orig; } F;
typedef struct S { F file[3]; unsigned flags; s32 number; } S;
void BtlRes_Init(s32 prealloc);
s32 BtlRes_Request(s32 fixed, s32 model, s32 anim0, s32 anim1);
void BtlRes_CommitReload(void);
void BtlRes_Reload(s32 number, s32 model, s32 anim0, s32 anim1);
void BtlRes_LoadSingle(s32 fromHeap, S *slot, s32 model);
int gBt4;
unsigned char gBloco[0x1000000]; /* o BtlObjWork do port é bem maior que os 0x6B740 do original */
void *gBtlObjWork = gBloco;
int PortGame_IsBT4(void) { return gBt4; }
int TagTeam_Active(void) { return 0; }
int TagTeam_Count(void) { return 2; }
void *Heap_Alloc(unsigned n, int a, int b, int c) { (void)a; (void)b; (void)c; return calloc(1, n); }
void Heap_Free(void *p) { free(p); }
/* o arquivo é sempre bem maior que qualquer buffer: o tamanho do arquivo nunca é a capacidade */
s32 File_GetSize(s32 id) { (void)id; return 0x400000; }
void *File_Request(s32 id, void *buf, s32 cap) {
    printf("REQ %d %s %d\n", id, buf ? "buf" : "heap", cap);
    return buf ? buf : calloc(1, 16);
}
int main(int argc, char **argv) {
    static S solto;
    int n;
    if (argc != 2) return 2;
    gBt4 = atoi(argv[1]);
    BtlRes_Init(1);
    n = BtlRes_Request(1, 10, 11, 12);
    BtlRes_Reload(n, 20, 21, 22);
    printf("--\n");
    BtlRes_CommitReload(); /* a recarga seguinte só começa depois que a anterior foi trocada */
    BtlRes_Reload(n, 30, -1, -1);
    printf("--\n");
    solto.file[0].buf = calloc(1, 16);
    BtlRes_LoadSingle(0, &solto, 40);
    printf("--\n");
    BtlRes_Request(0, 50, 51, 52);
    return 0;
}
'''


def compilar(pasta, ppc, fonte):
    cc = (['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'] if ppc else
          ['gcc', '-m32', '-idirafter', '/usr/include/x86_64-linux-gnu'])
    h = pasta/'harness.c'
    h.write_text(HARNESS)
    exe = pasta/'btlres'
    o = pasta/'btl_obj.o'
    subprocess.run(cc + ['-std=gnu89', '-O1', '-w', '-fno-builtin', '-fcommon', '-DPORT', '-DPORT_BIG_ENDIAN',
                         '-DPORT_TEST_X360', '-include', str(RAIZ/'port/include/port_libm.h'),
                         '-I'+str(RAIZ/'include'), '-I'+str(RAIZ/'port/include'), '-include', 'port_compat.h',
                         '-I'+str(RAIZ/'src/sys'), '-c', str(fonte), '-o', str(o)], check=True)
    # o harness sem os headers do jogo nem o port_compat.h (que troca o malloc pelo do port)
    subprocess.run(cc + ['-std=gnu99', '-O1', '-w', str(h), str(o), '-Wl,--unresolved-symbols=ignore-all',
                         '-o', str(exe)], check=True)
    return exe


def esperado(bt4):
    modelo = 0xE6800 if bt4 else 0xCE000
    anim1 = 0xD3800 if bt4 else 0xCE800
    return [
        # BtlRes_Request(1, ...): o slot fixo lê para os buffers dele
        (10, 'buf', modelo), (11, 'buf', 0x160800), (12, 'buf', anim1),
        # BtlRes_Reload completo: o modelo vai ao buffer reserva, as animações por cima das antigas
        (20, 'buf', modelo), (21, 'buf', 0x160800), (22, 'buf', anim1),
        '--',
        # só o modelo
        (30, 'buf', modelo),
        '--',
        # o visualizador (buffer do ChrView_Init)
        (40, 'buf', modelo),
        '--',
        # slot do heap: sem buffer do chamador, sem capacidade
        (50, 'heap', 0), (51, 'heap', 0), (52, 'heap', 0)]


def provas(exe, ppc):
    falhas = []
    for bt4 in (0, 1):
        r = subprocess.run((['qemu-ppc'] if ppc else []) + [str(exe), str(bt4)], capture_output=True, text=True,
                           timeout=60)
        if r.returncode:
            falhas.append(f'BT4={bt4}: rc {r.returncode}: {r.stderr.strip()}')
            continue
        obtido = []
        for l in r.stdout.split('\n'):
            if l == '--':
                obtido.append('--')
            elif l.startswith('REQ '):
                _, i, onde, cap = l.split()
                obtido.append((int(i), onde, int(cap)))
        if obtido != esperado(bt4):
            falhas.append(f'BT4={bt4}: capacidades {obtido} (esperado {esperado(bt4)})')
    return falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--ppc', action='store_true')
    p.add_argument('--pasta', type=Path)
    p.add_argument('--fonte', type=Path, default=RAIZ/'src/battle/btl_obj.c',
                   help='o btl_obj.c a provar (para ver o teste falhar no código antigo)')
    a = p.parse_args()
    pasta = a.pasta or Path(tempfile.mkdtemp(prefix='btlres-'))
    pasta.mkdir(parents=True, exist_ok=True)
    try:
        falhas = provas(compilar(pasta, a.ppc, a.fonte), a.ppc)
        for f in falhas:
            print('FALHA:', f)
        if falhas:
            return 1
        print('capacidade: slot fixo, recarga, visualizador e heap com o que o buffer tem (USA e BT4)', flush=True)
        fonte = a.fonte.read_text()
        acusados = 0
        for nome, antes, depois in [
                ('capacidade = tamanho do arquivo', 'BtlRes_LoadFileCap(file, BtlRes_Capacity(file));',
                 'BtlRes_LoadFileCap(file, file->size);'),
                ('anim1 com a capacidade da anim0', 'return PortGame_IsBT4() ? 0xD3800 : BTL_RES_ANIM1_SIZE;',
                 'return BTL_RES_ANIM0_SIZE;')]:
            if fonte.count(antes) != 1:
                print(f'FALHA: mutante "{nome}" sem alteração')
                return 1
            m = pasta/('mutante-'+str(acusados))
            m.mkdir(exist_ok=True)
            (m/'btl_obj.c').write_text(fonte.replace(antes, depois))
            if provas(compilar(m, a.ppc, m/'btl_obj.c'), a.ppc):
                acusados += 1
                print(f'ACUSOU o mutante: {nome}', flush=True)
            else:
                print(f'FALHA: o mutante "{nome}" passou')
                return 1
        print(f'teste_btl_res_cabe: tudo certo ({"PPC" if a.ppc else "x86"}); {acusados} mutantes acusados')
        return 0
    finally:
        if a.pasta is None:
            shutil.rmtree(pasta, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
