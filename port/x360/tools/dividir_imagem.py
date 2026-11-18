#!/usr/bin/env python3
"""Divide uma imagem já preparada em partes FATX e publica o índice por último.

Não identifica nem converte o jogo. O leitor ainda exige a identificação e
marca da imagem lógica. Nunca altera a origem nem substitui uma saída.
O índice BT3X360-PARTES é um formato só, com versão (docs/x360/formatos/iso-partes.md): v1 = 40 + 8 N bytes (o que
este script grava, o da 1.2.0 e da imagem do BT4); v2 = o mesmo mais o SHA256 do arquivo lógico (o conjunto dos
conversores em C, iso_partes.c). `abrir_indice` lê as duas, pela versão.
"""
import argparse
from pathlib import Path
import os
import struct
import tempfile
import zlib

MAGIA = b'BT3X360-PARTES'.ljust(16, b'\0')
MAX_PARTES = 16
MAX_PARTE = 0xfffff800
# O formato aceita partes até MAX_PARTE, mas o console grava menos: em 12/11/2026 o FTP da FreeStyle aceitou a parte de
# 0xFFFFF800 bytes da imagem do BT4, respondeu ok e deixou 0xFFF00000 no disco (1 MB a menos, md5 diferente na
# releitura). O padrão fica com folga abaixo disso; o leitor lê o tamanho nominal do índice.
PADRAO = 0xf0000000
BLOCO = 4 * 1024 * 1024


def indice(total, parte, sha=None):
    """O índice v1 (sha=None, o desta ferramenta) ou v2 (com o SHA256 do arquivo lógico, 32 bytes)."""
    if not 2048 <= parte <= MAX_PARTE or parte % 2048 or not 0 < total <= parte * MAX_PARTES:
        raise ValueError('tamanho da imagem ou da parte fora do limite FATX')
    if sha is not None and len(sha) != 32:
        raise ValueError('SHA256 do índice v2 com tamanho errado')
    n = (total + parte - 1) // parte
    registros = b''.join(struct.pack('<II', min(parte, total - i * parte), 0) for i in range(n))
    b = bytearray(struct.pack('<16sIIQII', MAGIA, 1 if sha is None else 2, n, total, parte, 0) + registros +
                  (sha or b''))
    struct.pack_into('<I', b, 36, zlib.crc32(b))
    return bytes(b)


def abrir_indice(b):
    """Confere um índice das duas versões e devolve (versão, total, parte nominal, [tamanhos], sha ou None).
    A versão decide o tamanho esperado; nunca o contrário."""
    if len(b) < 40 or b[:16] != MAGIA:
        raise ValueError('índice: assinatura')
    versao, n, total, parte, crc = struct.unpack_from('<IIQII', b, 16)
    if versao not in (1, 2) or not 1 <= n <= MAX_PARTES or len(b) != 40 + 8 * n + (32 if versao == 2 else 0):
        raise ValueError('índice: versão, contagem ou tamanho')
    z = bytearray(b)
    struct.pack_into('<I', z, 36, 0)
    if zlib.crc32(bytes(z)) != crc:
        raise ValueError('índice: CRC32')
    if not 0 < parte <= MAX_PARTE or parte % 2048 or not (n - 1) * parte < total <= n * parte:
        raise ValueError('índice: limites das partes')
    tamanhos = []
    for i in range(n):
        tam, zero = struct.unpack_from('<II', b, 40 + 8 * i)
        if zero or tam != min(parte, total - i * parte):
            raise ValueError(f'índice: tamanho ou reserva da parte {i}')
        tamanhos.append(tam)
    return versao, total, parte, tamanhos, (bytes(b[40 + 8 * n:]) if versao == 2 else None)


def dividir(origem, base, parte=PADRAO):
    origem, base = Path(origem), Path(base)
    with origem.open('rb') as src:
        st = os.fstat(src.fileno())
        cab = indice(st.st_size, parte)
        n = (st.st_size + parte - 1) // parte
        destinos = [Path(str(base) + f'.{i:03}') for i in range(n)] + [Path(str(base) + '.idx')]
        if any(p.exists() or p.is_symlink() for p in destinos):
            raise ValueError('a saída já existe; escolha outra base')
        if any(len(p.name) > 42 for p in destinos):
            raise ValueError('nome da saída excede os 42 caracteres do FATX')
        base.parent.mkdir(parents=True, exist_ok=True)
        publicados = []
        with tempfile.TemporaryDirectory(prefix='.partes-', dir=base.parent) as tmp:
            try:
                for i in range(n):
                    restante = min(parte, st.st_size - i * parte)
                    p = Path(tmp) / f'{i:03}'
                    with p.open('wb') as dst:
                        while restante:
                            b = src.read(min(BLOCO, restante))
                            if not b:
                                raise ValueError('a origem foi truncada durante a divisão')
                            dst.write(b)
                            restante -= len(b)
                        dst.flush()
                        os.fsync(dst.fileno())
                    print(f'parte {i:03}: {p.stat().st_size} bytes', flush=True)
                agora = os.fstat(src.fileno())
                if src.read(1) or (st.st_size, st.st_mtime_ns, st.st_ctime_ns) != (
                        agora.st_size, agora.st_mtime_ns, agora.st_ctime_ns):
                    raise ValueError('a origem mudou durante a divisão')
                idx = Path(tmp) / 'indice'
                with idx.open('wb') as f:
                    f.write(cab)
                    f.flush()
                    os.fsync(f.fileno())
                for i, destino in enumerate(destinos):
                    # link recusa corrida com outra publicação, sem sobrescrever.
                    os.link(idx if i == n else Path(tmp) / f'{i:03}', destino)
                    publicados.append(destino)
            except BaseException:
                for p in reversed(publicados):
                    p.unlink()
                raise
        print(f'índice: {destinos[-1]}; {n + 1} entradas; {st.st_size + len(cab)} bytes', flush=True)
        return destinos[-1]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('origem', type=Path)
    p.add_argument('base', type=Path)
    p.add_argument('--parte', type=int, default=PADRAO, help='bytes por parte, múltiplo de 2048')
    a = p.parse_args()
    try:
        dividir(a.origem, a.base, a.parte)
    except (OSError, ValueError) as e:
        p.exit(1, f'RECUSADO: {e}\n')


if __name__ == '__main__':
    main()
