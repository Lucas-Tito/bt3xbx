#!/usr/bin/env python3
"""Caudas de texturas de file[0], com relocação/envio reais x86/PPC.

Compara todos os bytes com a receita anterior sobre uma cópia privada de
cauda zerada. O leitor recebe só os bytes até o último pacote, com guarda.
O destino DMA registra referências e conteúdo, sem executar a GPU ou luta.
Com --ppc, executar pela vez do emulador.
"""
import argparse
import ctypes as C
from pathlib import Path
import signal
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def u32(b, p):
    return struct.unpack_from('<I', b, p)[0]


def texturas(b):
    exigir(u32(b, 0) == 252, 'modelo fora do escopo')
    saida = []
    for i in [12, 13, 14, 15, 16, 17]:
        a, z = u32(b, i*4), u32(b, i*4+4)
        if a == z:
            continue
        n, e = u32(b, a), a + 4*u32(b, a+4)
        exigir(n <= 256 and a+20 <= e and e+n*64 <= z <= len(b), 'tabela fora da entrada')
        fim = e+n*64
        refs = []
        for k in range(n):
            r = e+k*64
            for j in [0, 1]:
                ofs, tam = u32(b, r+j*4), u32(b, r+8+j*4)
                if ofs:
                    p = a+ofs*4
                    exigir(tam >= 128 and tam % 16 == 0 and a <= p and p+tam <= z,
                           'pacote fora da entrada')
                    exigir(u32(b, p+12) & 65535 == tam//16-1, 'DIRECT inválido')
                    refs.append((p, tam))
                    fim = max(fim, p+tam)
        exigir(fim % 16 == 0, 'fim desalinhado')
        saida.append((i, a, z, fim, refs))
    return saida


def comparar(b, saida, referencia):
    exigir(len(b) == len(saida) == len(referencia), 'tamanho mudou')
    esperado = bytearray(referencia)
    for _, a, z, fim, refs in texturas(b):
        esperado[fim:z] = b[fim:z]
        n, e = u32(b, a), a+4*u32(b, a+4)
        exigir(saida[a:a+20] == b''.join(b[p:p+4][::-1] for p in range(a, a+20, 4)),
               'cabeçalho diferente')
        for k in range(n):
            r = e+k*64
            esp = (b''.join(b[p:p+4][::-1] for p in range(r, r+40, 4)) + b[r+40:r+48] +
                   b[r+48:r+56][::-1] + b[r+56:r+60][::-1] + b[r+60:r+64][::-1])
            exigir(saida[r:r+64] == esp, 'registro diferente')
        for p, tam in refs:
            esp = (b''.join(b[q:q+4][::-1] for q in range(p, p+96, 4)) + b[p+96:p+tam-32] +
                   b''.join(b[q:q+4][::-1] for q in range(p+tam-32, p+tam, 4)))
            exigir(saida[p:p+tam] == esp, 'pacote diferente')
    exigir(saida == esperado, 'recursos anteriores ou cauda alterados')


def conferir_leitor(b, t, texto):
    _, a, _, _, _ = t
    n, e = u32(b, a), a+4*u32(b, a+4)
    esperado = [f'tabela {n:x} {e-a:x}']
    for k in range(n):
        r = e+k*64
        campos = [f'{u32(b, r+j*4):08x}' for j in range(10)]
        campos += [f'{x:02x}' for x in b[r+40:r+48]]
        tex0, = struct.unpack_from('<Q', b, r+48)
        campos += [f'{tex0 >> 32:08x}', f'{tex0 & 0xffffffff:08x}',
                   f'{u32(b, r)*4:x}', f'{u32(b, r+4)*4:x}']
        esperado.append(f'entrada {k} '+' '.join(campos))
    for k in range(n):
        r = e+k*64
        for j in [0, 1]:
            ofs, tam = u32(b, r+j*4), u32(b, r+8+j*4)
            if not ofs or not tam:
                continue
            blt = u32(b, r+24+j*4)
            dest = u32(b, r+32+j*4) + [0x3480, 0x3c00][j]
            esperado.append(f'blt 00000000 {(dest | blt << 16) & 0xffffffff:08x}')
            p, hash = a+ofs*4, 2166136261
            for x in b[p+96:p+tam-32]:
                hash = ((hash ^ x)*16777619) & 0xffffffff
            palavras = [f'{u32(b, q):08x}' for q in [*range(p, p+96, 4), *range(p+tam-32, p+tam, 4)]]
            esperado.append(f'ref {ofs*4:x} {tam:x} {hash:08x} '+' '.join(palavras))
    exigir(texto.decode().splitlines() == esperado, 'relocação/envio real diferente')


def main():
    casos = carregar('caudas_texturas')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ/'gamedata')
    ap.add_argument('--conv-anterior', type=Path, required=True)
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    d = args.trabalho.resolve()
    exigir(not d.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    d.mkdir(parents=True)
    fontes = [str(f) for f in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(d/'texturas.so'), *fontes], check=True)
    lib = C.CDLL(str(d/'texturas.so'))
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
        leitores.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    for alvo, cc, _ in leitores:
        subprocess.run([*cc, '-DM2CTX', '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                        '-include', str(RAIZ/'port/include/port_compat.h'), '-I', str(RAIZ/'include'),
                        '-Wl,--gc-sections', '-o', str(d/alvo), str(RAIZ/'port/x360/headless/teste_texturas_slot.c'),
                        str(RAIZ/'src/sys/gfxm_b_b.c')], check=True)
    (d/'origem/pzs3us1').mkdir(parents=True)
    (d/'referencia').mkdir()
    total = 0
    for iso, dados, ids, caso in [('usa', args.dados_usa, [1473], {'antes': 0}),
                                  ('mod1', args.dados_mod1, casos['mod1']['ids'], casos['mod1']),
                                  ('mod2', args.dados_mod2, casos['mod2']['ids'], casos['mod2'])]:
        for id in ids:
            nome = f'pzs3us1/{id:05d}.bin'
            b = (dados/nome).read_bytes()
            ts = texturas(b)
            normal = bytearray(b)
            for _, a, z, fim, _ in ts:
                normal[fim:z] = bytes(z-fim)
            (d/'origem'/nome).write_bytes(b)
            antes = subprocess.run([str(args.conv_anterior), str(d/'origem'), nome], capture_output=True)
            exigir(antes.returncode == caso['antes'], 'resultado anterior mudou')
            if caso['antes']:
                exigir(b'texturas: byte' in antes.stdout+antes.stderr, 'recusa anterior mudou')
            (d/'origem'/nome).write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(d/'referencia'), str(d/'origem'), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = (d/'referencia'/nome).read_bytes()
            saida = converter(b, nome)
            exigir(converter(b, nome, bits=True) == saida, 'mapas de bytes/bits diferentes')
            comparar(b, saida, referencia)
            for t in ts:
                i, a, z, fim, _ = t
                for alvo, _, emulador in leitores:
                    entrada = d/f'{iso}-{id}-{i}-{alvo}.bin'
                    entrada.write_bytes((b if alvo == 'x86' else saida)[a:fim])
                    r = subprocess.run([*emulador, str(d/alvo), str(entrada)], check=True, capture_output=True)
                    (d/f'{iso}-{id}-{i}-{alvo}.txt').write_bytes(r.stdout)
                    conferir_leitor(b, t, r.stdout)
                    ruim = r.stdout.replace(b'entrada 0 ', b'entrada 999 ', 1)
                    try:
                        conferir_leitor(b, t, ruim)
                    except ValueError:
                        pass
                    else:
                        raise ValueError('julgador do leitor aceitou registro adulterado')
                    total += 1 if alvo == 'x86' else 0
            _, a, z, fim, _ = next(t for t in ts if t[3] < t[2])
            for pos in [4, a, a+4*u32(b, a+4)+48, fim]:
                ruim = bytearray(saida); ruim[pos] ^= 1
                try:
                    comparar(b, ruim, referencia)
                except ValueError:
                    print(f'{iso}/{id}: comparador recusou byte adulterado em {pos}', flush=True)
                else:
                    raise ValueError('comparador aceitou byte adulterado')
            (d/f'{iso}-{id}-convertido.bin').write_bytes(saida)
            print(f'{iso}/{id}: arquivo inteiro, mapas e {len(ts)} texturas reais conformes', flush=True)
    nome_neg = f"pzs3us1/{casos['mod2']['negativo']:05d}.bin"
    b = (args.dados_mod2/nome_neg).read_bytes()
    _, a, z, fim, refs = next(t for t in texturas(b) if t[0] == 13)
    for pos, valor, motivo in [(refs[0][0]+12, 0, 'DIRECT não cobre'),
                               (a+4, 0xffffffff, 'texturas em'),
                               (a+20, 1, 'texturas: byte'),
                               (a+4*u32(b, a+4)+8, 0x7fffffff, 'tamanho')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, nome_neg, motivo=motivo)
    # Mesmo com DIRECT coerente e bytes presentes no arquivo, o pacote
    # não pode sair da entrada. A cauda opaca não aumenta seu tamanho.
    ruim = bytearray(b)
    p, tam = max(refs, key=lambda x: x[0]+x[1])
    e = a+u32(b, a+4)*4
    novo = z-p+16
    for k in range(u32(b, a)):
        for j in [0, 1]:
            if a+u32(b, e+k*64+j*4)*4 == p:
                struct.pack_into('<I', ruim, e+k*64+8+j*4, novo)
    struct.pack_into('<I', ruim, p+12, 0x50000000 | (novo//16-1))
    converter(ruim, nome_neg, motivo='pacote fora da entrada')
    # O rosto/HUD continua no caminho estrito, fora das entradas 12..17.
    ruim = bytearray((args.dados_usa/'pzs3us1/01473.bin').read_bytes())
    ruim[u32(ruim, 8)-1] = 1
    converter(ruim, 'pzs3us1/01473.bin', motivo='texturas: byte')
    # A relocação real lê a primeira entrada na página inacessível.
    for alvo, _, emulador in leitores:
        ordem = '<' if alvo == 'x86' else '>'
        ruim = bytearray((b if alvo == 'x86' else converter(b, nome_neg))[a:fim])
        struct.pack_into(ordem+'I', ruim, 4, len(ruim)//4)
        entrada = d/f'guarda-{alvo}.bin'
        entrada.write_bytes(ruim)
        r = subprocess.run([*emulador, str(d/alvo), str(entrada)], capture_output=True)
        exigir(r.returncode == -signal.SIGSEGV, 'guarda não acusou tabela ausente')
        print(f'{alvo}: guarda acusou tabela ausente na relocação real', flush=True)
    print(f'Caudas de texturas: 10 arquivos, {total} recursos, oito recusas antigas; tudo certo', flush=True)


if __name__ == '__main__':
    main()
