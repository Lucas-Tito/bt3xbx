#!/usr/bin/env python3
"""Referências exatas dos contêineres CRU_LE, pela sequência independente x86r.

O conteúdo expandido conserva as marcas tipadas anteriores. No contêiner cru,
só o índice e os cabeçalhos BPE já consumidos ficam nativos. O fluxo comprimido
permanece idêntico à origem. Nenhum byte PPC escolhe a referência esperada.
"""
import argparse
import hashlib
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile


VERSAO = 2  # o manifesto da decisão por hash (hibrido.h, HB_VERSAO)


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


def entradas(caminho):
    dados = caminho.read_bytes()
    exigir(len(dados) >= 160+512, 'manifesto truncado')
    b, rodape = dados[:-512], dados[-512:]
    exigir(rodape[:16] == b'BT3HIB-PILOTO'.ljust(16, b'\0') and
           struct.unpack_from('<II', rodape, 16) == (VERSAO, 512), 'rodapé inválido')
    exigir(struct.unpack_from('<I', rodape, 40)[0] == len(b) and
           hashlib.sha256(b).digest() == rodape[48:80], 'hash do manifesto inválido')
    exigir(b[:16] == b'BT3HIB-SEMANTICO'.ljust(16, b'\0') and
           struct.unpack_from('<II', b, 16) == (VERSAO, 112), 'esquema inválido')
    n, perfil = struct.unpack_from('<II', b, 24)
    exigir(perfil == 1 and len(b) == 160+n*112, 'perfil ou contagem inválida')
    out = {}
    for k in range(n):
        e = b[160+k*112:160+(k+1)*112]
        p, i, _, tam, estado = struct.unpack_from('<IIQII', e)
        nome = f'pzs3us{p}/{i:05d}.bin'
        exigir(nome not in out and estado in (1, 2, 3), 'entrada duplicada ou estado inválido')
        tipo = e[24:48].split(b'\0')[0].decode('ascii')
        out[nome] = (tam, estado, tipo, e[80:112], e[48:80])
    return out


def referencia(original, tipo, cabecalhos):
    """Contrato independente do materializador C: LE na origem, nativo na PPC."""
    esperado = bytearray(original)
    marcas = bytearray([1])*len(original)

    def palavra(pos):
        exigir(pos % 4 == 0 and 0 <= pos <= len(original)-4, 'palavra fora do arquivo')
        esperado[pos:pos+4] = original[pos:pos+4][::-1]
        marcas[pos:pos+4] = b'\4\0\0\0'

    inicio = 0
    if tipo == 'menu_pacote':
        exigir(len(original) >= 8, 'índice truncado')
        inicio = struct.unpack_from('<I', original, 4)[0]
        exigir(8 <= inicio <= len(original) and inicio % 4 == 0, 'índice inválido')
        for pos in range(0, inicio, 4):
            palavra(pos)
    else:
        exigir(tipo == 'menu_bpe', 'família fora do contrato de contêiner')
    for pos, tamanho in cabecalhos.items():
        exigir(pos >= inicio and pos+8 <= len(original), 'BPE fora do contêiner')
        bruto, pack = struct.unpack_from('<II', original, pos)
        exigir(bruto == tamanho and 0 < bruto <= 0x900000 and pack <= len(original)-pos-8,
               'BPE diferente da sequência x86r')
        palavra(pos)
        palavra(pos+4)
    return bytes(esperado), bytes(marcas)


def referencia_legada(original, nome, sha, conversor):
    """Reproduz a receita e a arte do 360 sem ler a instalação nem a PPC."""
    exigir(conversor is not None, 'receita legada exige o conversor independente')
    with tempfile.TemporaryDirectory(prefix='bt3-referencia-legada-',
                                     dir=conversor.resolve().parent) as tmp:
        d = Path(tmp)
        origem = d/'origem'/nome
        origem.parent.mkdir(parents=True)
        origem.write_bytes(original)
        q = subprocess.run([str(conversor.resolve()), '--icones360', '--saida', str(d/'saida'),
                            str(d/'origem'), nome], capture_output=True, text=True)
        exigir(q.returncode == 0, 'receita legada recusou a referência: '+q.stdout+q.stderr)
        arquivo = d/'saida'/nome
        exigir(arquivo.is_file(), 'receita legada não publicou referência')
        esperado = arquivo.read_bytes()
    exigir(len(esperado) == len(original) and hashlib.sha256(esperado).digest() == sha,
           'receita legada diverge do hash armazenado no manifesto')
    return esperado


def preparar(marcas, manifesto, cargas, vblank, saida, conversor=None):
    exigir(marcas.resolve() != saida.resolve(), 'saída deve preservar as marcas originais')
    registro = entradas(manifesto)
    atuais, anterior, eventos = {}, -1, 0
    for linha in cargas.read_text().splitlines():
        tipo, vb, nome, ofs, tam = linha.split('\t')
        vb, ofs, tam = int(vb), int(ofs), int(tam)
        exigir(vb >= anterior and ofs >= 0 and tam >= 0 and tipo in ('arquivo', 'bpe'),
               'sequência de cargas inválida')
        anterior = vb
        if vb > vblank:
            continue
        eventos += 1
        if tipo == 'arquivo':
            if nome in registro and registro[nome][1:3] in (
                    (2, 'menu_pacote'), (2, 'menu_bpe'), (1, 'comum4')):
                exigir(ofs == 0 and tam == registro[nome][0], 'carga parcial do contêiner')
                atuais[nome] = {}
        else:
            m = re.fullmatch(r'(pzs3us\d+/\d+\.bin)@0x([0-9a-fA-F]+)#bpe', nome)
            exigir(m is not None, 'origem BPE ausente')
            pai, pos = m[1], int(m[2], 16)
            if pai in atuais:
                exigir(pos not in atuais[pai] or atuais[pai][pos] == tam, 'BPE mudou de tamanho')
                atuais[pai][pos] = tam
    exigir(eventos > 0, 'sequência vazia até o ponto de memória')
    shutil.copytree(marcas, saida, dirs_exist_ok=True)
    alterados = 0
    for nome, cabecalhos in atuais.items():
        base = saida/nome.replace('/', '_')
        orig = Path(str(base)+'.orig')
        exigir(orig.is_file(), 'sem referência original: '+nome)
        original = orig.read_bytes()
        tam, estado, tipo, sha, armazenado = registro[nome]
        exigir(len(original) == tam and hashlib.sha256(original).digest() == sha,
               'origem das marcas diverge do manifesto: '+nome)
        if estado == 1:
            # Só LEGADO_BE recebe os ícones da receita. CRU_LE conserva a arte
            # da origem, inclusive quando o mesmo formato estiver modificado.
            esperado = referencia_legada(original, nome, armazenado, conversor)
            m = Path(str(base)+'.marcas').read_bytes()
            exigir(len(m) == tam, 'marcas legadas truncadas')
        else:
            esperado, m = referencia(original, tipo, cabecalhos)
        Path(str(base)+'.convertido').write_bytes(esperado)
        Path(str(base)+'.marcas').write_bytes(m)
        alterados += 1
    exigir(alterados > 0, 'nenhum contêiner cru conferido')
    print(f'referências híbridas: {alterados} arquivos, vblank {vblank}, sem consultar a PPC')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('marcas', type=Path)
    p.add_argument('manifesto', type=Path)
    p.add_argument('cargas', type=Path)
    p.add_argument('vblank', type=int)
    p.add_argument('saida', type=Path)
    p.add_argument('--conversor', type=Path)
    a = p.parse_args()
    preparar(a.marcas, a.manifesto, a.cargas, a.vblank, a.saida, a.conversor)
