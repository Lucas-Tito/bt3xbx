#!/usr/bin/env python3
"""Exige tipos atuais e recusa testemunhos e listas adulterados, sem emulador."""
import copy
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

import layout_vivo
import memdiff
import campos
from memoria_luta import Contexto, ContextoErro, Memoria, registro


def main():
    programas = sys.argv[1:]
    if len(programas) != 2:
        raise ValueError('informe os programas x86 e PPC')
    layout = layout_vivo.pareados(programas)
    with tempfile.TemporaryDirectory(prefix='layout-vivo-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        # O DWARF é obrigatório: a cópia sem tipos deve falhar antes de ler dados.
        sem = pasta/'sem-tipos'
        subprocess.run(['objcopy', '--strip-debug', programas[0], str(sem)], check=True)
        try:
            layout_vivo.extrair(sem)
        except (ValueError, subprocess.CalledProcessError):
            print('RECUSOU executável sem DWARF')
        else:
            raise AssertionError('aceitou executável sem tipos')
        # Uma build com capacidade diferente tem DWARF válido, mas não pode ser pareada.
        fonte = pasta/'tipos.c'
        fonte.write_text('''
typedef struct {void *base, *cur; int size, used;} BtlPoolSlot;
typedef struct {BtlPoolSlot slots[9]; void *arenaMem; unsigned arenaMask;} BtlPool;
typedef struct {void *head, *tail; int count;} Lista;
typedef struct {float push[4];} BObj;
typedef struct {struct {void *prev, *next;} link; BObj obj;} BtlObjNode;
typedef struct {struct {BtlObjNode objs[12]; Lista usedObjs;} table;} BtlObjWork;
typedef struct {void *seqIop, *hdIop;} SndBank;
typedef struct {SndBank bank[8]; void *iopBuf;} SndMgr;
BtlPool p; BtlObjWork w; SndMgr s;
int main(void) {return 0;}
''')
        outro = pasta/'capacidade-antiga'
        subprocess.run(['gcc', '-g', '-m32', str(fonte), '-o', str(outro)], check=True)
        try:
            layout_vivo.pareados((programas[0], str(outro)))
        except ValueError:
            print('RECUSOU tipos de capacidades diferentes entre builds')
        else:
            raise AssertionError('aceitou layouts diferentes')

        script = pasta/'disco.py'
        script.write_text(campos.MARCAS_PY+'''
gdb.execute('set max-value-size unlimited')
t = gdb.lookup_type('EftODiscRes')
fila = gdb.lookup_type('EftDiscMgr')
n = (fila.sizeof+15)//16*16
m = marcas_disco(t, n)
assert len(m) == n and n > t.sizeof
for nome in ('EftODiscRes', 'struct EftODiscRes'):
    vista = gdb.lookup_type(nome)
    assert marcas_pool(vista, n, 'EftDiscMgr_Init') == m, nome
    assert len(marcas_pool(vista, n, 'Outro_Init')) == vista.sizeof, nome
    print('VISTA CONFORME', nome)
for campo in ('head', 'tail', 'node', 'cursor'):
    o = int(gdb.parse_and_eval('&((EftDiscMgr*)0)->'+campo))
    s = int(gdb.parse_and_eval('sizeof(((EftDiscMgr*)0)->'+campo+')'))
    assert m[o:o+s] == marcas(fila)[o:o+s], campo
for errado in (0x660, n-1, n+16):
    try: marcas_disco(t, errado)
    except ValueError: print('RECUSOU tamanho de disco', hex(errado))
    else: raise AssertionError('aceitou tamanho de disco incorreto')
print('DISCO CONFORME', hex(n))
''')
        r = subprocess.run(['gdb', '-batch', '-nx', programas[0], '-ex', 'source '+str(script)],
                           capture_output=True, text=True, check=True)
        assert 'DISCO CONFORME' in r.stdout and not r.stderr, r
        print(r.stdout, end='')

        # Testemunho com todas as vagas do tipo real, inclusive as acima de oito.
        n = layout['BtlPool']['slots'][1] // layout['BtlPool']['slots'][2]
        memoria = Memoria([('global', 0x1000, bytes(4))], ['1000 B gBtlPool'], False)
        memoria.layout = layout
        arq = pasta/'testemunho.pool'
        linhas = ['POOL 1 100 0 0'] + [f'S {i} 0 0' for i in range(n)]
        arq.write_text('\n'.join(linhas)+'\n')
        assert len(registro(arq, memoria)[2]) == n
        for rotulo, mudadas in (
            ('slot ausente', linhas[:-1]),
            ('slot repetido', linhas+[linhas[-1]]),
            ('slot além do tipo', linhas+[f'S {n} 0 0']),
            ('testemunho antigo incompleto', linhas[:10]),
        ):
            arq.write_text('\n'.join(mudadas)+'\n')
            try:
                registro(arq, memoria)
            except ContextoErro:
                print('RECUSOU '+rotulo)
            else:
                raise AssertionError('aceitou '+rotulo)

        # Um objeto no último slot válido precisa ser aceito; o limite antigo era 12.
        tipo, node = layout['BtlObjWork'], layout['BtlObjNode']
        base = 0x2000
        inicio, tamanho, passo = tipo['table.objs']
        ultimo = base+inicio+tamanho-passo
        def contexto(contagem=1, proximo=0):
            ctx = Contexto.__new__(Contexto)
            ctx.layout, ctx.mapas, ctx.rotulos = copy.deepcopy(layout), {}, []
            ctx.tipos = {'BtlObjWork': b'\xfe'*tipo['tamanho']}
            for be, atributo in ((False, 'x'), (True, 'p')):
                dados = bytearray(tipo['tamanho'])
                for campo, valor in (('head', ultimo), ('tail', ultimo), ('count', contagem)):
                    struct.pack_into(('>' if be else '<')+'I', dados, tipo['table.usedObjs.'+campo][0], valor)
                struct.pack_into(('>' if be else '<')+'I', dados, ultimo-base+node['link.next'][0], proximo)
                m = Memoria([('global', 0x1000, struct.pack(('>' if be else '<')+'I', base)),
                             ('objeto', base, bytes(dados))], ['1000 B gBtlObjWork'], be)
                setattr(ctx, atributo, m)
            return ctx
        ctx = contexto()
        ctx.objetos()
        assert len(ctx.mapas[base]) == tipo['tamanho']
        for rotulo, kwargs in (('contagem incoerente', {'contagem': 2}),
                               ('ciclo na lista', {'proximo': ultimo}),
                               ('nó desalinhado', {'proximo': ultimo+1}),
                               ('nó além do vetor', {'proximo': base+inicio+tamanho})):
            try:
                contexto(**kwargs).objetos()
            except ContextoErro:
                print('RECUSOU '+rotulo)
            else:
                raise AssertionError('aceitou '+rotulo)
        # Cada bloco nativo tem cabeçalho de 64 bytes e uma lista por slot.
        def pool_nativo(proximo=0, cabeca=0x1020, pedido=96):
            ctx = Contexto.__new__(Contexto)
            ctx.rotulos = []
            for be, atributo in ((False, 'x'), (True, 'p')):
                fmt = '>' if be else '<'
                heap = bytearray(0xa0)
                struct.pack_into(fmt+'8I', heap, 0, memdiff.MAGIC, 1, 0, 0x20, 0xa0, 0x1020, pedido, 0)
                struct.pack_into(fmt+'I', heap, 0x9c, 0xa0)
                struct.pack_into(fmt+'I', heap, 0x20, proximo)
                globais = bytearray(n*4)
                struct.pack_into(fmt+'I', globais, (n-1)*4, cabeca)
                setattr(ctx, atributo, Memoria([('heap', 0x1000, bytes(heap)), ('global', 0x2000, bytes(globais))],
                                              ['2000 b nativeBlocks'], be))
            return ctx
        slots = {i: (0, 0) for i in range(n)}
        aloc = [(n-1, 0, 0, 0x1060, 32, 'Dono')]
        pool_nativo().pools_nativos(aloc, slots)
        for rotulo, kwargs in (('ciclo no pool nativo', {'proximo': 0x1020}),
                               ('bloco fora da lista nativa', {'cabeca': 0}),
                               ('cabeçalho deslocado', {'cabeca': 0x1024}),
                               ('tamanho nativo incorreto', {'pedido': 100})):
            try:
                pool_nativo(**kwargs).pools_nativos(aloc, slots)
            except ContextoErro:
                print('RECUSOU '+rotulo)
            else:
                raise AssertionError('aceitou '+rotulo)
    print('layout e contexto: tudo certo; último objeto válido, negativos recusados')


if __name__ == '__main__':
    main()
