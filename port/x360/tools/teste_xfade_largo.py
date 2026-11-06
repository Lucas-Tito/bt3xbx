#!/usr/bin/env python3
"""Compila o ajuste real dos vértices e exige transições largas nos dois ramos."""
from pathlib import Path
import resource
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
PRE = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static int largo=1, gPortMenuMode, gsAnchor, sWholeFrame, sHudSeen, sHudLayout;
static unsigned sHudFrame, gGsFrame;
static int Port_IsWide(void) { return largo; }
static int Port_AspectMilli(void) { return 1778; }
static int Port_PageAspectMilli(void) { return 1778; }
#define GS_FBP_QUADRO 0
static int gGsMainFbp;
static struct { uint32_t fbp; } gsTargets[1];
static struct { float x,y; } gsVerts[6];
static unsigned gsVertCount=6;
static void ajusta(int captura, int tipo, int alvo, int cor, int wide) {
    struct { int first,target,tex_is_target,mode[4]; } d={0};
    struct { int a; } v[3]={{128},{128},{128}};
    int type=tipo, fst=0, battleText=0, tbo=0;
    sWholeFrame=captura; largo=wide; d.tex_is_target=alvo; d.mode[0]=cor;
'''
FIM = r'''
}
static void prepara(float x0,float x1) {
    unsigned i;
    for(i=0;i<6;i++) { gsVerts[i].x=i<3?x0:x1; gsVerts[i].y=i%2?448:0; }
}
int main(void) {
    unsigned i;
    /* A captura cobre toda a tela em 16 tiras, como ScrXfade_Draw. */
    for(i=0;i<16;i++) {
        float x0=i*32.0f,x1=x0+32;
        prepara(x0,x1); ajusta(1,6,0,1,1);
        assert(gsVerts[0].x==x0 && gsVerts[5].x==x1);
    }
    /* Arte comum continua proporcional; véus sólidos, alvos auxiliares e 4:3 não estreitam. */
    prepara(32,64); ajusta(0,6,0,1,1); assert(gsVerts[0].x>32 && gsVerts[5].x>64);
    prepara(32,64); ajusta(0,6,0,0,1); assert(gsVerts[0].x==32 && gsVerts[5].x==64);
    prepara(32,64); ajusta(0,6,1,1,1); assert(gsVerts[0].x==32 && gsVerts[5].x==64);
    prepara(32,64); ajusta(0,6,0,1,0); assert(gsVerts[0].x==32 && gsVerts[5].x==64);
    return 0;
}
'''


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    s = (RAIZ / 'port/src/gs/gs_draw.c').read_text()
    a = s.rfind('#ifdef PORT_BIG_ENDIAN', 0, s.index('if (Port_IsWide() && !gPortMenuMode'))
    b = s.index('    if (tagHudViewport', a)
    bloco = s[a:b]
    assert bloco.count('!sWholeFrame') == 2
    with tempfile.TemporaryDirectory(prefix='bt4-xfade-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        for nome, texto, defs, negativo in (
            ('360', bloco, ['-DPORT_BIG_ENDIAN'], False),
            ('PC original', bloco, [], False),
            ('captura estreitada', bloco.replace('&& !sWholeFrame ', '', 1), ['-DPORT_BIG_ENDIAN'], True),
        ):
            f, exe = pasta / 'teste.c', pasta / 'teste'
            f.write_text(PRE + texto + FIM)
            subprocess.run(['gcc','-std=c99','-O2',*defs,str(f),'-o',str(exe)],check=True)
            r = subprocess.run([str(exe)],capture_output=True)
            assert (r.returncode != 0) == negativo, (nome,r.stderr)
            print(nome + (': cópia recusada' if negativo else ': 16 tiras e quatro controles aprovados'))
    print('Transição larga: tudo certo; prova de vértices, sem pixels do D3D9')


if __name__ == '__main__':
    main()
