#!/usr/bin/env python3
"""Exercita os leitores reais da carga e a capacidade real do gerente de poeira."""
from pathlib import Path
import resource
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
ENSAIO = r'''
#include <assert.h>
#include <stddef.h>
#include <string.h>
#include "sys/loading.h"
#include "sys/pad.h"
#include "battle/eft_z.h"
#undef gPad
Pad gPad[2], gNativePad[PAD_COUNT];
LoadScreen gLoadScreen;
EftGndDustWork *gEftGndDust;
void *gEftGndDustList;
static EftGndDustWork trabalho;
static s32 ativo, bt4, pedido, tamanho, chamadas, botoes[2];
static char testemunho;
extern void EftGndDustMgr_Init(EftZTask *task);
s32 TagTeam_Active(void) { return ativo; }
int PortGame_IsBT4(void) { return bt4; }
void Pad_Update(void) {
    chamadas++;
    gNativePad[0].gamePressed=botoes[0];
    gNativePad[1].gamePressed=botoes[1];
}
s32 BtlPool_GetCurrent(void) { return 0; }
void *BtlPool_Alloc(s32 slot,s32 size) { assert(size==sizeof(trabalho)); return &trabalho; }
void List_Init(List *l) { memset(l,0,sizeof(*l)); }
void List_PushBack(List *l,ListNode *n) { l->count++; }
void EftTexSet_Load8(EftGndDustTex *tex,s32 *data) {}
s32 *BtlScene_GetCommonEntry(s32 i) { return 0; }
void EftGndDust_InitTemplate(void) {}
void *BtlTask_CreateChildList(EftZTask *t,s32 count,s32 size) {
    pedido=count; tamanho=size; return &testemunho;
}
#ifdef TESTE_PONTE
extern void __wrap_Pad_Update(void);
#define ATUALIZA __wrap_Pad_Update
#ifndef PORT_BIG_ENDIAN
extern void *__wrap_BtlTask_CreateChildList(EftZTask *,s32,s32);
#define CRIA __wrap_BtlTask_CreateChildList
#else
#define CRIA BtlTask_CreateChildList
#endif
#else
#define ATUALIZA Pad_Update
#define CRIA BtlTask_CreateChildList
#endif
int main(void) {
    EftZTask tarefa;
    void *classe[2];
    s32 i;
    assert(sizeof(Pad)==0x1c0 && offsetof(Pad,gamePressed)==0x18c);
    for(i=0;i<4;i++) {
        memset(gPad,0,sizeof(gPad));
        botoes[0]=(i&1)?LOAD_BUTTON:0;
        botoes[1]=(i&2)?LOAD_BUTTON:0;
        gPad[0].held=0x11;
        chamadas=0;
        ATUALIZA();
        assert(chamadas==1 && gPad[0].held==0x11);
#ifdef TESTE_PC_ORIGINAL
        gPad[0].gamePressed=botoes[0];
        gPad[1].gamePressed=botoes[1];
#endif
        gLoadScreen.presses=1;
        gLoadScreen.flags=LOAD_FLAG_TAKEN|LOAD_FLAG_PRESSED;
        Load_ReadInput();
        assert(gLoadScreen.presses==(i?0:1));
        assert(gLoadScreen.flags==(LOAD_FLAG_TAKEN|(i?LOAD_FLAG_PRESSED:0)));
    }
    memset(&tarefa,0,sizeof(tarefa));
    classe[0]=0; classe[1]=(void *)EftGndDustMgr_Init;
    tarefa.cls=classe;
    for(bt4=0;bt4<2;bt4++) for(ativo=0;ativo<2;ativo++) {
        EftGndDustMgr_Init(&tarefa);
#ifdef TESTE_PC_ORIGINAL
        assert(pedido==32);
#else
        assert(pedido==((ativo||bt4)?32:16));
#endif
        assert(tamanho==sizeof(EftGndDustEmit) && gEftGndDustList==&testemunho);
        assert(gEftGndDust->free[0].count==64 && gEftGndDust->free[1].count==63);
        classe[1]=0;
        assert(CRIA(&tarefa,73,91)==&testemunho && pedido==73 && tamanho==91);
        assert(CRIA(0,33,47)==&testemunho && pedido==33 && tamanho==47);
        classe[1]=(void *)EftGndDustMgr_Init;
    }
    return 0;
}
'''


def funcao(fonte, nome):
    inicio = fonte.index('void '+nome+'(')
    return fonte[inicio:fonte.index('\n}', inicio)+2]+'\n'


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    carga = (RAIZ/'src/sys/loading.c').read_text()
    a = carga.index('typedef struct LoadPad {')
    b = carga.index('extern void Pad_Update(void);', a)
    leitura = '#include "sys/loading.h"\n'+carga[a:b]+funcao(carga, 'Load_ReadInput')
    poeira = ('#include <string.h>\n#include "battle/eft_z.h"\n'+
              funcao((RAIZ/'src/battle/eft_z.c').read_text(), 'EftGndDustMgr_Init'))
    ponte = (RAIZ/'port/x360/headless/compat_bt3.c').read_text()
    casos = [
        ('BE íntegro', leitura, poeira, ponte, ['-DPORT_BIG_ENDIAN'], False),
        ('x86 com ponte de teste', leitura, poeira, ponte, ['-DTESTE_PONTE'], False),
        ('BE com espelho de teste', leitura, poeira, ponte, ['-DPORT_BIG_ENDIAN', '-DTESTE_PONTE'], False),
        ('PC original preservado', leitura, poeira, ponte, ['-DTESTE_PC_ORIGINAL'], False),
        ('BE com controle antigo', leitura.replace('#ifdef PORT_BIG_ENDIAN', '#if 0'),
         poeira, ponte, ['-DPORT_BIG_ENDIAN'], True),
        ('BE com poeira ampliada fora de equipe', leitura,
         poeira.replace('#ifdef PORT_BIG_ENDIAN', '#if 0'), ponte, ['-DPORT_BIG_ENDIAN'], True),
        ('ponte sem espelho dos controles', leitura, poeira,
         ponte.replace('gPad[i].gamePressed = gNativePad[i].gamePressed;', '(void)i;'), ['-DTESTE_PONTE'], True),
        ('ponte alterando outras listas', leitura, poeira,
         ponte.replace('task->cls[1] == (void *)EftGndDustMgr_Init &&', ''), ['-DTESTE_PONTE'], True),
        ('ponte sem limite do BT3', leitura, poeira,
         ponte.replace('count = 16;', 'count = count;'), ['-DTESTE_PONTE'], True),
        ('ponte limitando também o BT4', leitura, poeira,
         ponte.replace(' && !PortGame_IsBT4()', ''), ['-DTESTE_PONTE'], True),
    ]
    with tempfile.TemporaryDirectory(prefix='bt3-compat-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        for nome, leitor, gerente, hook, defs, negativo in casos:
            for arquivo, texto in [('carga.c', leitor), ('poeira.c', gerente),
                                    ('ponte.c', hook), ('ensaio.c', ENSAIO)]:
                (pasta/arquivo).write_text(texto)
            fontes = ['carga.c', 'poeira.c', 'ensaio.c']
            if '-DTESTE_PONTE' in defs:
                fontes += ['ponte.c']
                defs = defs+['-Wl,--wrap=Pad_Update']
                if '-DPORT_BIG_ENDIAN' not in defs:
                    defs += ['-Wl,--wrap=BtlTask_CreateChildList']
            subprocess.run(['gcc', '-m32', '-std=gnu89', '-O2', '-w', '-DPORT_TEST_X360', '-I'+str(RAIZ/'include'),
                            '-I'+str(RAIZ/'port/include'), '-include', 'port_compat.h',
                            *defs, *fontes, '-o', 'ensaio'], cwd=pasta, check=True)
            r = subprocess.run([str(pasta/'ensaio')], capture_output=True)
            assert (r.returncode != 0) == negativo, (nome, r.returncode, r.stderr)
            print(nome+(': recusado' if negativo else ': conforme'))
    print('TUDO CERTO: duas portas da carga, limite de poeira por modo e outras listas preservadas')


if __name__ == '__main__':
    main()
