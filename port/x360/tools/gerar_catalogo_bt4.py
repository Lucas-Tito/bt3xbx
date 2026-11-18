#!/usr/bin/env python3
"""Gera o catálogo do BT4 B14 Rev2 (blob BT3CAT do catalogo.h) a partir da ISO base, sem escrever nela.

Uma linha por entrada que a imagem normal converte (estado `convertido` do imagem_bt4.py): volume, índice, tamanho,
o formato da posição (bt4_censo_formatos.receita), a receita que a imagem usou nesses bytes e o SHA256 dos bytes da
ISO. Só identidades: nenhum byte do jogo. A saída não vai para o repositório (cerca de 6 MB). Etapa 2b: o pacote do
conversor de PC leva o blob como tools/port/build/catalogo-bt4.cat (pacote_pc.catalogo_bt4, a partir de
port/build/catalogo-bt4.cat de quem monta); o imagem_bt4.py só aceita o do SHA256 fixado nele (CATALOGO_SHA256), e
esta ferramenta diz se o gerado é ele.

Uso: gerar_catalogo_bt4.py ISO SAIDA.cat [--conversor conv.so]
     gerar_catalogo_bt4.py ISO BLOB.cat --conferir   (relê a ISO, carrega o blob pelo catalogo.c e decide cada entrada)
"""
import argparse
import hashlib
from pathlib import Path
import struct
import sys
import tempfile

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402
import imagem_bt4  # noqa: E402


def gerar(iso_caminho, saida, conversor=None):
    origem = imagem_bt4.Origem(Path(iso_caminho))
    try:
        iso = imagem_bt4.Iso9660(origem)
        blobs = imagem_bt4.identificar_revisao(iso)
        volumes = imagem_bt4.Volumes(iso, blobs['BIN/DBZ4.BIN'])

        def ler(rel):
            pos, n = volumes.entrada(rel)
            return origem.ler(pos, n)

        fim_modelos = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
        with tempfile.TemporaryDirectory(prefix='catalogo-bt4-') as tmp:
            lib = Path(conversor) if conversor else Path(tmp) / 'conv.so'
            if not conversor:
                censo.construir(lib)
            conv = censo.Conversor(lib)
            registros, nomes, estados = [], {}, {}
            for volume, n in enumerate(censo.CONTAGENS):
                for indice in range(n):
                    rel = f'pzs4us{volume}/{indice:05d}.bin'
                    papel = censo.receita(volume, indice, fim_modelos)
                    usada, estado, motivo, _ = censo.decidir_entrada(ler, volume, indice, fim_modelos, conv)
                    estados[estado] = estados.get(estado, 0) + 1
                    if estado in ('recusado', 'sem_receita'):
                        raise ValueError(f'{rel}: a base tem pendência ({estado}: {motivo})')
                    if estado != 'convertido':
                        continue
                    bruto = ler(rel)
                    for nome in (papel or usada, usada):
                        nomes.setdefault(nome, len(nomes))
                    registros.append((volume, indice, len(bruto), nomes[papel or usada], nomes[usada],
                                      hashlib.sha256(bruto).digest()))
    finally:
        origem.fechar()
    tabela = sorted(nomes, key=nomes.get)
    cab = b'BT3CAT\0\0' + struct.pack('<IIII', 1, 2, len(registros), len(tabela))
    cab += b''.join(n.encode('ascii') + b'\0' for n in tabela)
    cab += bytes(-len(cab) % 4)
    corpo = b''.join(struct.pack('<IIIII', *r[:5]) + r[5] for r in registros)
    Path(saida).write_bytes(cab + corpo)
    sha = hashlib.sha256(cab + corpo).hexdigest()
    return dict(registros=len(registros), formatos=len(tabela), estados=estados, sha256=sha,
                igual_ao_fixado=sha == imagem_bt4.CATALOGO_SHA256)


def conferir(iso_caminho, blob_caminho):
    """Independente da geração: relê cada entrada pela ISO e decide pelo C (Cat_Carregar e Cat_Decidir)."""
    import ctypes as C
    import teste_catalogo as tc
    blob = Path(blob_caminho).read_bytes()
    with tempfile.TemporaryDirectory(prefix='catalogo-bt4-c-') as tmp:
        lib = tc.biblioteca(Path(tmp))
        cat = C.create_string_buffer(64)
        if lib.Cat_Carregar(cat, blob, len(blob)) != 1:
            raise ValueError('blob recusado pelo catalogo.c')
        _, _, n, nform = struct.unpack_from('<IIII', blob, 8)
        pos = 24
        nomes = []
        for _ in range(nform):
            fim = blob.index(b'\0', pos)
            nomes.append(blob[pos:fim])
            pos = fim + 1
        ini = (pos + 3) & ~3
        origem = imagem_bt4.Origem(Path(iso_caminho))
        try:
            iso = imagem_bt4.Iso9660(origem)
            volumes = imagem_bt4.Volumes(iso, imagem_bt4.identificar_revisao(iso)['BIN/DBZ4.BIN'])
            contas = dict(legado=0, cru_estragado=0)
            for k in range(n):
                v, i, tam, f, _, h = struct.unpack_from('<IIIII32s', blob, ini + 52 * k)
                p, t = volumes.entrada(f'pzs4us{v}/{i:05d}.bin')
                bruto = origem.ler(p, t)
                if len(bruto) != tam or hashlib.sha256(bruto).digest() != h:
                    raise ValueError(f'pzs4us{v}/{i:05d}: hash do catálogo diferente da ISO')
                ref, outra = C.c_void_p(), C.c_int()
                if lib.Cat_Decidir(cat, v, i, nomes[f], tam, h, C.byref(ref), C.byref(outra)) != 1:
                    raise ValueError(f'pzs4us{v}/{i:05d}: a própria base não sai LEGADO_BE')
                contas['legado'] += 1
                if k % 997 == 0:  # uma amostra estragada: o mesmo lugar com um byte trocado
                    ruim = hashlib.sha256(bytes([bruto[0] ^ 1]) + bruto[1:]).digest() if bruto else h
                    if bruto and lib.Cat_Decidir(cat, v, i, nomes[f], tam, ruim, C.byref(ref), C.byref(outra)) != 2:
                        raise ValueError(f'pzs4us{v}/{i:05d}: byte trocado não sai CRU_LE')
                    contas['cru_estragado'] += 1
        finally:
            origem.fechar()
    return contas


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso')
    p.add_argument('saida')
    p.add_argument('--conversor')
    p.add_argument('--conferir', action='store_true')
    a = p.parse_args()
    print(conferir(a.iso, a.saida) if a.conferir else gerar(a.iso, a.saida, a.conversor), flush=True)


if __name__ == '__main__':
    main()
