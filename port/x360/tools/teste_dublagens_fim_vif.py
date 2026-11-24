#!/usr/bin/env python3
"""Sentinela VIF dentro do quadword final das malhas, x86/PPC.

A referência anterior só fornece os recursos que não mudaram, numa cópia
privada com sentinelas canônicos. Não executa GPU ou luta. Com --ppc,
executar pela vez do emulador.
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


def malhas(b):
    a, z = u32(b, 12), u32(b, 16)
    exigir(a + 0x74 <= z <= len(b), 'modelo ausente')
    r = a + u32(b, a + 0x6c)
    inicio = r
    pacotes = []
    while True:
        exigir(a <= r and r + 0x40 <= z, 'registro ausente')
        prox, ultimo, ligado = u32(b, r), *struct.unpack_from('<2H', b, r + 6)
        if ligado:
            p = r + 0x60
            exigir(p + 16 <= z, 'DMA ausente')
            tag = u32(b, p)
            f = p + 16 + (tag & 65535) * 16
            exigir((tag >> 28) & 7 == 6 and f + 16 == r + prox <= z, 'QWC/next inválido')
            palavras = struct.unpack_from('<4I', b, f)
            exigir(0x70000000 in palavras, 'sentinela ausente')
            k = palavras.index(0x70000000)
            if k:
                exigir(all(v in [0, 0x17000000] for v in palavras[:k]) and
                       all(v == 0 for v in palavras[k+1:]), 'quadword desconhecido')
            pacotes.append((r, p, f, k))
        if ultimo:
            return inicio, r + 0x40, pacotes
        exigir(prox >= 0x40, 'next inválido')
        r += prox


def comparar(b, convertido, referencia):
    esperado = bytearray(referencia)
    _, _, ps = malhas(b)
    for _, p, f, k in ps:
        exigir(convertido[p:f+16] == b''.join(b[q:q+4][::-1] for q in range(p, f+16, 4)),
               'pacote/QWC/sentinela diferente')
        if k:
            esperado[f:f+16] = b''.join(b[q:q+4][::-1] for q in range(f, f+16, 4))
    exigir(convertido == esperado, 'recursos anteriores diferentes')


def main():
    casos = carregar('fim_vif')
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
                    '-o', str(p/'vif.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'vif.so'))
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
                        '-o', str(p/alvo), str(RAIZ/'port/x360/headless/teste_rebase_malhas.c'),
                        str(RAIZ/'src/sys/gfxm_e_c.c')], check=True)
    (p/'origem/pzs3us1').mkdir(parents=True)
    ref = p/'referencia'; ref.mkdir()
    total = variantes = 0
    for iso, dados, ids in [('usa', args.dados_usa, [1473]),
                           ('mod1', args.dados_mod1, casos['mod1']['ids']),
                           ('mod2', args.dados_mod2, casos['mod2']['ids'])]:
        for id in ids:
            nome = f'pzs3us1/{id:05d}.bin'
            b = (dados/nome).read_bytes()
            a, z, ps = malhas(b)
            vs = [x for x in ps if x[3]]
            exigir(len(vs) == (0 if iso == 'usa' else casos[iso].get('variantes', {}).get(str(id), 0)),
                   'variantes mudaram')
            normal = bytearray(b)
            for _, _, f, k in vs:
                normal[f:f+16] = struct.pack('<4I', 0x70000000, 0, 0, 0)
            origem = p/'origem'/nome
            origem.write_bytes(b)
            antes = subprocess.run([str(args.conv_anterior), str(p/'origem'), nome], capture_output=True)
            exigir(antes.returncode == (1 if vs else 0), 'resultado anterior mudou')
            if vs:
                exigir(casos[iso]['recusa_anterior'].encode() in antes.stdout+antes.stderr, 'recusa anterior mudou')
            origem.write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(p/'origem'), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = (ref/nome).read_bytes()
            saida = converter(b, nome)
            exigir(converter(b, nome, bits=True) == saida, 'mapas bytes/bits diferentes')
            comparar(b, saida, referencia)
            textos = []
            for alvo, _, emulador in leitores:
                entrada = p/f'{iso}-{id}-{alvo}.bin'
                entrada.write_bytes((b if alvo == 'x86' else saida)[a:z])
                r = subprocess.run([*emulador, str(p/alvo), str(entrada)], check=True, capture_output=True)
                exigir(r.stdout and b'malha ' in r.stdout, 'leitor sem registros')
                (p/f'{iso}-{id}-{alvo}.txt').write_bytes(r.stdout)
                textos.append(r.stdout)
            exigir(all(t == textos[0] for t in textos), 'rebase real diferente')
            for q in [4, ps[0][1]+20] + ([vs[0][2]] if vs else []):
                ruim = bytearray(saida); ruim[q] ^= 1
                try:
                    comparar(b, ruim, referencia)
                except ValueError:
                    print(f'{iso}/{id}: comparador recusou byte adulterado em {q}', flush=True)
                else:
                    raise ValueError('comparador aceitou alteração')
            print(f'{iso}/{id}: arquivo inteiro, mapas e rebase das malhas conformes; {len(vs)} variantes', flush=True)
            total += 1; variantes += len(vs)
    controle = casos['mod2']['controle']
    nome_controle = f'pzs3us1/{controle:05d}.bin'
    b = (args.dados_mod2/nome_controle).read_bytes()
    a, z, ps = malhas(b); _, pacote, f, k = next(x for x in ps if x[3])
    if args.ppc:
        ruim = bytearray(converter(b, nome_controle)[a:z])
        ruim[ps[0][1]-a+20] ^= 1
        entrada = p/'leitor-mutante-ppc.bin'; entrada.write_bytes(ruim)
        r = subprocess.run(['qemu-ppc', str(p/'ppc'), str(entrada)], check=True, capture_output=True)
        exigir(r.stdout != (p/f'mod2-{controle}-x86.txt').read_bytes(), 'leitor aceitou palavra adulterada')
        print('leitor real recusou palavra VIF adulterada', flush=True)
    for q, valor, motivo in [(pacote, 0x50000247, 'não é ret'),
                               (pacote, 0x6000ffff, 'sem a etiqueta end'),
                               (f+k*4, 0, 'sem a etiqueta end'),
                               (f, 0x10000000, 'sem a etiqueta end'),
                               (f+12, 1, 'sem a etiqueta end'),
                               (ps[0][0], u32(b, ps[0][0])+16, 'não fecha com o pacote')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, q, valor)
        converter(ruim, nome_controle, motivo=motivo)
    boca = (args.dados_usa/'pzs3us1/01473.bin').read_bytes()
    q = u32(boca, 16)
    fim_boca = q + 16 + (u32(boca, q) & 65535)*16
    exigir(u32(boca, fim_boca) == 0x70000000, 'controle de boca mudou')
    ruim = bytearray(boca)
    ruim[fim_boca:fim_boca+16] = struct.pack('<4I', 0, 0, 0x70000000, 0)
    converter(ruim, 'pzs3us1/01473.bin', motivo='sem a etiqueta end')
    # Remove todos os sentinelas do último fluxo. O rebase não pode alcançar
    # outro pacote válido: depois só há o registro last e a página inacessível.
    _, ultimo_pacote, _, _ = ps[-1]
    for alvo, _, emulador in leitores:
        fonte = b if alvo == 'x86' else converter(b, nome_controle)
        ruim = bytearray(fonte[a:z]); ordem = '<' if alvo == 'x86' else '>'
        for q in range(ultimo_pacote-a, len(ruim), 4):
            if struct.unpack_from(ordem+'I', ruim, q)[0] == 0x70000000:
                struct.pack_into(ordem+'I', ruim, q, 0)
        entrada = p/f'guarda-{alvo}.bin'; entrada.write_bytes(ruim)
        r = subprocess.run([*emulador, str(p/alvo), str(entrada)], capture_output=True)
        exigir(r.returncode == -signal.SIGSEGV and not r.stdout, 'guarda não acusou sentinela ausente')
        print(f'{alvo}: guarda acusou sentinela ausente no rebase real das malhas', flush=True)
    print(f'Fim VIF: {total} arquivos, {variantes} sentinelas deslocados, recusas antigas; tudo certo', flush=True)


if __name__ == '__main__':
    main()
