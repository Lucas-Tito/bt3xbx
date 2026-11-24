#!/usr/bin/env python3
"""Cadeias da boca com bytes após o fim, pelo rebase real x86/PPC.

A referência anterior só fornece os recursos que não mudaram, numa cópia
com caudas zeradas. Não inicia uma luta. Com --ppc, executar pela vez.
"""
import argparse
import ctypes as C
from pathlib import Path
import signal
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def cadeias(b):
    t = struct.unpack_from('<254I', b)
    exigir(t[0] == 252 and list(t[1:54]) == sorted(t[1:54]), 'tabela inválida')
    exigir(t[1] >= 1016 and t[53] <= len(b), 'tabela fora da origem')
    saida = []
    for i in range(4, 12):
        a, z = t[i:i+2]
        if a == z:
            continue
        exigir(a + 32 <= z <= len(b) and a % 16 == 0, 'cadeia fora da origem')
        tag, = struct.unpack_from('<I', b, a)
        fim = a + 16 + (tag & 65535)*16
        exigir((tag >> 28) & 7 == 6 and fim + 16 <= z, 'DMA inválido')
        exigir(struct.unpack_from('<I', b, fim)[0] == 0x70000000, 'fim DMA ausente')
        saida.append((a, fim+16, z))
    return saida


def comparar(b, convertido, referencia):
    exigir(len(convertido) == len(b) == len(referencia), 'tamanho mudou')
    esperado = bytearray(referencia)
    for a, fim, z in cadeias(b):
        exigir(convertido[a:fim] == b''.join(b[p:p+4][::-1] for p in range(a, fim, 4)),
               'pacote ativo diferente')
        esperado[fim:z] = b[fim:z]
    exigir(convertido == esperado, 'recursos anteriores ou cauda alterados')


def main():
    casos = carregar('caudas_boca')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--conv-anterior', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True)
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p/'bocas.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'bocas.so'))
    tipos = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_Arquivo.argtypes = tipos
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *tipos]

    def converter(b, nome, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        mapa = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [nome.encode(), buf, len(b), mapa, msg, 256]
        rc = lib.Conv_FormatoBits(b'personagem', *params) if bits else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1, f'conversor: {rc}, {msg.value!r}')
            exigir(all((mapa.raw[i//8] >> (i % 8)) & 1 for i in range(len(b))) if bits
                   else all(mapa.raw), 'cobertura incompleta')
        return buf.raw

    leitores = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')], [])]
    if args.ppc:
        leitores.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                                '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    for alvo, cc, _ in leitores:
        subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffunction-sections',
                        '-fdata-sections', '-I', str(RAIZ/'include'), '-Wl,--gc-sections',
                        '-o', str(p/alvo), str(RAIZ/'port/x360/headless/teste_rebase_boca.c'),
                        str(RAIZ/'src/sys/gfxm_e_c.c')], check=True)
    (p/'origem/pzs3us1').mkdir(parents=True)
    ref = p/'referencia'
    ref.mkdir()
    total = 0
    for iso, dados, ids, caso in [
            ('usa', args.dados_usa, [1473], {'antes': 0}),
            ('mod1', args.dados_mod1, casos['mod1']['ids'], casos['mod1']),
            ('mod2', args.dados_mod2, casos['mod2']['ids'], casos['mod2'])]:
        for id in ids:
            nome = f'pzs3us1/{id:05d}.bin'
            b = (dados/nome).read_bytes()
            cs = cadeias(b)
            normal = bytearray(b)
            for a, fim, z in cs:
                normal[fim:z] = bytes(z-fim)
            origem = p/'origem'/nome
            origem.write_bytes(b)
            antes = subprocess.run([str(args.conv_anterior), str(p/'origem'), nome], capture_output=True)
            exigir(antes.returncode == caso['antes'], 'resultado anterior mudou')
            if caso['antes']:
                exigir(caso['recusa'].encode() in antes.stdout+antes.stderr, 'recusa anterior mudou')
                exigir(cs[0] == tuple(caso['forma']), 'forma da mod2 mudou')
            origem.write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(p/'origem'), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = (ref/nome).read_bytes()
            saida = converter(b, nome)
            exigir(converter(b, nome, bits=True) == saida, 'mapas de bytes/bits diferentes')
            comparar(b, saida, referencia)
            for k, (a, fim, z) in enumerate(cs):
                textos = []
                for alvo, _, emulador in leitores:
                    entrada = p/f'{iso}-{id}-{k}-{alvo}.bin'
                    entrada.write_bytes((b if alvo == 'x86' else saida)[a:fim])
                    r = subprocess.run([*emulador, str(p/alvo), str(entrada)], check=True, capture_output=True)
                    (p/f'{iso}-{id}-{k}-{alvo}.txt').write_bytes(r.stdout)
                    exigir(len(r.stdout.splitlines()) == (fim-a)//4, 'rebase incompleto')
                    textos.append(r.stdout)
                exigir(all(x == textos[0] for x in textos), 'rebase real diferente')
            for pos in [4, cs[0][0]+20] + ([cs[0][1]] if caso['antes'] else []):
                ruim = bytearray(saida); ruim[pos] ^= 1
                try:
                    comparar(b, ruim, referencia)
                except ValueError:
                    print(f'{iso}/{id}: comparador recusou byte adulterado em {pos}', flush=True)
                else:
                    raise ValueError('comparador aceitou byte adulterado')
            (p/f'{iso}-{id}-convertido.bin').write_bytes(saida)
            print(f'{iso}/{id}: arquivo inteiro, mapas e {len(cs)} cadeias reais conformes', flush=True)
            total += 1
    nome_neg = f"pzs3us1/{casos['mod2']['negativo']:05d}.bin"
    b = (args.dados_mod2/nome_neg).read_bytes()
    a, fim, z = cadeias(b)[0]
    for pos, valor, motivo in [(a, 0x50000000, 'não é ret'),
                               (fim-16, 0, 'sem a etiqueta end'),
                               (a, 0x6000FFFF, 'sem a etiqueta end')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, nome_neg, motivo=motivo)
    # Sem terminador, o rebase real alcança a guarda. Não aceita falha da impressão.
    for alvo, _, emulador in leitores:
        entrada = p/f'guarda-{alvo}.bin'
        ordem = '<' if alvo == 'x86' else '>'
        fonte = b if alvo == 'x86' else converter(b, nome_neg)
        ruim = bytearray(fonte[a:fim])
        struct.pack_into(ordem+'I', ruim, len(ruim)-16, 0)
        entrada.write_bytes(ruim)
        r = subprocess.run([*emulador, str(p/alvo), str(entrada)], capture_output=True)
        exigir(r.returncode == -signal.SIGSEGV and not r.stdout, 'guarda não acusou leitura além do fim')
        print(f'{alvo}: guarda acusou cadeia sem fim no rebase real', flush=True)
    print(f'Caudas de boca: {total} arquivos, quatro recusas antigas; tudo certo', flush=True)


if __name__ == '__main__':
    main()
