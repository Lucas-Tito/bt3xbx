#!/usr/bin/env python3
"""Decisão por hash do conversor global (catalogo.c), sem dados do jogo: só os hashes do iso_originais.h.

Confere, pelo catálogo do BT3 USA, cada caso da regra da etapa 2a contra uma implementação Python independente:
mesma posição igual (LEGADO_BE dela), hash de outra posição do mesmo formato (LEGADO_BE da de menor id), hash de
outra posição de outro formato (CRU_LE, com a marca de outra posição), hash desconhecido (CRU_LE) e posição sem
formato (OPACO). Também carrega um blob de catálogo de PC (o formato do BT4) inventado e recusa cópias estragadas.
--mutantes exige que cópias erradas do catalogo.c falhem.
"""
import argparse
import ctypes as C
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
CONV = RAIZ / 'port/x360/conv'


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


def biblioteca(pasta, catalogo=None):
    lib = pasta / 'catalogo.so'
    fontes = [p for p in sorted(CONV.glob('*.c')) if p.name not in ('conv_tool.c', 'conv_jogo.c')]
    if catalogo is not None:
        fontes = [catalogo if p.name == 'catalogo.c' else p for p in fontes]
    subprocess.run(['gcc', '-std=c89', '-O1', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC', '-I' + str(CONV),
                    *map(str, fontes), '-o', str(lib)], check=True)
    c = C.CDLL(str(lib))
    c.Conv_FormatoDe.argtypes = [C.c_char_p]
    c.Conv_FormatoDe.restype = C.c_char_p
    c.IsoImagem_Catalogo.restype = C.c_void_p
    c.Cat_Decidir.argtypes = [C.c_void_p, C.c_uint, C.c_uint, C.c_char_p, C.c_uint, C.c_char_p,
                              C.POINTER(C.c_void_p), C.POINTER(C.c_int)]
    c.Cat_Carregar.argtypes = [C.c_void_p, C.c_char_p, C.c_uint]
    return c


class Registro(C.Structure):
    _fields_ = [('parte', C.c_uint), ('id', C.c_uint), ('tam', C.c_uint), ('formato', C.c_char_p),
                ('receita', C.c_char_p), ('sha', C.c_ubyte * 32)]


def catalogo_py():
    s = (CONV / 'iso_originais.h').read_text()
    return {int(i): (int(n), bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', h)))
            for i, n, h in re.findall(r'\{(\d+),(\d+),\{([^}]+)\}\}', s)}


def decidir_py(cat, formato, i, tipo, tam, h):
    if not tipo:
        return 3, None, False
    if cat.get(i) == (tam, h):
        return 1, i, False
    outros = sorted(j for j, v in cat.items() if v == (tam, h))
    for j in outros:
        if formato(j) == tipo:
            return 1, j, True
    return 2, None, bool(outros)


def ensaiar(lib):
    cat = catalogo_py()
    exigir(len(cat) == 3366, 'catálogo do BT3 com contagem diferente de 3366')
    c = lib.IsoImagem_Catalogo()
    exigir(c, 'catálogo C não montou')

    def formato(i):
        return (lib.Conv_FormatoDe(f'pzs3us1/{i:05d}.bin'.encode()) or b'').decode()

    def decidir_c(i, tipo, tam, h):
        ref = C.c_void_p()
        outra = C.c_int(-1)
        e = lib.Cat_Decidir(c, 1, i, tipo.encode() if tipo else None, tam, h, C.byref(ref), C.byref(outra))
        rid = C.cast(ref, C.POINTER(Registro))[0].id if ref.value else None
        return e, rid, bool(outra.value)

    casos = []
    # 1. Cada entrada no próprio lugar.
    for i, (n, h) in sorted(cat.items()):
        casos.append((i, formato(i), n, h))
    # 2. Cada hash em todas as outras posições do mesmo formato e de outro (uma amostra fixa de pares).
    ids = sorted(cat)
    por_formato = {}
    for i in ids:
        por_formato.setdefault(formato(i), []).append(i)
    for f, lista in sorted(por_formato.items()):
        for a, b in zip(lista, lista[1:]):
            casos.append((b, formato(b), *cat[a]))     # o conteúdo de a na posição b, mesmo formato
        outro = next(x for x in ids if formato(x) != f)
        casos.append((outro, formato(outro), *cat[lista[0]]))  # outro formato
    # 3. Conteúdo desconhecido, e posição sem formato.
    for i in ids[::97]:
        n, h = cat[i]
        casos.append((i, formato(i), n, hashlib.sha256(h).digest()))
        casos.append((i, formato(i), n + 4, h))
    casos.append((3399, '', 64, cat[ids[0]][1]))
    contagem = {}
    for i, tipo, n, h in casos:
        esperado = decidir_py(cat, formato, i, tipo, n, h)
        obtido = decidir_c(i, tipo, n, h)
        exigir(obtido == esperado, f'pzs3us1/{i:05d}: C {obtido} e Python {esperado} diferentes')
        chave = {1: 'LEGADO_BE', 2: 'CRU_LE', 3: 'OPACO'}[esperado[0]] + ('/outra' if esperado[2] else '')
        contagem[chave] = contagem.get(chave, 0) + 1
    exigir(contagem.get('LEGADO_BE/outra') and contagem.get('CRU_LE/outra') and contagem.get('CRU_LE')
           and contagem.get('OPACO'), f'casos não cobertos: {contagem}')
    print(f'BT3: {len(casos)} decisões iguais ao Python: {contagem}', flush=True)
    # 4. Blob de PC (BT4): carregar, decidir e recusar estragos.
    nomes = [b'bt4_som', b'bt4_cenario', b'bt4_cenario_rebase']
    regs = [(1, 10, 100, 0, 0, hashlib.sha256(b'a').digest()), (1, 11, 100, 0, 0, hashlib.sha256(b'b').digest()),
            (2, 5, 200, 1, 2, hashlib.sha256(b'c').digest()), (2, 9, 100, 1, 1, hashlib.sha256(b'a').digest())]
    cab = b'BT3CAT\0\0' + struct.pack('<IIII', 1, 2, len(regs), len(nomes)) + b''.join(n + b'\0' for n in nomes)
    cab += bytes(-len(cab) % 4)
    blob = cab + b''.join(struct.pack('<IIIII', *r[:5]) + r[5] for r in regs)
    alvo = C.create_string_buffer(64)
    exigir(lib.Cat_Carregar(alvo, blob, len(blob)) == 1, 'blob válido recusado')
    ref = C.c_void_p()
    outra = C.c_int()
    e = lib.Cat_Decidir(alvo, 1, 11, b'bt4_som', 100, hashlib.sha256(b'a').digest(), C.byref(ref), C.byref(outra))
    reg = C.cast(ref, C.POINTER(Registro))[0]
    exigir(e == 1 and (reg.parte, reg.id) == (1, 10) and outra.value == 1, 'blob: outra posição do mesmo formato')
    e = lib.Cat_Decidir(alvo, 2, 5, b'bt4_cenario', 200, hashlib.sha256(b'c').digest(), C.byref(ref), C.byref(outra))
    reg = C.cast(ref, C.POINTER(Registro))[0]
    exigir(e == 1 and reg.receita == b'bt4_cenario_rebase', 'blob: a receita efetiva da base')
    e = lib.Cat_Decidir(alvo, 2, 6, b'bt4_cenario', 100, hashlib.sha256(b'a').digest(), C.byref(ref), C.byref(outra))
    exigir(e == 1 and C.cast(ref, C.POINTER(Registro))[0].id == 9, 'blob: hash igual em outro formato e no mesmo')
    for nome, estrago in [('assinatura', lambda b: b'X' + b[1:]),
                          ('versão', lambda b: b[:8] + struct.pack('<I', 2) + b[12:]),
                          ('registro a menos', lambda b: b[:-52]),
                          ('formato fora da tabela', lambda b: b[:len(cab) + 12] + struct.pack('<I', 9) + b[len(cab) + 16:]),
                          ('ordem trocada', lambda b: b[:len(cab)] + b[len(cab) + 52:len(cab) + 104] +
                           b[len(cab):len(cab) + 52] + b[len(cab) + 104:])]:
        ruim = estrago(blob)
        exigir(lib.Cat_Carregar(C.create_string_buffer(64), ruim, len(ruim)) == 0, f'blob estragado aceito: {nome}')
    print('blob de PC: decisões certas e 5 estragos recusados', flush=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--mutantes', action='store_true')
    a = p.parse_args()
    with tempfile.TemporaryDirectory(prefix='bt3-catalogo-') as tmp:
        d = Path(tmp)
        ensaiar(biblioteca(d))
        if a.mutantes:
            fonte = (CONV / 'catalogo.c').read_text()
            mutantes = {
                'sem conferir o formato': ('if (!strcmp(o->formato, formato)) {', 'if (1) {'),
                'a mesma posição ignorada': ('if (r && r->tam == tam && !memcmp(r->sha, sha, 32)) {', 'if (0) {'),
                'a última posição igual em vez da primeira': ('            *ref = o;\n            return CAT_LEGADO_BE;',
                                                              '            *ref = o;\n            continue;'),
                'tamanho ignorado no hash': ('    if (a->tam != tam) return', '    if (0 && a->tam != tam) return'),
                'blob sem conferir a ordem': ('        if (a->parte > b->parte || (a->parte == b->parte && a->id >= b->id)) return 0;',
                                              '        (void)a; (void)b;'),
            }
            for k, (nome, (de, para)) in enumerate(mutantes.items()):
                exigir(de in fonte, f'mutação sem alvo: {nome}')
                m = d / f"mutante{k}"
                m.mkdir()
                arq = m / 'catalogo.c'
                arq.write_text(fonte.replace(de, para))
                try:
                    ensaiar(biblioteca(m, arq))
                except ValueError as e:
                    print(f'mutante recusado: {nome} ({e})', flush=True)
                else:
                    raise ValueError(f'mutante aceito: {nome}')
    print('tudo certo')


if __name__ == '__main__':
    raise SystemExit(main())
