#!/usr/bin/env python3
"""Limites reais do banco da arena e ponte x86, com cabeçalhos do jogo."""
from pathlib import Path
import resource
import struct
import subprocess
import sys
import tempfile
import zlib

RAIZ = Path(__file__).resolve().parents[3]
ENSAIO = r'''
#include <assert.h>
#include <string.h>
#include "battle/battle_work.h"
#include "battle/battle_setup.h"
#include "sys/job.h"
static int bt4, stage, inicio, pedido;
static BtlJob trabalho;
static BtlJob *cabeca;
static Queue fila;
Queue *gJobQueue;
int PortGame_IsBT4(void) { return bt4; }
s32 Battle_GetStartStage(void) { return inicio; }
s32 Battle_GetStage(void) { return stage; }
s32 BtlLoad_StepInitial(BtlJob *j) { return 0; }
s32 BtlLoad_StepStageReload(BtlJob *j) { return 0; }
s32 BtlLoad_StepStageChange(BtlJob *j) { return 0; }
s32 BtlLoad_StepObject(BtlJob *j) { return 0; }
void *Queue_Peek(Queue *q) { assert(q==&fila); return cabeca; }
void *__real_File_Request(s32 id,void *buffer) { pedido=id; return buffer; }
extern s32 banco(s32 stage);
#ifdef TESTE_PONTE
extern void *__wrap_File_Request(s32,void *);
#endif
int main(void) {
    int s, j, estado, id, testeFila;
    s32 (*leitores[])(BtlJob *)={BtlLoad_StepInitial,BtlLoad_StepStageReload,
        BtlLoad_StepStageChange,BtlLoad_StepObject};
    for(bt4=0;bt4<2;bt4++) for(s=0;s<80;s++) {
        int limiar;
#ifdef PORT_BIG_ENDIAN
        limiar=35;
#else
        limiar=34;
#endif
        assert(banco(s)==(bt4?1424+s:BTL_FILE_SND_STAGE+(s<limiar?s:0)));
    }
#ifdef TESTE_PONTE
    for(bt4=0;bt4<2;bt4++) for(stage=0;stage<40;stage++)
    for(inicio=33;inicio<36;inicio++) for(j=0;j<4;j++)
    for(estado=0;estado<6;estado++) for(testeFila=0;testeFila<3;testeFila++)
    for(id=BTL_FILE_SND_STAGE;id<=BTL_FILE_SND_STAGE+35;id++) {
        int esperado=id;
        trabalho.step=leitores[j]; trabalho.state=estado;
        gJobQueue=testeFila?&fila:0;
        cabeca=testeFila==2?&trabalho:0;
        if(!bt4 && testeFila==2 && id==BTL_FILE_SND_STAGE &&
           ((j==0 && estado==0 && inicio==34) ||
            (j==1 && estado==1 && stage==34) ||
            (j==2 && estado==4 && stage==34)))esperado+=34;
        assert(__wrap_File_Request(id,&trabalho)==&trabalho);
        assert(pedido==esperado);
    }
#endif
    return 0;
}
'''


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    fonte = (RAIZ/'src/battle/battle_load.c').read_text()
    inicio = fonte.index('#ifdef PORT\n')
    macros = fonte[inicio:fonte.index('\n/*\n * Battle loader', inicio)]
    ponte = (RAIZ/'port/x360/headless/compat_stage_bank.c').read_text()
    casos = [
        ('BE e limites BT3/BT4', macros, ponte, ['-DPORT_BIG_ENDIAN'], False),
        ('PC original preservado', macros, ponte, [], False),
        ('referência x86 e pedidos de outras origens', macros, ponte, ['-DTESTE_PONTE'], False),
        ('limite BE anterior', macros.replace('>=0x23', '>=0x22'), ponte, ['-DPORT_BIG_ENDIAN'], True),
        ('ponte sem correção', macros, ponte.replace('id += 34', 'id += 0'), ['-DTESTE_PONTE'], True),
        ('ponte também no BT4', macros, ponte.replace(' && !PortGame_IsBT4()', ''), ['-DTESTE_PONTE'], True),
        ('ponte em outro trabalho', macros, ponte.replace('job->step == BtlLoad_StepInitial', '1'), ['-DTESTE_PONTE'], True),
        ('ponte em outro passo', macros, ponte.replace('job->state == 0', 'job->state == 1'), ['-DTESTE_PONTE'], True),
        ('ponte em outra arena', macros, ponte.replace('stage == 34', 'stage == 33'), ['-DTESTE_PONTE'], True),
    ]
    with tempfile.TemporaryDirectory(prefix='bt3-banco-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        for nome, definicoes, hook, defs, negativo in casos:
            (pasta/'banco.c').write_text('#include "battle/battle_work.h"\n'+definicoes+
                                        '\ns32 banco(s32 stage) { return BTL_STAGE_BANK(stage); }\n')
            (pasta/'ponte.c').write_text(hook)
            (pasta/'ensaio.c').write_text(ENSAIO)
            fontes = ['banco.c', 'ensaio.c']+(['ponte.c'] if '-DTESTE_PONTE' in defs else [])
            subprocess.run(['gcc', '-m32', '-std=gnu89', '-O2', '-w', '-DPORT_TEST_X360',
                            '-I'+str(RAIZ/'include'), '-I'+str(RAIZ/'port/include'),
                            '-include', 'port_compat.h', *defs, *fontes, '-o', 'ensaio'],
                           cwd=pasta, check=True)
            r = subprocess.run([str(pasta/'ensaio')], capture_output=True)
            assert (r.returncode != 0) == negativo, (nome, r.returncode, r.stderr)
            print(nome+(': recusado' if negativo else ': conforme'))
    dados = Path(sys.argv[1])
    for stage, indice, tamanho, crc in [(0, 333, 79232, 0xfdd025cf), (34, 367, 68032, 0x8d7eed62)]:
        b = (dados/f'pzs3us1/{indice:05d}.bin').read_bytes()
        n, a, h, fim = struct.unpack_from('<4I', b)
        assert n == 3 and h-a == tamanho and zlib.crc32(b[a:h]) == crc
        assert indice == 0x14e+stage-1
        print(f'Arena {stage}: {indice:05d}, corpo {h-a}, CRC {crc:08x}, conforme ao rastro real')
    modelo = (dados/'pzs3us1/00368.bin').read_bytes()
    assert struct.unpack_from('<I', modelo)[0] == 25
    print('Arena 35: 00368 já é modelo, fallback preservado')
    print('TUDO CERTO: três caminhos, seis mutantes recusados; execução oficial ainda pendente')


if __name__ == '__main__':
    main()
