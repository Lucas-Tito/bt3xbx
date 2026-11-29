#!/usr/bin/env python3
"""Câmeras recusadas: seleção real e primeira leitura ausente na origem.

Com --ppc, executar pela vez. A visão PPC troca só as tabelas e os campos
presentes das câmeras escolhidas. Não converte nem repara a ISO e não prova
que a técnica é alcançada automaticamente numa luta.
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
from teste_dublagens_cameras import esperado, u32
from dublagens_casos import carregar


def julgar(texto, selecao, funcao, expressao):
    exigir(selecao in texto, 'seleção diferente')
    exigir('Program received signal SIGSEGV' in texto, 'sinal diferente')
    exigir(re.search(r'#0 .*\b'+funcao+r'\b.*btl_demo_cam.c:', texto),
           'queda fora do leitor esperado')
    exigir(expressao in texto, 'campo diferente')
    exigir('pose ' not in texto, 'a avaliação não recusou os dados')


def main():
    casos = carregar('cameras_cruas')
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho dentro do repositório')
    p.mkdir(parents=True)
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    (p/'sonda.gdb').write_text('set pagination off\nset confirm off\nrun\nbt\nquit\n')
    alvos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-msse2', '-mfpmath=sse'], [])]
    if args.ppc:
        alvos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                              '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    for alvo, cc, _ in alvos:
        fontes = [RAIZ/'port/x360/headless/teste_cameras_cruas.c']
        fontes += [RAIZ/'src/battle'/f for f in ['eft_k.c', 'btl_scene.c', 'btl_demo_cam.c']]
        cmd = [*cc, '-g', '-DM2CTX', '-DPORT', '-std=gnu89', '-O0', '-ffp-contract=off',
               '-ffunction-sections', '-fdata-sections', '-I', str(RAIZ/'include'),
               '-include', str(RAIZ/'port/include/port_compat.h'),
               '-include', str(p/'malloc_sonda.h'), '-Wl,--gc-sections',
               '-o', str(p/('cameras-'+alvo)), *map(str, fontes)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        (p/('build-'+alvo+'.log')).write_text(r.stdout+r.stderr)
        r.check_returncode()

    falhas = []
    for iso, dados, id, indices, caso in [
            ('usa', args.dados_usa, 1482, [2], None),
            ('mod1', args.dados_mod1, casos['mod1']['id'], casos['mod1']['indices'], casos['mod1']),
            ('mod2', args.dados_mod2, casos['mod2']['id'], casos['mod2']['indices'], casos['mod2'])]:
        nome = f'pzs3us1/{id:05d}.bin'
        original = (dados/nome).read_bytes()
        a = u32(original, 24)
        b = original[a:]
        cam = u32(b, 32)
        exigir(len(b) % 4 == 0 and cam+64 <= len(b), 'tabela ausente')
        exigir(u32(b, cam) == 4, 'tabela diferente')
        for indice in indices:
            exigir(u32(b, cam+indice*4) != u32(b, cam+(indice+1)*4), 'câmera desativada')
            inicio = (cam+(u32(b, cam+indice*4) & ~3)) & 0xffffffff
            falha = caso is not None and indice in caso['falhas']
            tipo = caso['tipo'] if caso else None
            funcao, expressao = (caso['funcao'], caso['expressao']) if caso else (
                'DemoCam_FixupAnim', 'if (anim->needsFixup != 0) {')
            if falha and tipo == 'nulo':
                exigir(inicio+36 <= len(b) and u32(b, inicio+4) == 0 and
                       u32(b, inicio+24) == 0, 'a câmera anterior não tem mais defaults nulo')
            elif falha:
                exigir(len(b) <= inicio < len(b)+0x10000, 'início fora da guarda')

            # Visão independente do conversor: só o que o leitor vai ler.
            v = bytearray(b)
            for x in [*range(0, 64, 4), *range(cam, cam+64, 4)]:
                v[x:x+4] = b[x:x+4][::-1]
            if not falha:
                v[inicio:] = esperado(b[inicio:])
            elif inicio+36 <= len(b):
                for x in range(inicio, inicio+36, 4):
                    v[x:x+4] = b[x:x+4][::-1]
            base = f'{iso}-{id}-{indice}'
            for gerente in [0, 1]:
                selecao = f'selecionada {gerente} {indice} {inicio:08x} tamanho {len(b):08x}'
                saida_x86 = None
                for alvo, _, prefixo in alvos:
                    entrada = p/(base+'-'+alvo+'.bin')
                    entrada.write_bytes(b if alvo == 'x86' else v)
                    cmd = [str(p/('cameras-'+alvo)), str(entrada), str(indice), str(gerente)]
                    if alvo == 'x86':
                        r = subprocess.run(['gdb', '-batch', '-nx', '-x', str(p/'sonda.gdb'),
                                            '--args', *cmd], capture_output=True, text=True, timeout=30,
                                           env=dict(os.environ, DEBUGINFOD_URLS=''))
                        texto = r.stdout+r.stderr
                        (p/f'{base}-{gerente}-gdb.log').write_text(texto)
                        if falha:
                            julgar(texto, selecao, funcao, expressao)
                            for ruim in [texto.replace('SIGSEGV', 'SIGILL'),
                                         texto.replace(funcao, 'outro_leitor'),
                                         texto.replace(expressao, 'campo diferente'),
                                         texto.replace(selecao, 'seleção diferente')]:
                                try:
                                    julgar(ruim, selecao, funcao, expressao)
                                except ValueError:
                                    pass
                                else:
                                    raise ValueError('julgador aceitou registro adulterado')
                        else:
                            exigir('exited normally' in texto and 'received signal' not in texto,
                                   'controle x86 cru falhou')
                    r = subprocess.run([*prefixo, *cmd], capture_output=True, timeout=30)
                    (p/f'{base}-{gerente}-{alvo}.txt').write_bytes(r.stdout+r.stderr)
                    exigir(selecao.encode() in r.stdout, 'gerenciador selecionou outro início')
                    if falha:
                        exigir(r.returncode in (-11, 139) and b'pose ' not in r.stdout,
                               'leitor não caiu na origem recusada')
                        endereco = 'falha nulo' if tipo == 'nulo' else f'falha relativo {inicio+4:08x}'
                        exigir((endereco+'\n').encode() in r.stdout, 'endereço da leitura ausente diferente')
                    else:
                        exigir(r.returncode == 0 and b'pose ' in r.stdout, 'controle falhou')
                    if saida_x86 is None:
                        saida_x86 = r.stdout
                    exigir(saida_x86 == r.stdout, 'leitores x86/PPC diferentes')
            if falha:
                falhas.append(dict(iso=iso, arquivo=nome, camera=indice, inicio=a+inicio,
                                   tamanho=len(original), funcao=funcao, expressao=expressao))
            print(f'{base}: dois gerenciadores; '+('queda no leitor real, registros sabotados recusados'
                                                    if falha else 'controle e pose conformes'), flush=True)

    # Um controle USA sabotado precisa cair no mesmo consumidor de defaults.
    b = bytearray((args.dados_usa/'pzs3us1/01482.bin').read_bytes())
    a = u32(b, 24); cam = a+u32(b, a+32); ini = cam+(u32(b, cam+8) & ~3)
    struct.pack_into('<I', b, ini+4, 0)
    struct.pack_into('<I', b, ini+24, 0)
    entrada = p/'usa-sabotada.bin'; entrada.write_bytes(b[a:])
    r = subprocess.run(['gdb', '-batch', '-nx', '-x', str(p/'sonda.gdb'), '--args',
                        str(p/'cameras-x86'), str(entrada), '2', '0'], capture_output=True,
                       text=True, timeout=30, env=dict(os.environ, DEBUGINFOD_URLS=''))
    texto = r.stdout+r.stderr; (p/'usa-sabotada.log').write_text(texto)
    julgar(texto, f'selecionada 0 2 {ini-a:08x} tamanho {len(b)-a:08x}',
           'DemoCam_EvalAnim', '*out = *anim->defaults;')
    (p/'falhas-reais.json').write_text(json.dumps(falhas, ensure_ascii=False, indent=2)+'\n')
    print('Câmeras cruas: dois controles, três falhas dirigidas em duas origens; USA sabotada e registros recusados; tudo certo', flush=True)


if __name__ == '__main__':
    main()
