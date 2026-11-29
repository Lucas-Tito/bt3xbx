#!/usr/bin/env python3
"""Provas de pacote, aviso cumulativo e 29 mil soltos. Dados privados fora do git.

preparar compila sondas x86/PPC e gera dados; provar executa uma arquitetura.
A PPC deve ser chamada pelo ~/vez.sh. conferir é um auditor independente,
que também precisa recusar a cópia adulterada nos negativos.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import time
import convert_iso as iso

RAIZ = iso.RAIZ
CAB, REG = 160, 288


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


def executar(cmd, log, codigo=0):
    inicio = time.monotonic()
    r = subprocess.run(list(map(str, cmd)), capture_output=True, text=True)
    log.write_text(r.stdout+r.stderr)
    exigir(r.returncode == codigo, f'{log}: saída {r.returncode}, esperada {codigo}: {r.stderr[-600:]}')
    return r.stdout+r.stderr, time.monotonic()-inicio


def identidade(e):
    b=bytearray(e[:240]);b[136:144]=bytes(8)
    return hashlib.sha256(b).digest()


def conferir(pasta, origens=None, referencia=None):
    b = bytearray((pasta/'bt3-mods.idx').read_bytes())
    exigir(b[:16] == b'BT3-MODS-PACOTE\0', 'assinatura do pacote')
    versao, reg, n, partes, limite, receita = struct.unpack_from('<6I', b, 16)
    total = struct.unpack_from('<Q', b, 40)[0]
    h = bytes(b[112:144]); b[112:144] = bytes(32)
    exigir(versao == receita == 1 and reg == REG and len(b) == CAB+n*REG, 'layout do índice')
    exigir(hashlib.sha256(b).digest() == h, 'hash do índice')
    exigir(0 < partes <= 32 and limite <= 0xfff00000, 'partes fora do limite FATX')
    dados = b''.join((pasta/f'bt3-mods.{i:03}').read_bytes() for i in range(partes))
    exigir(len(dados) == total, 'tamanho das partes')
    pos = 0
    for i in range(n):
        e = b[CAB+i*REG:CAB+(i+1)*REG]
        nome = e[:128].split(b'\0')[0].decode()
        inicio, tam, estado = struct.unpack_from('<QII', e, 136)
        exigir(inicio == pos and inicio+tam <= total, 'limites da entrada')
        saida = dados[inicio:inicio+tam]
        exigir(identidade(e) == e[240:272], 'identidade da entrada')
        exigir(hashlib.sha256(saida).digest() == e[176:208], 'hash do conteúdo')
        if origens:
            origem = (origens/nome).read_bytes()
            exigir(hashlib.sha256(origem).digest() == e[208:240], 'hash da origem')
            ref = referencia/nome if estado == 1 else origens/nome
            exigir(saida == ref.read_bytes(), 'receita diferente da referência independente')
        pos += tam
    exigir(pos == total, 'sobra no payload')
    print('auditor independente: tudo certo', flush=True)


def preparar(a):
    d = a.trabalho
    d.mkdir(parents=True, exist_ok=True)
    fontes = [str(p) for p in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if p.name not in ('conv_tool.c', 'conv_jogo.c')]
    for nome, cc, flags in [('x86', 'gcc', ['-m32', '-isystem', '/usr/include/x86_64-linux-gnu']), ('ppc', 'powerpc-linux-gnu-gcc', ['-static', '-fsigned-char'])]:
        subprocess.run([cc, *flags, '-D_GNU_SOURCE', '-D_FILE_OFFSET_BITS=64', '-std=gnu89', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-Wdeclaration-after-statement', '-Iport/x360/conv',
                        'port/x360/headless/teste_mods.c', *fontes, '-o', str(d/f'sonda-{nome}')], check=True)
        subprocess.run([cc, *flags, '-D_GNU_SOURCE', '-D_FILE_OFFSET_BITS=64', '-std=gnu89', '-O2', '-Wall', '-Wextra', '-Werror',
                        '-Wno-stringop-truncation', '-Iport/x360/conv', '-Iport/x360/src',
                        '-Iport/x360/src/som/teste/xtl', 'port/x360/headless/teste_mods_iso.c',
                        'port/x360/src/iso360.c', 'port/x360/src/hibrido_carga.c', *fontes,
                        '-Wl,--wrap=Conv_Arquivo', '-lpthread', '-o', str(d/f'leitor-{nome}')], check=True)
    for nome in ('origens', 'referencia', 'soltos', 'vazio'):
        (d/nome).mkdir(exist_ok=True)
    arquivos = ['pzs3us1/00004.bin', 'pzs3us1/00453.bin', 'pzs3us2/00000.bin']
    with a.iso.open('rb') as f:
        entradas = iso.inventario(f)
        for nome in arquivos:
            p=d/'origens'/nome; p.parent.mkdir(exist_ok=True, parents=True)
            p.write_bytes(iso.ler(f, *entradas[nome]))
        f.seek(entradas['pzs3us2/00000.bin'][0]); amostra=f.read(64)
    # A referência anterior ao trabalho não compartilha as novas funções do pacote.
    executar([a.base_tool, '--icones360', '--saida', d/'referencia', d/'origens', *arquivos[:2]], d/'receita-base.log')
    executar([a.tool, '--mods', a.iso, d/'origens', d/'pacote'], d/'geracao-tool.log')
    executar([a.pc, '--mods', a.iso, d/'origens', d/'pacote-pc'], d/'geracao-pc.log')
    for p in (d/'pacote').iterdir():
        exigir(p.read_bytes() == (d/'pacote-pc'/p.name).read_bytes(), 'PC e conv_tool diferentes')
    conferir(d/'pacote', d/'origens', d/'referencia')
    executar([d/'sonda-x86', 'gerar', a.iso, d/'origens', d/'partes', '65536'], d/'geracao-partes.log')
    conferir(d/'partes', d/'origens', d/'referencia')
    # 24 mil arquivos numa pasta, 29 mil no conjunto, apenas 64 bytes reais por entrada.
    for i in range(29000):
        nome = (f'pzs3us2/{i:05}.bin' if i < 24000 else
                f'pzs3us1/{i-24000:05}.bin' if i < 27399 else f'disc/DATA/T{i-27399:04}.DAT')
        p = d/'soltos'/nome; p.parent.mkdir(parents=True, exist_ok=True); p.write_bytes(amostra)
    from teste_iso_avisos import imagem
    imagem(d/'sintetica.iso')
    (d/'preparado').write_text('tudo certo\n')
    print('preparo: tudo certo', flush=True)


def provar(a):
    d = a.trabalho
    exigir((d/'preparado').is_file(), 'preparo ausente')
    prefixo = ['qemu-ppc'] if a.arquitetura == 'ppc' else []
    exe = d/f'sonda-{a.arquitetura}'
    saida = d/('prova-'+a.arquitetura); saida.mkdir()
    tabela = []
    def caso(nome, mods, saves, aviso, confirmar=True, outra=False, codigo=0):
        saves.mkdir(exist_ok=True)
        texto, seg = executar([*prefixo, exe, mods, saves, 'outra' if outra else 'usa',
                              'confirmar' if confirmar else 'ler'], saida/(nome+'.log'), codigo)
        if not codigo:
            exigir(f'avisos: {aviso}' in texto and 'tudo certo' in texto,
                   f'{nome}: aviso diferente: {texto}')
        tabela.append([nome, codigo, round(seg, 3)])
        print(f'{nome}: código {codigo}, {seg:.3f} s', flush=True)
        return texto
    vazio = saida/'saves-vazio'
    texto = caso('sem-mods', d/'vazio', vazio, 0)
    exigir('mods: nenhum' in texto and not list(vazio.iterdir()), 'controle escreveu registro ou marca incorreta')
    s=saida/'saves-pacote'
    caso('pacote-sem-confirmar', d/'pacote', s, 1, False)
    exigir(not list(s.iterdir()), 'persistiu antes de A')
    caso('pacote-primeiro', d/'pacote', s, 1)
    caso('pacote-segundo', d/'pacote', s, 0)
    # Acrescentar uma entrada preserva as identidades anteriores, e deve avisar só uma vez.
    novo = saida/'pacote-novo'; shutil.copytree(d/'pacote', novo)
    b = bytearray((novo/'bt3-mods.idx').read_bytes()); e = bytearray(REG)
    nome = b'pzs3us2/00001.bin'; e[:len(nome)] = nome
    payload = b'novo mod'; pos = struct.unpack_from('<Q', b, 40)[0]
    struct.pack_into('<IIQII', e, 128, 2, 1, pos, len(payload), 3)
    e[176:208] = e[208:240] = hashlib.sha256(payload).digest()
    e[240:272] = identidade(e); b.extend(e)
    struct.pack_into('<I', b, 24, 4); struct.pack_into('<Q', b, 40, pos+len(payload))
    b[112:144] = bytes(32); b[112:144] = hashlib.sha256(b).digest()
    (novo/'bt3-mods.idx').write_bytes(b)
    with (novo/'bt3-mods.000').open('ab') as f:f.write(payload)
    caso('pacote-novo', novo, s, 1)
    caso('pacote-novo-segundo', novo, s, 0)
    caso('pacote-removido', d/'pacote', s, 0)
    removido=saida/'pacote-sem-primeiro';shutil.copytree(d/'pacote', removido)
    b=bytearray((removido/'bt3-mods.idx').read_bytes())
    tam=struct.unpack_from('<I',b,CAB+144)[0]
    del b[CAB:CAB+REG]
    for at in range(CAB,len(b),REG):
        pos=struct.unpack_from('<Q',b,at+136)[0];struct.pack_into('<Q',b,at+136,pos-tam)
    struct.pack_into('<I',b,24,2);struct.pack_into('<Q',b,40,len((removido/'bt3-mods.000').read_bytes())-tam)
    b[112:144]=bytes(32);b[112:144]=hashlib.sha256(b).digest()
    (removido/'bt3-mods.idx').write_bytes(b)
    p=removido/'bt3-mods.000';p.write_bytes(p.read_bytes()[tam:])
    caso('pacote-remove-primeiro-e-desloca', removido, s, 0)
    caso('pacote-reposto', novo, s, 0)
    caso('partes', d/'partes', saida/'saves-partes', 1)
    caso('outra-base', d/'pacote', s, None, codigo=1, outra=True)
    ruim=saida/'ruim';shutil.copytree(d/'pacote', ruim)
    p=ruim/'bt3-mods.000'; original=p.read_bytes(); b=bytearray(original);b[3]^=1;p.write_bytes(b)
    caso('adulterado', ruim, s, None, codigo=3)
    try:
        conferir(ruim)
    except ValueError as e:
        exigir('hash do conteúdo' in str(e), 'auditor falhou por outro motivo')
        print('auditor independente visto falhando: hash do conteúdo', flush=True)
    else:
        raise ValueError('auditor aceitou conteúdo adulterado')
    p.write_bytes(original)
    p=ruim/'bt3-mods.idx'; original=p.read_bytes();p.write_bytes(original[:-1])
    caso('indice-truncado', ruim, s, None, codigo=1)
    p.write_bytes(original)
    for nome, offset, valor in [('catalogo',80,1),('receita',36,2),('estado',CAB+148,2),('base-adulterada',48,1)]:
        b=bytearray(original);b[offset]^=valor
        b[112:144]=bytes(32);b[112:144]=hashlib.sha256(b).digest();p.write_bytes(b)
        caso(nome,ruim,s,None,codigo=1)
    p.write_bytes(original)
    r=s/'mods-vistos.bin';b=bytearray(r.read_bytes());b[-1]^=1;r.write_bytes(b)
    caso('registro-corrompido', d/'pacote', s, 1)
    caso('registro-recuperado', d/'pacote', s, 0)
    soltos=saida/'saves-soltos'
    caso('soltos-primeiro-29000', d/'soltos', soltos, 2)
    caso('soltos-segundo-29000', d/'soltos', soltos, 0)
    # Adição/remoção privadas de cada arquitetura, sem tocar na origem de outra rodada.
    pequeno=saida/'pequeno';pequeno.mkdir();(pequeno/'disc').mkdir();(pequeno/'disc/DATA').mkdir()
    arquivo=pequeno/'disc/DATA/NOVO.DAT';arquivo.write_bytes(b'novo')
    caso('soltos-novo', pequeno, soltos, 2)
    arquivo.unlink();caso('soltos-removido', pequeno, soltos, 0)
    arquivo.write_bytes(b'novo');caso('soltos-reposto', pequeno, soltos, 0)
    arquivo.write_bytes(b'outro tamanho');caso('soltos-novo-tamanho', pequeno, soltos, 2)
    misto=saida/'misto';shutil.copytree(d/'pacote', misto);(misto/'disc').mkdir();(misto/'disc/DATA').mkdir()
    (misto/'disc/DATA/NOVO.DAT').write_bytes(b'novo')
    caso('coexistencia', misto, saida/'saves-misto', 3)
    env = os.environ.copy()
    env['BT3_ISO'] = str(d/'sintetica.iso')
    env['TESTE_GAME'] = str(d)
    r = subprocess.run([*prefixo, str(d/f'leitor-{a.arquitetura}'), str(d/'pacote'),
                        str(d/'referencia'), str(d/'origens')], env=env, capture_output=True, text=True)
    (saida/'leitor-real.log').write_text(r.stdout+r.stderr)
    exigir(r.returncode == 0 and 'tudo certo' in r.stdout, f'leitor real: {r.returncode}: {r.stderr}')
    tabela.append(['leitor-real', 0, None])
    # Hash conhecido e OPACO precisam falhar na abertura, antes de devolver o handle.
    for i in (0,2):
        b=(d/'pacote/bt3-mods.idx').read_bytes();e=b[CAB+i*REG:CAB+(i+1)*REG]
        nome=e[:128].split(b'\0')[0].decode();at=struct.unpack_from('<Q',e,136)[0]
        payload=ruim/'bt3-mods.000';original=payload.read_bytes()
        adulterado=bytearray(original);adulterado[at+3]^=1;payload.write_bytes(adulterado)
        r=subprocess.run([*prefixo,str(d/f'leitor-{a.arquitetura}'),str(ruim),
                          str(d/'referencia'),str(d/'origens'),nome],env=env,capture_output=True,text=True)
        (saida/f'leitor-adulterado-{i}.log').write_text(r.stdout+r.stderr)
        exigir(r.returncode==9 and f'mods: falha de integridade na abertura: {nome}' in r.stderr
               and 'FALHA: leitor abortou' in r.stderr and 'entregou handle' not in r.stderr,
               f'leitor entregou conteúdo adulterado ou não identificou o arquivo: {r.returncode}: {r.stderr}')
        tabela.append([f'leitor-adulterado-{i}',r.returncode,None])
        payload.write_bytes(original)
        print(f'leitor real recusou na abertura: {nome}',flush=True)
    (saida/'tabela.json').write_text(json.dumps(tabela, indent=2)+'\n')
    print('mods-caminho: tudo certo', flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('acao', choices=['preparar', 'provar', 'conferir'])
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--arquitetura', choices=['x86','ppc'], default='x86')
    p.add_argument('--iso', type=Path, default=Path('/srv/bt3/dados/iso/bt3.iso'))
    p.add_argument('--tool', type=Path)
    p.add_argument('--pc', type=Path)
    p.add_argument('--base-tool', type=Path, default=Path('/home/codex/convpiloto/final-r1/pc/selo/conv_tool'))
    a = p.parse_args()
    try:
        {'preparar': preparar, 'provar': provar, 'conferir': lambda a: conferir(a.trabalho)}[a.acao](a)
    except (ValueError, subprocess.SubprocessError) as e:
        raise SystemExit(f'FALHA: {e}')
