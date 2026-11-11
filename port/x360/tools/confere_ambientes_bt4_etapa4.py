#!/usr/bin/env python3
"""Confere os ambientes de port/x360/ambientes/bt4-etapa4 e, com --imagem, o tamanho do que vai por FTP.

Uso: confere_ambientes_bt4_etapa4.py [--imagem PASTA_COM_bt3-x360.iso.idx] [--autoteste]

Regras (as do environment.txt do console, port/x360/src/f2/posix360.c): uma chave por linha, NOME=VALOR ou -NOME, '#'
é comentário, linha de até 255 caracteres. Cada ambiente: log ligado, sem filme, save próprio e inédito (nome de até 42
caracteres, FATX), nenhuma chave de roteiro, demonstração ou de prova sem janela; os do BT4 com a imagem de teste e
BT3_ISO apontando o .idx, o do BT3 com a ISO convertida. --autoteste estraga cópias de propósito: cada estrago tem de
ser recusado.
"""
import argparse
import re
import struct
import sys
import tempfile
from pathlib import Path

PASTA = Path(__file__).resolve().parents[1] / 'ambientes/bt4-etapa4'
PROIBIDAS = ('BT3_ROTEIRO', 'BT3_DEMO', 'BT3_DESBLOQUEIO', 'BT3_TAG_LEGACY_LOADING', 'BT3_TAG_TEAM', 'BT3_TAG_PLAY',
             'BT3_TAG_VIEWS', 'BT3_TAG_ROSTER', 'BT3_GS', 'BT3_SOM')
QUATRO_GIB = 4 * 1024 ** 3


def le(texto):
    chaves, erros = {}, []
    for n, l in enumerate(texto.splitlines(), 1):
        if len(l) > 255:
            erros.append(f'linha {n} com {len(l)} caracteres')
        if '\u2014' in l:
            erros.append(f'linha {n} com travessão')
        if not l or l.startswith('#'):
            continue
        if l.startswith('-'):
            chaves[l[1:]] = None
        elif '=' in l:
            k, v = l.split('=', 1)
            chaves[k] = v
        else:
            erros.append(f'linha {n} sem "=" nem "-": {l[:40]}')
    return chaves, erros


def julga(nome, texto, ja_usados):
    chaves, erros = le(texto)
    bt4 = nome.startswith('bt4')
    for k in PROIBIDAS:
        if chaves.get(k) is not None:
            erros.append(f'chave {k} não vale no console (roteiro, demonstração ou prova sem janela)')
    for k, v in (('BT3_LOG', '1'), ('BT3_NOMOVIE', '1')):
        if chaves.get(k) != v:
            erros.append(f'falta {k}={v}')
    if bt4:
        if chaves.get('BT3_IMAGEM_TESTE') != '1':
            erros.append('falta BT3_IMAGEM_TESTE=1')
        if chaves.get('BT3_ISO') != 'game:\\bt3-x360.iso.idx':
            erros.append('BT3_ISO tem de apontar game:\\bt3-x360.iso.idx')
    else:
        if chaves.get('BT3_ISO') != 'game:\\bt3-x360.iso':
            erros.append('BT3_ISO tem de apontar game:\\bt3-x360.iso')
        if chaves.get('BT3_IMAGEM_TESTE') is not None:
            erros.append('o BT3 não usa BT3_IMAGEM_TESTE')
    s = chaves.get('BT3_SAVES') or ''
    m = re.fullmatch(r'game:\\(sv_b4e4' + re.escape(nome) + r')', s)
    if not m:
        erros.append(f'BT3_SAVES tem de ser game:\\sv_b4e4{nome}: {s!r}')
    else:
        if len(m.group(1)) > 42:
            erros.append('nome do save com mais de 42 caracteres (FATX)')
        if m.group(1) in ja_usados:
            erros.append('save repetido em outro ambiente')
        ja_usados.add(m.group(1))
    return erros


def ambientes(pasta):
    return {p.stem[len('environment_'):]: p.read_text() for p in sorted(Path(pasta).glob('environment_*.txt'))}


def confere_pasta(pasta):
    amb = ambientes(pasta)
    erros = [] if sorted(amb) == ['bt3controle', 'bt4equipe', 'bt4menu', 'bt4recusas'] else ['faltam ambientes: ' + ', '.join(sorted(amb))]
    usados = set()
    for nome, texto in amb.items():
        for e in julga(nome, texto, usados):
            erros.append(f'{nome}: {e}')
    leia = Path(pasta) / 'LEIA-ME.md'
    if not leia.is_file():
        erros.append('sem LEIA-ME.md')
    elif '\u2014' in leia.read_text():
        erros.append('LEIA-ME.md com travessão')
    return erros


def tamanho(imagem):
    """O que vai por FTP: as partes que o .idx nomeia (56 bytes: o índice é a entrada do transporte)."""
    idx = Path(imagem) / 'bt3-x360.iso.idx'
    partes = sorted(p for p in Path(imagem).iterdir() if re.fullmatch(r'bt3-x360\.iso\.\d{3}', p.name))
    total = idx.stat().st_size + sum(p.stat().st_size for p in partes)
    erros = [] if idx.stat().st_size == 56 else [f'.idx com {idx.stat().st_size} bytes (esperado 56)']
    for p in partes:
        if p.stat().st_size >= QUATRO_GIB:
            erros.append(f'{p.name} com {p.stat().st_size} bytes: passa de 4 GiB (FATX)')
    return partes, idx, total, erros


def autoteste():
    base = ambientes(PASTA)
    estragos = {
        'sem BT3_LOG': lambda t: t.replace('BT3_LOG=1\n', ''),
        'com roteiro': lambda t: t + 'BT3_ROTEIRO=game:\\x.txt\n',
        'com demonstração': lambda t: t + 'BT3_DEMO=1\n',
        'sem a imagem de teste': lambda t: t.replace('BT3_IMAGEM_TESTE=1\n', ''),
        'ISO errada': lambda t: t.replace('.iso.idx', '.iso').replace('bt3-x360.iso\n', 'x.iso\n'),
        'save de outro': lambda t: re.sub(r'sv_b4e4\w+', 'sv_b4e4outro', t),
        'save longo': lambda t: re.sub(r'sv_b4e4(\w+)', lambda m: 'sv_b4e4' + 'x' * 40, t),
        'linha sem igual': lambda t: t + 'BT3_LOG\n',
        'travessão': lambda t: t + '# a \u2014 b\n',
    }
    falhas = 0
    for rotulo, f in estragos.items():
        for nome, texto in base.items():
            novo = f(texto)
            if novo == texto and not (rotulo == 'ISO errada' and not nome.startswith('bt4')):
                continue   # o estrago não se aplica a este ambiente
            if not julga(nome, novo, set()):
                print(f'FALHA: o estrago "{rotulo}" passou em {nome}')
                falhas += 1
    with tempfile.TemporaryDirectory() as d:
        (Path(d) / 'bt3-x360.iso.idx').write_bytes(bytes(56))
        (Path(d) / 'bt3-x360.iso.000').write_bytes(b'')
        with open(Path(d) / 'bt3-x360.iso.000', 'r+b') as f:
            f.truncate(QUATRO_GIB)
        if not tamanho(d)[3]:
            print('FALHA: parte de 4 GiB passou'); falhas += 1
        (Path(d) / 'bt3-x360.iso.idx').write_bytes(bytes(55))
        if not tamanho(d)[3]:
            print('FALHA: .idx de 55 bytes passou'); falhas += 1
    print(f'autoteste: {"todos os estragos foram recusados" if not falhas else str(falhas) + " passaram"}')
    return falhas


def main(a):
    erros = confere_pasta(PASTA)
    if a.imagem:
        partes, idx, total, e = tamanho(a.imagem)
        erros += e
        for p in partes:
            print(f'{p.name}: {p.stat().st_size} bytes')
        print(f'{idx.name}: {idx.stat().st_size} bytes')
        amb = sum(len(t.encode()) for t in ambientes(PASTA).values())
        print(f'imagem de teste por FTP: {total} bytes ({total / 1024 ** 3:.3f} GiB); ambientes: {amb} bytes; '
              f'{len(partes) + 1} arquivos')
    for e in erros:
        print('FALHA:', e)
    print('ambientes: ' + ('ok' if not erros else f'{len(erros)} problema(s)'))
    if a.autoteste and autoteste():
        return 1
    return 1 if erros else 0


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--imagem', type=Path)
    p.add_argument('--autoteste', action='store_true')
    sys.exit(main(p.parse_args()))
