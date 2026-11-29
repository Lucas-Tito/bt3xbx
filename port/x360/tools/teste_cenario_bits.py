#!/usr/bin/env python3
"""Etapa 3 (Latino): a receita do cenário do BT3 no modo de bits (o da carga híbrida) contra o modo de bytes (o da
conversão antecipada), em todos os arquivos de cenário (pzs3us1, 368..445) das pastas dadas.

Para cada arquivo: Conv_Formato (bytes, a receita da USA) e Conv_FormatoMedido (bits, o materializar do
hibrido_carga.c) sobre duas cópias dos mesmos bytes crus. Os dois têm de aceitar ou recusar juntos e, aceitando,
sair iguais byte a byte. Mede também o pico da tabela de aliases do modo de bits (Conv_CenarioAliasesPico).

Visto falhando: o mesmo teste com uma cópia do cenario.c sem a tabela (a conferência dos aliases pela marca de
largura, que o mapa de bits não guarda) tem de falhar, e o julgador recusa uma saída adulterada.
  teste_cenario_bits.py --trabalho PASTA DADOS... [--mutante-de COMMIT]
"""
import argparse
import ctypes
from pathlib import Path
import subprocess

RAIZ = Path(__file__).resolve().parents[3]
CENARIOS = range(0x171 - 1, 0x1BE)  # conv.c, sFaixas: {0x171 - 1, 0x1BE - 1, CONV_ARQ, "cenario"}


def biblioteca(d, nome, cenario=None):
    fontes = [p for p in sorted((RAIZ/'port/x360/conv').glob('*.c')) if p.stem not in ('conv_jogo', 'conv_tool')]
    if cenario is not None:
        fontes = [cenario if p.name == 'cenario.c' else p for p in fontes]
    lib = d/f'{nome}.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-std=c89', '-O2', '-w', '-I'+str(RAIZ/'port/x360/conv'), '-o',
                    str(lib), *map(str, fontes)], check=True)
    c = ctypes.CDLL(str(lib))
    c.Conv_Formato.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_ulong, ctypes.c_void_p,
                               ctypes.c_char_p, ctypes.c_int]
    c.Conv_FormatoMedido.argtypes = c.Conv_Formato.argtypes + [ctypes.c_void_p]
    return c


def comparar(c, rel, dados, estragar=False):
    """(rc, motivo da divergência ou None); estragar troca um bit da saída do modo de bits (o julgador visto falhando)"""
    n = len(dados)
    a = ctypes.create_string_buffer(dados, n)
    b = ctypes.create_string_buffer(dados, n)
    marcas = ctypes.create_string_buffer(n + 1)
    bits = ctypes.create_string_buffer(n // 8 + 1)
    ma, mb = ctypes.create_string_buffer(400), ctypes.create_string_buffer(400)
    ra = c.Conv_Formato(b'cenario', rel.encode(), a, n, marcas, ma, 400)
    rb = c.Conv_FormatoMedido(b'cenario', rel.encode(), b, n, bits, mb, 400, None)
    if estragar:
        b[n // 2] = bytes([b.raw[n // 2] ^ 1])
    if ra != rb:
        return ra, f'bytes {ra} ({ma.value!r}), bits {rb} ({mb.value!r})'
    if ra == 1 and a.raw != b.raw:
        return ra, 'saídas diferentes'
    return ra, None


def rodar(c, pastas):
    total, aceitos, falhas = 0, 0, []
    for pasta in pastas:
        for i in CENARIOS:
            rel = f'pzs3us1/{i:05d}.bin'
            f = pasta/rel
            if not f.is_file():
                continue
            rc, erro = comparar(c, rel, f.read_bytes())
            total += 1
            aceitos += rc == 1
            if erro:
                falhas.append(f'{pasta}/{rel}: {erro}')
    return total, aceitos, falhas


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--mutante-de', default='59a46d76', help='commit cujo cenario.c não tem a tabela')
    p.add_argument('dados', type=Path, nargs='+')
    a = p.parse_args()
    a.trabalho.mkdir(parents=True, exist_ok=True)
    c = biblioteca(a.trabalho, 'atual')
    total, aceitos, falhas = rodar(c, a.dados)
    for f in falhas:
        print('FALHA', f)
    print(f'cenários: {total} arquivos, {aceitos} aceitos nos dois modos, {len(falhas)} divergências; '
          f'pico da tabela de aliases {c.Conv_CenarioAliasesPico()} bytes', flush=True)
    if falhas or not total:
        return 1
    # o verificador visto falhando: o cenario.c de antes da tabela
    velho = a.trabalho/'cenario_sem_tabela.c'
    velho.write_text(subprocess.run(['git', 'show', f'{a.mutante_de}:port/x360/conv/cenario.c'], cwd=RAIZ,
                                    capture_output=True, text=True, check=True).stdout)
    m = biblioteca(a.trabalho, 'mutante', velho)
    _, _, falhas_m = rodar(m, a.dados[:1])
    if not falhas_m:
        print('FALHA: o cenario.c sem a tabela passou')
        return 1
    print(f'mutante sem a tabela: {len(falhas_m)} divergências (a primeira: {falhas_m[0]})')
    rel = next(f'pzs3us1/{i:05d}.bin' for i in CENARIOS if (a.dados[0]/f'pzs3us1/{i:05d}.bin').is_file())
    _, erro = comparar(c, rel, (a.dados[0]/rel).read_bytes(), estragar=True)
    if erro is None:
        print('FALHA: julgador inoperante')
        return 1
    print('julgador recusou a saída adulterada')
    print('tudo certo')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
