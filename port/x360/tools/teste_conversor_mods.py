#!/usr/bin/env python3
"""Censo, recusas e igualdade integral dos caminhos PC/console, sem alterar as ISOs do usuário.

O controle positivo restaura oito entradas incompatíveis da PT-BR com a USA do usuário.
Esse controle privado NÃO prova aceitação da PT-BR fornecida, que deve ser recusada.
--ppc roda só a etapa PPC preparada pela etapa nativa; exige flock e qemu exclusivo.
"""
import argparse
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tarfile
import convert_iso as pc
import dividir_imagem
from teste_iso_console import compilar

RUINS = ['00453', '03358', '03359', '03368', '03369', '03370', '03377', '03383']
CAUDAS = ['00005', '00452', '00461']


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


def rodar(cmd, log, codigo=0, env=None, contem=None):
    with log.open('w') as f:
        r = subprocess.run([str(x) for x in cmd], stdout=f, stderr=subprocess.STDOUT, env=env)
    texto = log.read_text()
    exigir(r.returncode == codigo and (contem is None or contem in texto),
           f'{log}: saída {r.returncode}; esperado {codigo}, trecho {contem!r}')
    print(f'{log.name}: saída {r.returncode}', flush=True)
    return texto


def partes_iguais(pasta, ref):
    versao, total, limite, tamanhos, digest = dividir_imagem.abrir_indice((pasta / 'bt3-x360.idx').read_bytes())
    exigir(versao == 2, 'índice do conjunto sem o SHA256 lógico')
    n = len(tamanhos)
    h = hashlib.sha256()
    pos = 0
    with ref.open('rb') as f:
        for i in range(n):
            arq = pasta / f'bt3-x360.{i:03}'
            exigir(arq.stat().st_size == min(limite, total-pos), 'tamanho da parte não confere')
            with arq.open('rb') as g:
                while b := g.read(pc.BLOCO):
                    exigir(b == f.read(len(b)), f'partes diferentes em {pos}')
                    h.update(b)
                    pos += len(b)
        exigir(pos == total == ref.stat().st_size and not f.read(1), 'tamanho lógico não confere')
    exigir(h.digest() == digest, 'digest do manifesto não confere')
    print(f'partes: {n}, {pos} bytes iguais; SHA256 {h.hexdigest()}', flush=True)


def nativa(a):
    d = a.trabalho
    d.mkdir()
    (d / 'commit.txt').write_text(subprocess.check_output(['git', 'rev-parse', 'HEAD'], text=True))
    exe = compilar(d / 'console')
    tool = d / 'console/selo/conv_tool'
    for nome in ('bt3-x360.tmp', 'bt3-x360.T31'):
        reservado = d / nome
        reservado.write_bytes(b'origem preservada')
        rodar([exe, reservado], d / (nome+'.log'), 10, dict(os.environ, TESTE_GAME=str(d)))
        exigir(reservado.read_bytes() == b'origem preservada', 'limpeza apagou a origem com nome reservado')
        reservado.unlink()

    env = dict(os.environ, OUT=str(d / 'pc'))
    rodar(['bash', 'port/x360/tools/construir_conversor_pc.sh'], d / 'build-pc.log', env=env)
    indices = []
    for caminho in (a.usa, a.mod):
        with caminho.open('rb') as f:
            indices.append(pc.inventario(f))
    usa, mod = indices
    iguais, diferentes, contagens = 0, [], [0, 0, 0]
    nomes = pc.selecionados(str(tool), usa)
    dados = d / 'alteradas'
    with a.usa.open('rb') as f, a.mod.open('rb') as g:
        for nome in usa:
            if not nome.startswith('pzs3us'):
                continue
            x, y = pc.ler(f, *usa[nome]), pc.ler(g, *mod[nome])
            if x != y:
                contagens[int(nome[6])] += 1
                if nome in nomes:
                    arq = dados / nome
                    arq.parent.mkdir(parents=True, exist_ok=True)
                    arq.write_bytes(y)
                    diferentes.append(nome)
            else:
                iguais += 1
    exigir(contagens == [0, 63, 16095] and len(diferentes) == 61, 'censo difere da medição')
    print(f'censo AFS: {contagens}; com conversor {len(diferentes)}', flush=True)
    # Cada recusa é individual: não basta parar na primeira falha do lote.
    for numero in RUINS + CAUDAS:
        nome = f'pzs3us1/{numero}.bin'
        texto = rodar([tool, dados, nome], d / f'entrada-{numero}.log', 1 if numero in RUINS else 0)
        if numero in RUINS:
            exigir('27 seções' in texto if numero == '00453' else '2 entradas' in texto, 'recusa por motivo diferente')
        else:
            exigir('(100.0%)' in texto, 'cauda sem cobertura integral')
            b = bytearray((dados / nome).read_bytes())
            n = struct.unpack_from('<I', b)[0]
            fim = struct.unpack_from('<I', b, (n+1)*4)[0]
            b[fim] = 1
            adulterada = d / 'cauda-ruim' / nome
            adulterada.parent.mkdir(parents=True, exist_ok=True)
            adulterada.write_bytes(b)
            rodar([tool, adulterada.parents[1], nome], d / f'cauda-ruim-{numero}.log', 1, contem='cauda depois da tabela')
    bruto = d / 'ptbr-recusada'
    bruto.mkdir()
    rodar([exe, a.mod], d / 'ptbr-console.log', 4, dict(os.environ, TESTE_GAME=str(bruto)), '00453.bin: Opções com 27')
    exigir(not list(bruto.iterdir()), 'recusa deixou saída ou temporário')
    rodar([sys.executable, pc.RAIZ / 'port/x360/tools/convert_iso.py', a.mod, bruto / 'pc.iso',
           '--conv-tool', tool], d / 'ptbr-python.log', 1, contem='Opções com 27')
    exigir(not list(bruto.iterdir()), 'recusa Python deixou saída')
    # Controle artificial: só na cópia privada, nunca é oferecido como reparo do produto.
    controle = d / 'controle.iso'
    shutil.copyfile(a.mod, controle)
    with controle.open('r+b') as g, a.usa.open('rb') as f:
        prefixo = pc.ler(g, 0, 1024*1024)
        registro = prefixo.index(b'PZS3US1.AFS;1') - 33
        afs = struct.unpack_from('<I', prefixo, registro+2)[0]*2048
        for numero in RUINS:
            nome = f'pzs3us1/{numero}.bin'
            pos, capacidade = mod[nome]
            b = pc.ler(f, *usa[nome])
            exigir(len(b) <= capacidade, 'restauro não cabe no controle')
            g.seek(pos)
            g.write(b + bytes(capacidade-len(b)))
            g.seek(afs+8+int(numero)*8+4)
            g.write(struct.pack('<I', len(b)))
    ref = d / 'controle-pc.iso'
    rodar([sys.executable, pc.RAIZ / 'port/x360/tools/convert_iso.py', controle, ref,
           '--conv-tool', tool], d / 'controle-python.log')
    with ref.open('rb') as f:
        m = pc.ler(f, 80, 512)
    exigir(struct.unpack_from('<I', m, 16)[0] == 5 and m[144:155] == b'modificada\0', 'marca v5 não confere')
    for tipo, cmd, env in (
        ('console', [exe, controle], dict(os.environ, TESTE_GAME=str(d / 'controle-console'), BT3_TESTE_PARTE_MIB='128')),
        ('c-pc', [d / 'pc/conversor-bt3', controle, d / 'controle-c-pc', '--parte-mib', '128'], os.environ.copy())):
        pasta = d / f'controle-{tipo}'
        pasta.mkdir()
        rodar(cmd, d / f'controle-{tipo}.log', env=env)
        partes_iguais(pasta, ref)
    # O comparador integral precisa acusar corrupção, não só conferir cabeçalho.
    arquivo = d / 'controle-c-pc/bt3-x360.001'
    with arquivo.open('r+b') as f:
        f.seek(2048); byte = f.read(1); f.seek(2048); f.write(bytes([byte[0]^1]))
    try:
        partes_iguais(arquivo.parent, ref)
    except ValueError as e:
        exigir('partes diferentes' in str(e), 'mutante recusado por outro motivo')
    else:
        raise ValueError('comparador aceitou parte corrompida')
    with arquivo.open('r+b') as f:
        f.seek(2048); f.write(byte)
    print('comparador integral: cópia estragada recusada', flush=True)
    # ISO USA inteira contra a receita da 1.2.0 (def28c86).
    legado = d / 'base'
    legado.mkdir()
    arquivo = subprocess.check_output(['git', 'archive', 'def28c86', 'port/x360/conv', 'port/x360/tools/convert_iso.py'])
    with tarfile.open(fileobj=io.BytesIO(arquivo)) as tar:
        tar.extractall(legado, filter='data')
    fontes = sorted((legado / 'port/x360/conv').glob('*.c'))
    antigo = legado / 'conv_tool'
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-o', str(antigo),
                    *(str(x) for x in fontes if x.name != 'conv_jogo.c')], check=True)
    spec = importlib.util.spec_from_file_location('receita_antiga', legado / 'port/x360/tools/convert_iso.py')
    receita = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(receita)
    game = d / 'usa'
    game.mkdir()
    rodar([exe, a.usa], d / 'usa-console.log', env=dict(os.environ, TESTE_GAME=str(game)))
    # O selo leva o hash das fontes e do conv_tool (variável, como na 1.2.0): a USA do console é igual à da receita
    # da 1.2.0 fora do selo, e o selo tem o formato e os campos dela (compara_usa.py).
    referencia = d / 'usa-120.iso'
    receita.executar(argparse.Namespace(origem=a.usa, saida=referencia, conv_tool=antigo, conferir=False,
                                        dados=None, sem_icones360=False))
    import compara_usa
    compara_usa.comparar(game / 'bt3-x360.iso', referencia)
    partes = d / 'usa-partes'
    partes.mkdir()
    rodar([d / 'pc/conversor-bt3', a.usa, partes, '--parte-mib', '128'], d / 'usa-partes.log')
    partes_iguais(partes, game / 'bt3-x360.iso')
    # Dados crus do controle para os roteiros, separados da árvore somente leitura.
    extracao = d / 'dados-controle'
    with controle.open('rb') as f:
        for nome, regiao in pc.inventario(f).items():
            arq = extracao / nome
            arq.parent.mkdir(parents=True, exist_ok=True)
            arq.write_bytes(pc.ler(f, *regiao))
    for caso, pos, motivo in (
        ('slus', mod['disc/SLUS_216.78'][0], 'SLUS_216.78 ou BIN/DBZP.BIN'),
        ('dbzp', mod['disc/BIN/DBZP.BIN'][0], 'SLUS_216.78 ou BIN/DBZP.BIN'),
        ('afs', afs+8+16, 'AFS inválido')):
        with controle.open('r+b') as f:
            f.seek(pos)
            byte = f.read(4 if caso == "afs" else 1)
            f.seek(pos)
            f.write(bytes([255])*4 if caso == "afs" else bytes([byte[0]^0xff]))
        try:
            falha = d / f'identidade-{caso}'
            falha.mkdir()
            rodar([exe, controle], d / f'identidade-{caso}.log', 1,
                  dict(os.environ, TESTE_GAME=str(falha)), motivo)
            exigir(not list(falha.iterdir()), 'identidade inválida deixou saída')
            try:
                with controle.open('rb') as f:
                    pc.original(f)
            except ValueError:
                print(f'identidade Python {caso}: cópia estragada recusada', flush=True)
            else:
                raise ValueError(f'identidade Python aceitou {caso} estragado')
        finally:
            with controle.open('r+b') as f:
                f.seek(pos)
                f.write(byte)
    (d / 'nativa-ok').write_text('tudo certo\n')
    print('modificadas e partes: tudo certo no host; PT-BR recusada, controle artificial aprovado', flush=True)


def ppc(a):
    d = a.trabalho
    exigir((d / 'nativa-ok').exists(), 'etapa nativa pendente')
    # A ferramenta do selo continua compilada no host; apenas o adaptador vai à PPC.
    # A ligação estática é fornecida pelo pequeno invólucro criado na rodada externa.
    os.environ['CC'] = str(d / 'cc-ppc')
    (d / 'cc-ppc').write_text('#!/bin/sh\nexec powerpc-linux-gnu-gcc -static -fsigned-char "$@"\n')
    (d / 'cc-ppc').chmod(0o755)
    exe = compilar(d / 'ppc')
    bruto = d / 'ptbr-ppc-recusada'
    bruto.mkdir()
    rodar(['qemu-ppc', exe, a.mod], d / 'ptbr-ppc.log', 4,
          dict(os.environ, TESTE_GAME=str(bruto)), '00453.bin: Opções com 27')
    exigir(not list(bruto.iterdir()), 'recusa PPC deixou saída ou temporário')
    game = d / 'controle-ppc'
    game.mkdir()
    rodar(['qemu-ppc', exe, d / 'controle.iso'], d / 'controle-ppc.log',
          env=dict(os.environ, TESTE_GAME=str(game), BT3_TESTE_PARTE_MIB='128'))
    partes_iguais(game, d / 'controle-pc.iso')
    (d / 'ppc-ok').write_text('tudo certo\n')
    print('console no qemu: tudo certo no controle artificial, igualdade integral', flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--usa', type=Path, default=Path('/srv/bt3/dados/iso/bt3.iso'))
    p.add_argument('--mod', type=Path, default=Path('/srv/bt3/dados/iso/ptbr.iso'))
    p.add_argument('--ppc', action='store_true')
    a = p.parse_args()
    ppc(a) if a.ppc else nativa(a)
