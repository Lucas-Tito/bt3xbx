#!/usr/bin/env python3
"""Etapas 3 e 4 (Latino, BR BETA2): as famílias da luta do BT3 que a carga híbrida materializa (hibrido_carga.c, luta_bt3).

Para cada arquivo cru da lista (rel, tam, formato, rc da receita no modo de bits, o da carga), a PPC (qemu) carrega os bytes crus pelo
Port_HbCarga e compara com a receita antecipada (Conv_Formato) byte a byte; no personagem_anim, também cada animação
expandida pelo Bpe_Decode real e convertida (teste_hibrido_luta.c). Arquivo que a receita recusa (rc -1) tem de parar
na carga com a mensagem do conversor, sem seguir com dados meio convertidos.

Verificador visto falhando: o mesmo teste com três cópias mutantes do hibrido_carga.c (sem o luta_bt3, sem o
bpeLegado, e materializando o personagem_anim sem a receita) tem de ser recusado, e o julgador recusa uma linha de
resumo adulterada. Executar só pelo ~/vez.sh (usa o qemu-ppc).
  teste_hibrido_luta.py --trabalho PASTA --dados PASTA_CRU --lista LISTA.tsv
"""
import argparse
import os
from pathlib import Path
import resource
import subprocess

import headless
from hibrido_piloto import exigir

RAIZ = headless.ROOT
FAMILIAS = ('personagem_anim', 'personagem_efeitos', 'roteiro_luta', 'cenario', 'labio_luta')
MUTANTES = {
    'sem_luta_bt3': ('    if(luta_bt3(b,tipo,nome))return;\n', ''),
    'sem_bpe_legado': ('    if(b->nativo && b->bpeLegado)return 0;', ''),
    'anim_sem_receita': ('        materializar(b,tipo,nome);b->bpeLegado=1;return 1;',
                         '        b->nativo=1;b->bpeLegado=1;return 1;'),
    'sem_labio': (' ||\n       !strcmp(tipo,"labio_luta")', ''),
}


def compilar(d, nome, hibrido):
    cc = ['powerpc-linux-gnu-gcc', '-static']
    flags = ['-std=gnu89', '-O2', '-g', '-ffunction-sections', '-fdata-sections', '-fno-strict-aliasing',
             '-ffp-contract=off', '-DM2CTX', '-DPORT', '-DPORT_BIG_ENDIAN', '-fsigned-char', '-Iinclude',
             '-Iport/include', '-Iport/x360/conv', '-include', 'port_compat.h']
    objs = []
    for i, f in enumerate(['port/x360/headless/teste_hibrido_luta.c', 'src/sys/bpe.c']):
        o = d/f'{nome}-{i}.o'
        r = headless.compile_ee(cc+flags+['-c'], f, o, ee=False, be=True)
        exigir(r.returncode == 0, r.stderr)
        objs.append(o)
    for f in [hibrido, *sorted((RAIZ/'port/x360/conv').glob('*.c'))]:
        if f.name in ('conv_tool.c', 'conv_jogo.c'):
            continue
        o = d/f'{nome}-{f.stem}.o'
        subprocess.run([*cc, '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                        '-I'+str(RAIZ/'port/x360/conv'), '-I'+str(RAIZ/'port/x360/src'), '-c', str(f), '-o', str(o)],
                       cwd=RAIZ, check=True)
        objs.append(o)
    exe = d/nome
    subprocess.run([*cc, '-Wl,--gc-sections', *map(str, objs), '-o', str(exe)], cwd=RAIZ, check=True)
    return exe


def rodar(exe, dados, rel, fmt, medir=False):
    env = {**os.environ, 'BT3_HIBRIDO_MEDIR': '1'} if medir else os.environ
    return subprocess.run(['qemu-ppc', str(exe), str(dados/rel), rel, fmt], capture_output=True, env=env)


def julgar(r, rel, fmt, rc):
    """None se o resultado é o esperado; senão a razão."""
    if rc == 1:
        esperado = f'{rel} {fmt}: '.encode()
        if r.returncode != 0 or not r.stdout.startswith(esperado) or b'iguais' not in r.stdout:
            return f'esperava carga igual à receita: rc {r.returncode}, {r.stdout[-200:]!r} {r.stderr[-300:]!r}'
        if fmt == 'personagem_anim' and b' 0 anima' in r.stdout:
            return 'nenhuma animação expandida'
        return None
    if r.returncode == 0 or b'h\xc3\xadbrido: ' not in r.stderr:
        return f'esperava recusa na carga: rc {r.returncode}, {r.stderr[-300:]!r}'
    return None


def main():
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--dados', type=Path, required=True)
    p.add_argument('--lista', type=Path, required=True)
    a = p.parse_args()
    a.trabalho.mkdir(parents=True, exist_ok=True)
    casos = []
    for linha in a.lista.read_text().splitlines()[1:]:
        rel, _, fmt, rc = linha.split('\t')[:4]
        if fmt in FAMILIAS:
            casos.append((rel, fmt, int(rc)))
    # cada ISO traz um subconjunto (a Latino não tem labio_luta); a lista tem de trazer ao menos o file[1], que os
    # mutantes do bpeLegado pedem, e a contagem por família vai para o resumo
    exigir(any(f == 'personagem_anim' and rc == 1 for _, f, rc in casos), 'lista sem file[1] aceito')
    print('famílias: ' + ', '.join(f'{f} {sum(c[1] == f for c in casos)}' for f in FAMILIAS), flush=True)
    fonte = RAIZ/'port/x360/src/hibrido_carga.c'
    exe = compilar(a.trabalho, 'luta', fonte)
    resumo = a.trabalho/'resumo.tsv'
    with resumo.open('w') as out:
        for rel, fmt, rc in casos:
            r = rodar(exe, a.dados, rel, fmt, medir=True)
            erro = julgar(r, rel, fmt, rc)
            exigir(erro is None, f'{rel} {fmt}: {erro}')
            ns = sum(int(l.split('ns=')[1]) for l in r.stderr.decode('utf-8', 'replace').splitlines()
                     if l.startswith('hibrido_carga: ') and 'ns=' in l)
            saida = (r.stdout.decode().strip() if rc == 1 else
                     r.stderr.decode('utf-8', 'replace').strip().splitlines()[-1])
            out.write(f'{rel}\t{fmt}\t{rc}\t{ns}\t{saida}\n')
            print(f'{rel} {fmt}: {saida}', flush=True)
    # Os mutantes: cada um tem de fazer o teste falhar em algum caso positivo da família que ele afeta.
    alvo = {'sem_luta_bt3': None, 'sem_bpe_legado': 'personagem_anim', 'anim_sem_receita': 'personagem_anim',
            'sem_labio': 'labio_luta'}
    texto = fonte.read_text()
    for nome, (de, para) in MUTANTES.items():
        exigir(texto.count(de) == 1, f'mutante {nome} sem alvo único')
        if not any(c[2] == 1 and (alvo[nome] is None or c[1] == alvo[nome]) for c in casos):
            print(f'mutante {nome}: sem caso de {alvo[nome]} nesta lista', flush=True)
            continue
        m = a.trabalho/f'hibrido_carga_{nome}.c'
        m.write_text(texto.replace(de, para))
        mexe = compilar(a.trabalho, nome, m)
        rel, fmt, rc = next(c for c in casos if c[2] == 1 and (alvo[nome] is None or c[1] == alvo[nome]))
        r = rodar(mexe, a.dados, rel, fmt)
        exigir(julgar(r, rel, fmt, rc) is not None, f'mutante {nome} passou em {rel}')
        print(f'mutante {nome}: recusado em {rel} ({r.stderr.decode("utf-8", "replace").strip()[-120:]!r})',
              flush=True)
    rel, fmt, rc = next(c for c in casos if c[2] == 1)
    r = rodar(exe, a.dados, rel, fmt)
    falso = subprocess.CompletedProcess(r.args, 0, r.stdout.replace(b'iguais', b'difere'), r.stderr)
    exigir(julgar(falso, rel, fmt, rc) is not None, 'julgador inoperante')
    print('julgador recusou o resumo adulterado', flush=True)
    print(f'tudo certo: {len(casos)} arquivos ({sum(c[2] == 1 for c in casos)} iguais à receita, '
          f'{sum(c[2] != 1 for c in casos)} recusados na carga)', flush=True)


if __name__ == '__main__':
    main()
