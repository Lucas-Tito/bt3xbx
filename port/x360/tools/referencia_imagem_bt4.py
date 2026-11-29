#!/usr/bin/env python3
"""Prepara no PC as larguras para a referência x86 sobre a mesma imagem B14 BE.

Uso: referencia_imagem_bt4.py ISO_ORIGINAL IMAGEM.idx SAIDA
Só para provas sem janela. Não faz parte do pacote de console. Cada entrada
da imagem tem de coincidir com decidir_entrada; os hashes BE e LE vinculam
as larguras aos bytes. Preserva os reparos offline, inclusive animações BPE.
Formato V2: além das larguras 2/4/8, a largura 1 é substituição (os bytes vêm
inline no mapa). As entradas cujas receitas recomprimem conteúdo BE (menus)
voltam inteiras aos bytes originais da ISO, que a troca de bytes não alcança.
"""
import argparse
import array
import hashlib
import json
from pathlib import Path
import re
import struct
import tempfile
import time

import bt4_censo_formatos as censo
import imagem_bt4 as im
from teste_imagem_bt4 import Partes

MAGIA = b'BT4-REF-LE-V2\0\0\0'
RAIZ = Path(__file__).resolve().parents[3]
CAB = struct.Struct('<16sII32sQ')
REG = struct.Struct('<QII32s32s')
TRECHO = struct.Struct('<III')
NUMEROS = re.compile(b'(?:\x02\x80)+|(?:\x04\x80{3})+|(?:\x08\x80{7})+')


def recomprime_be():
    """Formatos cujas receitas recomprimem conteúdo BE, lidos das fontes na hora."""
    menus = (RAIZ/'port/x360/conv/menus_iso.c').read_text(encoding='utf-8')
    conv = (RAIZ/'port/x360/conv/conv.c').read_text(encoding='utf-8')
    funcoes = set()
    for m in re.finditer(r'^[ \t\w\*]+?\b(\w+)\s*\([^;{}/]*\)\s*\{(.*?)^\}', menus, re.M | re.S):
        if 'menu_bt4(' in m.group(2) or 'conteudo(' in m.group(2):
            funcoes.add(m.group(1))
    tabela = re.search(r'sFormatos\[\]\s*=\s*\{(.*?)\n\};', conv, re.S)
    if not tabela:
        raise ValueError('tabela sFormatos não encontrada em conv.c')
    nomes = {nome for nome, fn in re.findall(r'\{\s*"([^"]+)"\s*,\s*(\w+)\s*\}', tabela.group(1)) if fn in funcoes}
    if not nomes or 'bt4_menu_boot' not in nomes:
        raise ValueError(f'conjunto RECOMPRIME_BE inválido: {sorted(nomes)}')
    return nomes


def projetar(dados, marcas):
    """Só desfaz a ordem dos números; os bytes já preparados ficam no lugar."""
    if len(dados) != len(marcas):
        raise ValueError('tamanho das marcas')
    saida = bytearray(dados)
    trechos = bytearray()
    anterior = 0
    for m in NUMEROS.finditer(marcas):
        if marcas[anterior:m.start()].strip(b'\x01'):
            raise ValueError('marcas sem largura ou continuação inválida')
        w = marcas[m.start()]
        n = (m.end()-m.start())//w
        a = array.array({2:'H', 4:'I', 8:'Q'}[w])
        if a.itemsize != w:
            raise ValueError('largura do array do host')
        a.frombytes(dados[m.start():m.end()])
        a.byteswap()
        saida[m.start():m.end()] = a.tobytes()
        trechos.extend(TRECHO.pack(m.start(), n, w))
        anterior = m.end()
    if marcas[anterior:].strip(b'\x01'):
        raise ValueError('marcas finais inválidas')
    return bytes(saida), bytes(trechos)


def substituir(convertido, marcas, original):
    """Projeção mais trechos de largura 1 que devolvem os bytes originais.

    Elegíveis a substituição: as marcas 0x01 e os trechos de número cuja projeção difere do original (o tamanho
    comprimido do contêiner BPE é número marcado, que a receita regrava ao recomprimir); esses trechos de número
    são descartados. Só as sub-corridas que diferem; lacunas iguais de até 12 bytes se juntam (um trecho custa 12),
    sempre dentro de uma corrida elegível. Fora delas, o resultado tem de ser o original.

    Devolve (final, trechos, quantidade de trechos, trechos de substituição, bytes substituídos, números trocados).
    """
    proj, bruto = projetar(convertido, marcas)
    base = bytearray(proj)
    elegivel = bytearray(m == 1 for m in marcas)
    lista = []
    trocados = 0
    for a, c, w in TRECHO.iter_unpack(bruto):
        fim = a+c*w
        if proj[a:fim] == original[a:fim]:
            lista.append((a, c, w, None))
        else:
            base[a:fim] = convertido[a:fim]
            elegivel[a:fim] = b'\x01'*(fim-a)
            trocados += 1
    subs = []
    for m in re.finditer(rb'\x01+', bytes(elegivel)):
        i, fim = m.start(), m.end()
        ini = ultimo = None
        while i < fim:
            if base[i] != original[i]:
                ini = i if ini is None else ini
                ultimo = i
            elif ini is not None and i - ultimo > 12:
                subs.append((ini, ultimo+1)); ini = None
            i += 1
        if ini is not None:
            subs.append((ini, ultimo+1))
    final = bytearray(base)
    for a, b in subs:
        final[a:b] = original[a:b]
        lista.append((a, b-a, 1, original[a:b]))
    if bytes(final) != original:
        raise ValueError('resultado difere do original fora dos trechos substituíveis')
    lista.sort(key=lambda t: t[0])
    saida = bytearray()
    for a, b, c, blob in lista:
        saida.extend(TRECHO.pack(a, b, c))
        if blob is not None:
            saida.extend(blob)
    return bytes(final), bytes(saida), len(lista), len(subs), sum(b-a for a, b in subs), trocados


class Captura(censo.Conversor):
    def converter(self, bruto, formato, rel):
        saida, marcas = super().converter(bruto, formato, rel)
        self.ultima = rel, saida, marcas
        return saida, marcas


def construir(iso, idx, saida):
    if saida.exists() or Path(str(saida)+'.tmp').exists():
        raise ValueError('saída ou temporário já existe')
    imagem = Partes(idx)
    origem = im.Origem(iso)
    temp = Path(str(saida)+'.tmp')
    t0 = time.monotonic()
    try:
        rodape = imagem.ler(imagem.total-2048, 2048)
        versao, flags = struct.unpack_from('<II', rodape, 16)
        if rodape[:16] != im.MAGIA or versao != 1 or flags not in (0, 2, im.FLAG_MODIFICADA):
            raise ValueError('referência exige imagem inteira v1, release, teste ou modificada')
        manifesto = None
        if flags & im.FLAG_MODIFICADA:
            # A modificada (conversor global, etapa 2b): o manifesto, quinto arquivo da cauda, diz o estado de cada
            # entrada. LEGADO_BE confere com a receita registrada sobre o nome da base; CRU_LE e OPACO ficam crus e a
            # x86 os lê sem troca (a PPC converte o CRU_LE na abertura).
            desloc, tam = struct.unpack_from('<QI', rodape, 64+80*4+32)
            _, _, regs = im.ler_manifesto(imagem.ler(desloc, tam))
            manifesto = {(r['volume'], r['indice']): r for r in regs}
        disco = im.Iso9660(origem)
        # A modificada pode ter outras tabelas de tamanhos no DBZ4 (frente D): as posições são as da ISO de origem.
        im.identificar_revisao(disco, tamanhos_livres=bool(flags & im.FLAG_MODIFICADA))
        volumes = im.Volumes(disco, disco.ler_arquivo('/BIN/DBZ4.BIN'))

        def ler(rel):
            p, n = volumes.entrada(rel)
            return origem.ler(p, n)

        fim = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
        total = sum(censo.CONTAGENS)
        conjunto = recomprime_be()
        com_subs = trechos_subs = bytes_subs = numeros_trocados = 0
        saida.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='bt4-ref-', dir=saida.parent) as d:
            lib = Path(d)/'conv.so'
            censo.construir(lib)
            cv = Captura(lib)
            with temp.open('x+b') as f:
                f.truncate(CAB.size+total*REG.size)
                f.seek(0, 2)
                registros = bytearray()
                feitos = corridas = 0
                for v, count in enumerate(censo.CONTAGENS):
                    for i in range(count):
                        rel = f'pzs4us{v}/{i:05d}.bin'
                        cv.ultima = None
                        reg = manifesto[(v, i)] if manifesto is not None else None
                        if reg is not None and reg['estado'] != im.LEGADO_BE:
                            _formato, estado, convertido = None, 'cru', ler(rel)
                        elif reg is not None:
                            bv, bi = reg['base']
                            base_rel = f'pzs4us{bv}/{bi:05d}.bin'
                            _formato, estado = reg['receita'], 'convertido'
                            convertido, _ = cv.converter(ler(rel), reg['receita'], base_rel)
                            if cv.ultima is None or cv.ultima[1] != convertido:
                                raise ValueError(f'{rel}: marcas não são da conversão registrada')
                            rel_icones = base_rel
                        else:
                            _formato, estado, motivo, convertido = censo.decidir_entrada(ler, v, i, fim, cv, teste=bool(flags & 2))
                            rel_icones = rel
                        if estado not in ('convertido', 'teste', 'cru', 'vazio'):
                            raise ValueError(f'{rel}: {estado}: {motivo}')
                        p, n = volumes.entrada(rel)
                        if estado in ('cru', 'vazio'):
                            marcas = b'\x01'*n
                        else:
                            if cv.ultima is None or cv.ultima[2] is None or (reg is None and cv.ultima[:2] != (rel, convertido)):
                                raise ValueError(f'{rel}: marcas não são da decisão final')
                            marcas = cv.ultima[2]
                            # a mesma troca dos ícones do Xbox que a imagem faz (imagem_bt4.trocar_icones): pixels e
                            # paleta são bytes, então a projeção LE os leva iguais e a x86 vê os mesmos ícones da PPC
                            convertido = im.trocar_icones(cv, rel_icones, convertido)
                        if imagem.ler(p, n) != convertido:
                            raise ValueError(f'{rel}: bytes da imagem diferem da decisão no PC')
                        if _formato in conjunto and estado in ('convertido', 'teste'):
                            try:
                                le, trechos, qtd, ns, bs, nt = substituir(convertido, marcas, ler(rel))
                            except ValueError as erro:
                                raise ValueError(f'{rel}: {erro}')
                            com_subs += bool(ns)
                            trechos_subs += ns
                            bytes_subs += bs
                            numeros_trocados += nt
                        else:
                            le, trechos = projetar(convertido, marcas)
                            qtd = len(trechos)//TRECHO.size
                        registros.extend(REG.pack(f.tell(), n, qtd,
                                                  hashlib.sha256(convertido).digest(), hashlib.sha256(le).digest()))
                        f.write(trechos)
                        corridas += qtd
                        feitos += 1
                        if feitos % 10000 == 0:
                            print(f'referência: {feitos}/{total} entradas ({time.monotonic()-t0:.0f} s)', flush=True)
                tamanho = f.tell()
                f.seek(0)
                f.write(CAB.pack(MAGIA, 2, total, hashlib.sha256(rodape).digest(), tamanho))
                f.write(registros)
        temp.rename(saida)
        resumo = dict(entradas=feitos, trechos=corridas, bytes=tamanho, flags=flags,
                      entradas_com_substituicao=com_subs, trechos_substituicao=trechos_subs,
                      bytes_substituidos=bytes_subs, numeros_trocados_por_substituicao=numeros_trocados, recomprime_be=sorted(conjunto),
                      sha256=hashlib.sha256(saida.read_bytes()).hexdigest())
        saida.with_suffix(saida.suffix+'.json').write_text(json.dumps(resumo, indent=2)+'\n')
        print('Referência PC: tudo certo; '+json.dumps(resumo), flush=True)
    finally:
        imagem.fechar()
        origem.fechar()
        temp.unlink(missing_ok=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso', type=Path)
    p.add_argument('imagem', type=Path)
    p.add_argument('saida', type=Path)
    a = p.parse_args()
    construir(a.iso, a.imagem, a.saida)
