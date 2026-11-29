#!/usr/bin/env python3
"""Executa os pedidos reais do cartão e recusa os tamanhos antigos no BT4."""
from pathlib import Path
import resource
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
PRE = r'''
#include <assert.h>
#include <string.h>
typedef unsigned char u8;
typedef unsigned u32;
typedef int s32;
static int bt4;
static int PortGame_IsBT4(void) { return bt4; }
typedef struct { u8 *icon; s32 iconSize; struct { char text[128]; } title; int titleBreak; } Pedido;
typedef struct { u32 *res; Pedido req; } Fluxo;
static Fluxo fluxo, *gMcFlow;
#define MCFLOW_TITLE_SAVE "Save"
#define MCFLOW_TITLE_REPLAY "Replay"
static void McCardFile_SetNames(Pedido *p, const char *n, int a, int b, int c) {}
'''
FIM = r'''
int main(void) {
    u32 res[0xcd10/4];
    int kind;
    /* Os offsets do B14 Rev2 e os tamanhos BT3 vêm dos recursos e leitores. */
    res[1]=0x20; res[2]=0x6660; res[3]=0xcd10;
    gMcFlow=&fluxo; gMcFlow->res=res;
    for(kind=0;kind<2;kind++) {
        bt4=0; McFlow_SetupRequest(kind,0);
        assert(gMcFlow->req.iconSize==(kind?0xbe8a:0x9c9a));
#ifdef PORT_BIG_ENDIAN
        bt4=1; McFlow_SetupRequest(kind,0);
        assert(gMcFlow->req.icon==(u8 *)res+res[kind+1]);
        assert(gMcFlow->req.iconSize==(kind?0x66b0:0x6640));
        assert(gMcFlow->req.icon+gMcFlow->req.iconSize<=(u8 *)res+sizeof(res));
#endif
    }
    return 0;
}
'''


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    fonte = (RAIZ/'src/sys/mcflow_a.c').read_text()
    a = fonte.index('void McFlow_SetupRequest(')
    b = fonte.index('\n/* Runs the "finished"', a)
    funcao = fonte[a:b]
    with tempfile.TemporaryDirectory(prefix='bt4-icones-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        for nome, texto, defs, negativo in (
                ('BE íntegro', funcao, ['-DPORT_BIG_ENDIAN'], False),
                ('PC original BT3', funcao, [], False),
                ('tamanhos BT3 no BT4', funcao.replace('#ifdef PORT_BIG_ENDIAN', '#if 0'),
                 ['-DPORT_BIG_ENDIAN'], True)):
            c, exe = pasta/'teste.c', pasta/'teste'
            c.write_text(PRE+texto+FIM)
            subprocess.run(['gcc', '-std=c89', '-pedantic-errors', '-O2', '-w',
                            *defs, str(c), '-o', str(exe)], check=True)
            r = subprocess.run([str(exe)], capture_output=True)
            assert (r.returncode != 0) == negativo, (nome, r.stderr)
            print(nome+(': recusado' if negativo else ': conforme'))
    print('TUDO CERTO: pedidos de save/replay limitados às seções BT4; BT3 preservado')


if __name__ == '__main__':
    main()
