#!/usr/bin/env python3
"""Prova de host da guarda dos buffers fixos (conversor global, frente D): src/sys/file.c e port/src/plat_file.c reais,
compilados com PORT_BIG_ENDIAN (o caminho do 360 e da PPC sem janela) contra stubs do ADXF, da fila e do diário.

Uso: teste_carga_cabe.py [--ppc] [--pasta PASTA]   (com --ppc, dentro do ~/vez.sh)

File_LoadSync e File_Request com o buffer do chamador e a capacidade (0x16800, a dos retratos):
- o arquivo do tamanho da capacidade (45 setores) passa;
- um setor a mais para o jogo, com o diário dizendo a entrada (pzs4us1/01819.bin), o tamanho e a capacidade;
- sem buffer do chamador (o jogo aloca pelo tamanho) ou com capacidade 0, passa.
Dois mutantes (a guarda com folga de um setor em cada função) têm de ser acusados. Sai com 0 e "tudo certo".
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

RAIZ = Path(__file__).resolve().parents[3]

STUBS = r'''
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Sem os headers do jogo (os tipos daqui não precisam bater com os deles: só os símbolos). */
void *File_LoadSync(int id, void *buf, int cap);
void *File_Request(int id, void *buf, int cap);
/* O que o file.c e o plat_file.c pedem, sem o jogo: o ADXF é o do plat_file.c, sobre um arquivo de `gSetores`
   setores (Port_FileSize). */
int gSetores;
void Port_GsEspera(void) {}
void Port_VBlank(void) {}
void *ADXT_Create(int a, void *b, int c) { (void)a; (void)b; (void)c; return 0; }
void ADXT_Init(void) {}
void ADXT_SetReloadSct(void *a, int b) { (void)a; (void)b; }
void ADXT_SetSvrFreq(void *a, int b) { (void)a; (void)b; }
void ADXT_StartAfs(void *a, int b, int c) { (void)a; (void)b; (void)c; }
char gAdxDvdFsParam[64], gAdxFcacheParam[64], gAdxPlayerTbl[1024], gAfsPartitionTbl[1024], gFileDirName[64],
     gFileRootDir[64];
char *gDiscExeNameTbl[4];
unsigned gVsyncCount;
void *Heap_Alloc(unsigned n, int a, int b, int c) { (void)a; (void)b; (void)c; return malloc(n); }
void Heap_Free(void *p) { free(p); }
static double sReq[16]; /* um FileReq com folga */
void *List_PopFront(void *l) { (void)l; return &sReq; }
void List_PushBack(void *l, void *n) { (void)l; (void)n; }
void List_AppendList(void *a, void *b) { (void)a; (void)b; }
int List_GetCount(void *l) { (void)l; return 0; }
void *List_GetHead(void *l) { (void)l; return 0; }
void *List_GetNext(void *l) { (void)l; return 0; }
void List_Init(void *l, int a, int b) { (void)l; (void)a; (void)b; }
void List_Remove(void *l, void *n) { (void)l; (void)n; }
int Port_FastFileQueue(void) { return 0; }
long long Port_LoadTimeUs(void) { return 0; }
void Port_TagTeamFatal(const char *m) { printf("FATAL %s\n", m); exit(9); }
int sceCdSearchFile(void *f, char *n) { (void)f; (void)n; return 0; }
void *sceGsSyncVCallback(int (*h)(int)) { (void)h; return 0; }
/* plat_file.c */
int PortGame_IsBT4(void) { return 1; }
int PortGame_Partition(int id) { return id >= 0xD48 ? 2 : 1; }
int PortGame_FileIndex(int id) { return id >= 0xD48 ? id - 0xD48 : id - 1; }
long Port_FileSize(const char *r) { (void)r; return (long)gSetores * 2048; }
size_t Port_FileReadAt(const char *r, long o, void *b, size_t n) { (void)r; (void)o; memset(b, 0, n); return n; }
void Port_TestSlow(int a, int b) { (void)a; (void)b; }
void *Port_LowAlloc(size_t n) { return malloc(n); }
void Port_LowFree(void *p) { free(p); }
int PortStages_Alias(const char *r, char *b, int n) { (void)r; (void)b; (void)n; return 0; }
int PortSongs_Alias(const char *r, char *b, int n) { (void)r; (void)b; (void)n; return 0; }
void Diario_Escrever(const char *f, ...) {
    va_list a; va_start(a, f); fputs("DIARIO ", stdout); vprintf(f, a); va_end(a); putchar('\n');
}
void Port_Abortar(void) { puts("ABORTOU"); fflush(stdout); exit(7); }
int main(int argc, char **argv) {
    static char buf[0x40000];
    int req, comBuf;
    if (argc != 5) return 2;
    req = !strcmp(argv[1], "req");
    gSetores = atoi(argv[2]);
    comBuf = atoi(argv[4]);
    if (req) File_Request(1820, comBuf ? buf : NULL, atoi(argv[3]));
    else File_LoadSync(1820, comBuf ? buf : NULL, atoi(argv[3]));
    puts("PASSOU");
    return 0;
}
'''


def compilar(pasta, ppc, file_c):
    cc = (['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'] if ppc else
          # (os headers de 32 bits do sistema só depois dos do jogo: senão "sys/file.h" vira o do sistema)
          ['gcc', '-m32', '-idirafter', '/usr/include/x86_64-linux-gnu'])
    base = cc + ['-std=gnu89', '-O1', '-w', '-fno-builtin', '-fcommon', '-DPORT', '-DPORT_BIG_ENDIAN',
                 '-include', str(RAIZ/'port/include/port_libm.h'), '-I'+str(RAIZ/'include'),
                 '-I'+str(RAIZ/'port/include'), '-include', 'port_compat.h', '-I'+str(RAIZ/'src/sys')]
    stubs = pasta/'stubs.c'
    stubs.write_text(STUBS)
    exe = pasta/'carga'
    objs = []
    for i, f in enumerate((file_c, RAIZ/'port/src/plat_file.c')):
        o = pasta/f'jogo{i}.o'
        subprocess.run(base + ['-c', str(f), '-o', str(o)], check=True)
        objs.append(str(o))
    # Os stubs sem os headers do jogo nem o port_compat.h (que troca malloc pelo do port).
    subprocess.run(cc + ['-std=gnu99', '-O1', '-w', str(stubs)] + objs + ['-o', str(exe)], check=True)
    return exe


def rodar(exe, ppc, *args):
    r = subprocess.run((['qemu-ppc'] if ppc else []) + [str(exe)] + [str(a) for a in args],
                       capture_output=True, text=True, timeout=60)
    return r.returncode, r.stdout


def provas(exe, ppc):
    """Devolve a lista de falhas (vazia = tudo certo)."""
    falhas = []
    cap = 0x16800
    for modo in ('sync', 'req'):
        rc, out = rodar(exe, ppc, modo, cap//2048, cap, 1)
        if rc or 'PASSOU' not in out:
            falhas.append(f'{modo}: o arquivo do tamanho da capacidade não passou ({rc}): {out.strip()}')
        rc, out = rodar(exe, ppc, modo, cap//2048+1, cap, 1)
        esperado = 'carga: pzs4us1/01819.bin tem 94208 bytes e o buffer do jogo para ele tem 92160'
        if rc != 7 or esperado not in out or 'PASSOU' in out:
            falhas.append(f'{modo}: um setor a mais não parou com o diário ({rc}): {out.strip()}')
        for args in ((cap//2048+50, cap, 0), (cap//2048+50, 0, 1)):
            rc, out = rodar(exe, ppc, modo, *args)
            if rc or 'PASSOU' not in out:
                falhas.append(f'{modo} {args}: sem buffer do chamador ou sem capacidade não passou ({rc})')
    return falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--ppc', action='store_true')
    p.add_argument('--pasta', type=Path)
    a = p.parse_args()
    pasta = a.pasta or Path(tempfile.mkdtemp(prefix='carga-cabe-'))
    pasta.mkdir(parents=True, exist_ok=True)
    try:
        falhas = provas(compilar(pasta, a.ppc, RAIZ/'src/sys/file.c'), a.ppc)
        for f in falhas:
            print('FALHA:', f)
        if falhas:
            return 1
        print('guarda: o tamanho da capacidade passa; um setor a mais para com o diário; sem buffer ou sem capacidade '
              'passa (File_LoadSync e File_Request)', flush=True)
        fonte = (RAIZ/'src/sys/file.c').read_text()
        acusados = 0
        for nome, antes, depois in [
                ('File_LoadSyncEx', 'sectors * FILE_SECTOR_SIZE > unused)',
                 'sectors * FILE_SECTOR_SIZE > unused + FILE_SECTOR_SIZE)'),
                ('File_Request', 'sectors * FILE_SECTOR_SIZE > capacity)',
                 'sectors * FILE_SECTOR_SIZE > capacity + FILE_SECTOR_SIZE)')]:
            if fonte.count(antes) != 1:
                print(f'FALHA: mutante {nome} sem alteração')
                return 1
            m = pasta/f'mutante-{nome}'
            m.mkdir(exist_ok=True)
            (m/'file.c').write_text(fonte.replace(antes, depois))
            if provas(compilar(m, a.ppc, m/'file.c'), a.ppc):
                acusados += 1
                print(f'ACUSOU o mutante: guarda do {nome} com um setor de folga', flush=True)
            else:
                print(f'FALHA: o mutante {nome} passou')
                return 1
        print(f'teste_carga_cabe: tudo certo ({"PPC" if a.ppc else "x86"}); {acusados} mutantes acusados')
        return 0
    finally:
        if a.pasta is None:
            shutil.rmtree(pasta, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
