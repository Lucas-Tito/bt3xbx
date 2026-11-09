#!/usr/bin/env python3
"""Prepara no PC as larguras para a referência x86 sobre a mesma imagem B14 BE.

Uso: referencia_imagem_bt4.py ISO_ORIGINAL IMAGEM.idx SAIDA
Só para provas sem janela. Não faz parte do pacote de console. Cada entrada
da imagem tem de coincidir com decidir_entrada; os hashes BE e LE vinculam
as larguras aos bytes. Preserva os reparos offline, inclusive animações BPE.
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

MAGIA = b'BT4-REF-LE-V1\0\0\0'
CAB = struct.Struct('<16sII32sQ')
REG = struct.Struct('<QII32s32s')
TRECHO = struct.Struct('<III')
NUMEROS = re.compile(b'(?:\x02\x80)+|(?:\x04\x80{3})+|(?:\x08\x80{7})+')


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
        if rodape[:16] != im.MAGIA or versao != 1 or flags not in (0, 2):
            raise ValueError('referência exige imagem inteira v1, release ou teste')
        disco = im.Iso9660(origem)
        im.identificar_revisao(disco)
        volumes = im.Volumes(disco, disco.ler_arquivo('/BIN/DBZ4.BIN'))

        def ler(rel):
            p, n = volumes.entrada(rel)
            return origem.ler(p, n)

        fim = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
        total = sum(censo.CONTAGENS)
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
                        _, estado, motivo, convertido = censo.decidir_entrada(ler, v, i, fim, cv, teste=bool(flags & 2))
                        if estado not in ('convertido', 'teste', 'cru', 'vazio'):
                            raise ValueError(f'{rel}: {estado}: {motivo}')
                        p, n = volumes.entrada(rel)
                        if imagem.ler(p, n) != convertido:
                            raise ValueError(f'{rel}: bytes da imagem diferem da decisão no PC')
                        if estado in ('cru', 'vazio'):
                            marcas = b'\x01'*n
                        else:
                            if cv.ultima is None or cv.ultima[:2] != (rel, convertido):
                                raise ValueError(f'{rel}: marcas não são da decisão final')
                            marcas = cv.ultima[2]
                        le, trechos = projetar(convertido, marcas)
                        registros.extend(REG.pack(f.tell(), n, len(trechos)//TRECHO.size,
                                                  hashlib.sha256(convertido).digest(), hashlib.sha256(le).digest()))
                        f.write(trechos)
                        corridas += len(trechos)//TRECHO.size
                        feitos += 1
                        if feitos % 10000 == 0:
                            print(f'referência: {feitos}/{total} entradas ({time.monotonic()-t0:.0f} s)', flush=True)
                tamanho = f.tell()
                f.seek(0)
                f.write(CAB.pack(MAGIA, 1, total, hashlib.sha256(rodape).digest(), tamanho))
                f.write(registros)
        temp.rename(saida)
        resumo = dict(entradas=feitos, trechos=corridas, bytes=tamanho, flags=flags,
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
