#!/usr/bin/env python3
"""GSDT das dublagens: leitura independente e sonda de src/sys/gsc.c.

Com --ppc, executar exclusivamente dentro de ~/vez.sh. Os testes não iniciam
os episódios do jogo; comparam os leitores de operandos nas duas arquiteturas.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def u32(b, a):
    return struct.unpack_from('<I', b, a)[0]


def esperado(b):
    saida = bytearray(b)
    tipos = {}

    def palavras(a, z):
        for o in range(a, z, 4):
            saida[o:o + 4] = b[o:o + 4][::-1]

    def bloco(a, tag):
        exigir(b[a:a + 4] == tag and u32(b, a + 4) == 16, 'bloco inválido')
        z = a + 16 + u32(b, a + 8)
        exigir(z + 16 <= len(b) and b[z:z + 4] == b'EOFC', 'fim inválido')
        palavras(a, a + 16)
        palavras(z, z + 16)
        return a + 16, z, z + 16

    _, _, fim = bloco(0, b'GSCF')
    exigir(fim == len(b), 'tamanho externo inválido')
    _, _, o = bloco(16, b'GSHD')
    a, z, o = bloco(o, b'GSCD')
    while a < z:
        ini, fim, a = bloco(a, b'GSAC')
        palavras(ini, fim)
        for p in range(ini, fim, 4):
            w = u32(b, p)
            if w & 15 == 10:
                tipos.setdefault(w >> 8, set()).add((w >> 4) & 15)
    exigir(a == z, 'ações fora do código')
    a, z, _ = bloco(o, b'GSDT')
    mistos = sum(t == {0, 1} for t in tipos.values())
    sem_leitor = 0
    i = 0
    while i < (z - a) // 4:
        t = tipos.get(i, set())
        exigir(t <= {0, 1} or t == {2}, 'cadeia e número sobrepostos')
        if t == {2}:
            fim = b.index(0, a + i * 4, z)
            proximo = (fim - a) // 4 + 1
            exigir(not any(k in tipos for k in range(i + 1, proximo)), 'operando dentro da cadeia')
            i = proximo
            continue
        elif t:
            palavras(a + i * 4, a + i * 4 + 4)
        else:
            sem_leitor += bool(u32(b, a + i * 4))
        i += 1
    return bytes(saida), mistos, sem_leitor


def comparar(b, saida):
    e, mistos, sem_leitor = esperado(b)
    exigir(saida == e, 'palavra convertida ou bytes sem leitor diferentes')
    return mistos, sem_leitor


def main():
    casos = carregar('gsc')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True, exist_ok=True)
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p / 'gsc.so'), *map(str, (f for f in fontes
                    if f.name not in ('conv_tool.c', 'conv_jogo.c')))], check=True)
    lib = C.CDLL(str(p / 'gsc.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]

    def converter(nome, b, motivo=None):
        buf = C.create_string_buffer(b, len(b))
        marcas = C.create_string_buffer(len(b))
        msg = C.create_string_buffer(256)
        rc = lib.Conv_Arquivo(nome.encode(), buf, len(b), marcas, msg, 256)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1 and all(marcas.raw), f'{nome}: {rc}, {msg.value!r}')
        return buf.raw

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN']))
    for alvo, cc in comandos:
        subprocess.run([*cc, '-DM2CTX', '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                        '-I', str(RAIZ / 'include'), '-Wl,--gc-sections', '-o', str(p / alvo),
                        str(RAIZ / 'port/x360/headless/teste_gsc_valores.c'),
                        str(RAIZ / 'src/sys/gsc.c')], check=True, capture_output=True)
    mistos = mortos = arquivos = 0
    for iso, dados in (('mod1', args.dados_mod1), ('mod2', args.dados_mod2)):
        faixa = range(*casos[iso]['faixa'])
        for i in faixa:
            nome = f'pzs3us1/{i:05d}.bin'
            b = (dados / nome).read_bytes()
            saida = converter(nome, b)
            m, s = comparar(b, saida)
            mistos += m
            mortos += s
            arquivos += 1
            raw = p / 'cru.bin'; raw.write_bytes(b)
            conv = p / 'convertido.bin'; conv.write_bytes(saida)
            x = subprocess.run([str(p / 'x86'), str(raw)], check=True, capture_output=True).stdout
            exigir(bool(x), 'sonda não alcançou nenhum operando')
            if args.ppc:
                y = subprocess.run(['qemu-ppc', str(p / 'ppc'), str(conv)], check=True, capture_output=True).stdout
                exigir(x == y, f'{iso}/{i}: leitores reais diferentes')
            (p / f'{iso}-{i}-leitores.txt').write_bytes(x)
        print(f'{iso}: {len(faixa)} roteiros, todos os bytes e operandos conferidos', flush=True)
    exigir(mistos > 0 and mortos > 0, 'faltaram variantes reais')
    if args.ppc:
        # Alterar um valor efetivamente lido, sem afetar os limites estruturais.
        pos = int(x.splitlines()[0].split()[1])
        ruim = bytearray(saida); ruim[pos] ^= 1
        conv.write_bytes(ruim)
        y = subprocess.run(['qemu-ppc', str(p / 'ppc'), str(conv)], check=True, capture_output=True).stdout
        exigir(x != y, 'comparador dos leitores aceitou operando adulterado')
        print('comparador dos leitores reais recusou operando adulterado', flush=True)

    def bloco(tag, corpo):
        return tag + struct.pack('<III', 16, len(corpo), 0) + corpo + b'EOFC' + struct.pack('<III', 16, 0, 0)

    def exemplo(op2=0x1a, dados=struct.pack('<II', 0x3f800000, 0xdeadbeef)):
        acao = bloco(b'GSAC', struct.pack('<4I', 0x10201, 0x0a, op2, 0))
        return bloco(b'GSCF', bloco(b'GSHD', b'') + bloco(b'GSCD', acao) + bloco(b'GSDT', dados))

    nome = casos['nome_exemplo']
    b = exemplo()
    saida = converter(nome, b)
    comparar(b, saida)
    a = b.index(b'GSDT') + 16
    for pos in (80, a, a + 4):
        ruim = bytearray(saida); ruim[pos] ^= 1
        try:
            comparar(b, ruim)
        except ValueError as e:
            exigir('diferentes' in str(e), str(e))
            print(f'verificador recusou cópia alterada em {pos}', flush=True)
        else:
            raise ValueError('verificador aceitou cópia estragada')
    converter(nome, exemplo(0x2a), 'apontado com os tipos')
    converter(nome, exemplo(0x20a), 'com valor 2 de 2')
    converter(nome, exemplo(0x3a), 'tipo 3')
    converter(nome, exemplo(0x12a, b'ABCDEFGH'), 'sem NUL')
    texto = bloco(b'GSCF', bloco(b'GSHD', b'') + bloco(b'GSCD',
                  bloco(b'GSAC', struct.pack('<3I', 0x10101, 0x2a, 0))) + bloco(b'GSDT', b'ABCDEF\0\0'))
    comparar(texto, converter(nome, texto))
    print(f'GSDT: {arquivos} arquivos, {mistos} valores int/float, {mortos} palavras sem leitor não zero', flush=True)
    print('GSDT e leitores reais: tudo certo', flush=True)


if __name__ == '__main__':
    main()
