#!/usr/bin/env python3
"""Diagnóstico dirigido de campos ausentes nos lábios das dublagens.

Usa o leitor real com guarda, sem converter ou reparar modelos. Com --ppc,
executar pela vez do emulador. A visão PPC troca só campos presentes.
Não demonstra a chamada automática desses índices numa luta.
"""
import argparse
import json
import os
from pathlib import Path
import re
import resource
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def campos(b):
    """Primeira leitura ausente e união dos u16 presentes até essa leitura."""
    t = struct.unpack_from('<254I', b)
    exigir(t[0] == 252 and t[1] == 1024, 'modelo diferente')
    presentes = set()
    for i in range(53, 253):
        if t[i] == t[i+1]:
            continue
        a = t[i] & ~3
        exigir(a >= 1024, 'lábio sobre a tabela')
        if a+10 > len(b):
            return dict(entrada=i, inicio=a, tamanho=len(b), campo='count',
                        endereco=a+8), presentes
        presentes.add(a+8)
        n, = struct.unpack_from('<H', b, a+8)
        ultima = a+12+4*n
        # A leitura é u16 alinhada; exige que comece na guarda, sem usar
        # os no máximo três bytes de veneno anteriores a ela como prova.
        if ultima+2 > len(b):
            return dict(entrada=i, inicio=a, tamanho=len(b), campo='ultima',
                        endereco=ultima, count=n), presentes
        if not n:
            presentes.add(a+12)
        presentes.update(range(a+16, a+16+4*n, 2))
    return None, presentes


def julgar(texto, esperado):
    campo = esperado['campo']
    expressao = ('face->lipCount = data->count;' if campo == 'count'
                 else 'face->lipEnd = face->lip[face->lipCount - 1].frame;')
    exigir('Program received signal SIGSEGV' in texto, 'sinal diferente')
    exigir(re.search(r'#0 .*\bBtlObj_SetSubState\b.*src/battle/bobj_a.c:', texto),
           'queda fora do leitor real')
    exigir(expressao in texto, 'campo diferente')
    valores = re.findall(r'\$\d+ = (\S+)', texto)
    exigir(len(valores) == 3 and [int(x, 0) for x in valores] ==
           [esperado[k] for k in ['entrada', 'inicio', 'tamanho']],
           'entrada, ponteiro ou tamanho diferente')


def main():
    casos = carregar('labios_crus')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True)
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    (p/'sonda.gdb').write_text(
        'set pagination off\nset confirm off\nrun\nbt\nframe 0\ninfo args\n'
        'frame 1\np i\np/x p-b\np/x tamanho\nquit\n')
    alvos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-msse2', '-mfpmath=sse'])]
    if args.ppc:
        alvos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                              '-DPORT_BIG_ENDIAN']))
    for alvo, cc in alvos:
        cmd = [*cc, '-g', '-DM2CTX', '-DPORT', '-std=gnu89', '-O0',
               '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections',
               '-I'+str(RAIZ/'include'), '-include', str(RAIZ/'port/include/port_compat.h'),
               '-include', str(p/'malloc_sonda.h'), '-Wl,--gc-sections',
               '-o', str(p/('labios-'+alvo)),
               str(RAIZ/'port/x360/headless/teste_labios_modelo.c'),
               str(RAIZ/'src/battle/bobj_a.c')]
        r = subprocess.run(cmd, capture_output=True, text=True)
        (p/('build-'+alvo+'.log')).write_text(r.stdout+r.stderr)
        r.check_returncode()

    def executar(b, nome, esperado=None):
        cru = p/(nome+'-cru.bin')
        cru.write_bytes(b)
        determinado, presentes = campos(b)
        exigir(determinado == esperado, 'diagnóstico da origem mudou')
        if esperado:
            exigir(esperado['endereco'] >= (len(b)+3)//4*4,
                   'campo não começa na guarda')
        r = subprocess.run(['gdb', '-batch', '-nx', '-x', str(p/'sonda.gdb'),
                            '--args', str(p/'labios-x86'), str(cru), '--guarda'],
                           capture_output=True, text=True, timeout=30,
                           env=dict(os.environ, DEBUGINFOD_URLS=''))
        texto = r.stdout+r.stderr
        (p/(nome+'-x86.log')).write_text(texto)
        if esperado:
            julgar(texto, esperado)
            for ruim in [texto.replace('SIGSEGV', 'SIGILL'),
                         texto.replace('BtlObj_SetSubState', 'main'),
                         texto.replace('face->lipCount = data->count;', 'campo diferente')
                         if esperado['campo'] == 'count' else
                         texto.replace('face->lipEnd = face->lip[face->lipCount - 1].frame;',
                                       'campo diferente'),
                         texto.replace('$1 = '+str(esperado['entrada']), '$1 = 1')]:
                try:
                    julgar(ruim, esperado)
                except ValueError:
                    pass
                else:
                    raise ValueError('julgador aceitou registro adulterado')
        else:
            exigir('exited normally' in texto and 'received signal' not in texto,
                   'controle cru falhou')
        if args.ppc:
            # Não chama Conv_Arquivo: o tamanho e cada ausência permanecem.
            # Nenhum campo incompleto recebe preenchimento ou troca de bytes.
            v = bytearray(b)
            for a in range(0, 1024, 4):
                v[a:a+4] = b[a:a+4][::-1]
            for a in presentes:
                exigir(a+2 <= len(b), 'campo ausente entrou na visão')
                v[a:a+2] = b[a:a+2][::-1]
            exigir(len(v) == len(b), 'tamanho mudou')
            visao = p/(nome+'-visao-ppc.bin')
            visao.write_bytes(v)
            r = subprocess.run(['qemu-ppc', str(p/'labios-ppc'), str(visao), '--guarda'],
                               capture_output=True, timeout=30)
            (p/(nome+'-ppc.log')).write_bytes(r.stdout+r.stderr)
            if esperado:
                exigir(r.returncode in (-11, 139), 'PPC não acusou leitura ausente')
            else:
                linhas = [l for l in texto.splitlines() if re.match(r'^\d+ (?:nula|\d+ )', l)]
                exigir(r.returncode == 0 and ('\n'.join(linhas)+'\n').encode() == r.stdout,
                       'controle PPC diferente do leitor cru x86')

    origens = {'usa': args.dados_usa, 'mod1': args.dados_mod1, 'mod2': args.dados_mod2}
    controles = ([('usa', 1473)] + [('mod1', x) for x in casos['mod1']['controles']]
                 + [('mod2', x) for x in casos['mod2']['controles']])
    for iso, id in controles:
        executar((origens[iso]/f'pzs3us1/{id:05d}.bin').read_bytes(), f'{iso}-{id}')
        print(f'{iso}/{id}: controle cru x86'+('/visão PPC conforme' if args.ppc else ' conforme'),
              flush=True)
    ruim = bytearray((args.dados_usa/'pzs3us1/01473.bin').read_bytes())
    inicio, = struct.unpack_from('<I', ruim, 53*4)
    struct.pack_into('<H', ruim, inicio+8, 65535)
    esperado, _ = campos(ruim)
    exigir(esperado is not None and esperado['campo'] == 'ultima',
           'mutante não provocou última chave ausente')
    executar(ruim, 'usa-count-adulterado', esperado)
    print('USA: cópia com count 65535 cai no leitor real; mutantes do julgador recusados',
          flush=True)
    resultados = []
    for iso in ('mod1', 'mod2'):
        for id in casos[iso]['ids']:
            nome = f'pzs3us1/{id:05d}.bin'
            b = (origens[iso]/nome).read_bytes()
            esperado, _ = campos(b)
            exigir(esperado is not None, 'campo ausente não encontrado')
            executar(b, f'{iso}-{id}', esperado)
            resultados.append(dict(iso=iso, nome=nome, **esperado))
            print(f'{iso}/{nome}: entrada {esperado["entrada"]}, {esperado["campo"]} '
                  'fora da origem, SIGSEGV no leitor real x86; mutantes recusados'+
                  ('; visão PPC também recusada' if args.ppc else ''), flush=True)
    exigir(len(resultados) == casos['total'] and sum(r['campo'] == 'count' for r in resultados) == casos['contagens'],
           'quantidade de campos diferente')
    (p/'falhas-reais.json').write_text(json.dumps(resultados, indent=2)+'\n')
    print(f'Lábios crus: {casos["contagens"]} contagens e {casos["total"] - casos["contagens"]} últimas chaves '
          'ausentes demonstradas; alcance automático em luta não provado; tudo certo', flush=True)


if __name__ == '__main__':
    main()
