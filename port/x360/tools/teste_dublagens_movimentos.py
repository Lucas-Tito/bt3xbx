#!/usr/bin/env python3
"""Lábios, animações e cauda BPE: bytes e leitores reais x86/PPC.

Com --ppc, executar pela vez do emulador. Não prova todos os personagens
em jogo: os leitores recebem recursos privados sem iniciar uma luta.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, abrir, exigir
from dublagens_casos import carregar


def u16(b, a):
    return struct.unpack_from('<H', b, a)[0]


def u32(b, a):
    return struct.unpack_from('<I', b, a)[0]


def aplicar(b, campos):
    out = bytearray(b)
    for a, n in campos.items():
        exigir(0 <= a <= len(b) - n, 'campo fora do recurso')
        out[a:a+n] = b[a:a+n][::-1]
    return bytes(out)


def labio(b):
    exigir(len(b) >= 16, 'cabeçalho curto')
    n = u16(b, 8)
    exigir(n <= (len(b) - 16) // 4, 'chaves fora do recurso')
    campos = {8: 2}
    if not n:
        campos[12] = 2  # keys[-1].frame, lido por BtlObj_SetSubState
    campos.update((a, 2) for a in range(16, 16 + 4*n, 2))
    return aplicar(b, campos)


def animacao(b):
    exigir(len(b) >= 148, 'cabeçalho curto')
    campos = {}

    def trecho(a, n, w):
        exigir(0 <= a <= len(b) and n <= (len(b) - a) // w, 'campo fora do recurso')
        for p in range(a, a + n*w, w):
            exigir(all(q not in campos or (q == p and campos[q] == w)
                       for q in range(p, p+w)), 'campos sobrepostos')
            campos[p] = w

    trecho(2, 73, 2)
    for a in range(148, 148 + b[1]*16, 16):
        trecho(a, 2, 4); trecho(a + 8, 2, 2); trecho(a + 12, 1, 4)
        if u32(b, a) & 1:
            trecho(u16(b, a + 10)*4, 8, 4)
    for a in sorted(set(u16(b, p)*4 for p in range(6, 148, 2)) - {0}):
        trecho(a, 2, 2)
        flags, n = u16(b, a), u16(b, a+2)
        if flags & 1:
            trecho(a+4, n*2, 4); trecho(a+4+n*8, n, 2)
        else:
            trecho(a+4, n*6, 4)
    return aplicar(b, campos)


def comparar(funcao, original, convertido):
    exigir(convertido == funcao(original), 'recurso completo diferente')


def tabela_bpe(b):
    n = u32(b, 0)
    exigir(0 < n <= 512 and len(b) >= (n+2)*4, 'tabela inválida')
    t = struct.unpack_from('<' + 'I'*(n+1), b, 4)
    exigir((n+2)*4 <= t[0] and list(t) == sorted(t) and t[-1] <= len(b), 'índices inválidos')
    campos = {a: 4 for a in range(0, t[0], 4)}
    for a, z in zip(t, t[1:]):
        if a == z:
            continue
        exigir(z-a >= 8 and u32(b, a+4) <= z-a-8, 'BPE fora da entrada')
        campos[a] = campos[a+4] = 4
    return aplicar(b, campos)


def main():
    casos = carregar('movimentos')
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
    ap.add_argument('--dados-usa', type=Path, default=RAIZ / 'gamedata')
    ap.add_argument('--trabalho', type=Path, required=True)
    ap.add_argument('--ppc', action='store_true')
    args = ap.parse_args()
    p = args.trabalho.resolve()
    exigir(not p.is_relative_to(RAIZ), 'trabalho precisa ficar fora do repositório')
    p.mkdir(parents=True)
    fontes = sorted((RAIZ / 'port/x360/conv').glob('*.c'))
    conv = [str(f) for f in fontes if f.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    '-o', str(p / 'movimentos.so'), *conv], check=True)
    lib = C.CDLL(str(p / 'movimentos.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_Formato.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]
    # Conv_Labio também é usado no comum3: testar diretamente a peça pública.
    class Ctx(C.Structure):
        # espelho do começo de ConvCtx (conv.h): medidas vem antes de buf; o resto (tolerante, crus, aliases) vira folga
        _fields_ = [('medidas', C.c_void_p), ('buf', C.c_void_p), ('tam', C.c_ulong), ('nome', C.c_char_p),
                    ('feito', C.c_void_p), ('bits', C.c_int), ('erro', C.c_int), ('msg', C.c_char*240),
                    ('resto', C.c_char*4096)]
    lib.Conv_Labio.argtypes = [C.POINTER(Ctx), C.c_ulong, C.c_ulong]

    def converter(b, nome=f"pzs3us1/{casos['labio_amostra']:05d}.bin", formato=None, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b)); marcas = C.create_string_buffer(len(b))
        msg = C.create_string_buffer(256)
        if formato == 'labio':
            c = Ctx(None, C.cast(buf, C.c_void_p), len(b), b'sonda', C.cast(marcas, C.c_void_p), 0, 0, b'')
            lib.Conv_Labio(C.byref(c), 0, len(b)); rc = -1 if c.erro else 1; texto = bytes(c.msg).decode()
        else:
            params = [nome.encode(), buf, len(b), marcas, msg, 256]
            rc = lib.Conv_Formato(formato.encode(), *params) if formato else lib.Conv_Arquivo(*params)
            texto = msg.value.decode()
        if motivo:
            exigir(rc == -1 and motivo in texto, f'negativo: {rc}, {texto}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1 and all(marcas.raw), f'{nome}: {rc}, {texto}')
        return buf.raw

    def negativo(funcao, b, saida, pos):
        ruim = bytearray(saida); ruim[pos] ^= 1
        try:
            comparar(funcao, b, ruim)
        except ValueError:
            print(f'comparador recusou cópia adulterada em {pos}', flush=True)
        else:
            raise ValueError('comparador aceitou alteração')

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN']))
    for alvo, cc in comandos:
        comum = [*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                 '-I', str(RAIZ / 'include'), '-Wl,--gc-sections']
        subprocess.run([*comum, '-o', str(p / ('labios-'+alvo)),
                        str(RAIZ / 'port/x360/headless/teste_labios_modelo.c'),
                        str(RAIZ / 'src/battle/bobj_a.c')], check=True)
        subprocess.run([*comum, '-o', str(p / ('carga-'+alvo)),
                        str(RAIZ / 'port/x360/headless/teste_carga_animacao.c'),
                        str(RAIZ / 'src/battle/bobj_a.c'), str(RAIZ / 'src/sys/bpe.c'),
                        str(RAIZ / 'port/x360/conv/conv_jogo.c'), *conv], check=True)

    def arquivo(dados, i):
        return (dados / f'pzs3us1/{i:05d}.bin').read_bytes()

    raw, out = p/'cru.bin', p/'convertido.bin'
    for iso, dados, ids in [('usa', args.dados_usa, [1473, 1474]),
                            ('mod1', args.dados_mod1, casos['labios']['mod1']),
                            ('mod2', args.dados_mod2, casos['labios']['mod2'])]:
        for i in ids:
            b = arquivo(dados, i); saida = converter(b, f'pzs3us1/{i:05d}.bin')
            t = struct.unpack_from('<254I', b)
            exigir(struct.unpack_from('>254I', saida) == t, 'tabela do modelo mudou')
            for a, z in zip(t[53:253], t[54:254]):
                if a != z:
                    comparar(labio, b[a:z], saida[a:z])
            raw.write_bytes(b); out.write_bytes(saida)
            x = subprocess.run([str(p/'labios-x86'), str(raw)], check=True, capture_output=True).stdout
            exigir(len(x.splitlines()) == 200, 'faltam entradas de lábios')
            if args.ppc:
                y = subprocess.run(['qemu-ppc', str(p/'labios-ppc'), str(out)], check=True, capture_output=True).stdout
                exigir(x == y, 'leitores reais de lábios diferentes')
            (p/f'{iso}-{i}-labios.txt').write_bytes(x)
            print(f'{iso}/{i}: 200 índices, chaves, fim e repouso conformes', flush=True)

    b = arquivo(args.dados_mod1, casos['labio_amostra'])
    t = struct.unpack_from('<254I', b); a, z = t[53:55]
    l = b[a:z]; s = converter(l, formato='labio')
    for pos in (8, 12, len(l)-1): negativo(labio, l, s, pos)
    # Uma leitura não nula de keys[-1].frame impede aceitar uma cópia crua por coincidência.
    l = bytearray(l); struct.pack_into('<H', l, 12, 0x1234)
    comparar(labio, l, converter(l, formato='labio'))
    ruim = bytearray(b); struct.pack_into('<H', ruim, a+12, 0x1234)
    raw.write_bytes(ruim); out.write_bytes(converter(ruim))
    x = subprocess.run([str(p/'labios-x86'), str(raw)], check=True, capture_output=True).stdout
    exigir(b' 4660 2 repouso' in x, 'leitor não alcançou keys[-1]')
    if args.ppc:
        y = subprocess.run(['qemu-ppc', str(p/'labios-ppc'), str(out)], check=True, capture_output=True).stdout
        exigir(x == y, 'fim de lábio vazio diferente')
        ruim = bytearray(out.read_bytes()); ruim[a+12] ^= 1; out.write_bytes(ruim)
        y = subprocess.run(['qemu-ppc', str(p/'labios-ppc'), str(out)], check=True, capture_output=True).stdout
        exigir(x != y, 'comparador dos leitores aceitou fim adulterado')
        print('comparador dos leitores recusou keys[-1].frame adulterado', flush=True)
    converter(bytes(15), formato='labio', motivo='cabeçalho curto')
    ruim = bytearray(l); struct.pack_into('<H', ruim, 8, 0xffff)
    converter(ruim, formato='labio', motivo='chaves')

    amostra = None; total = 0
    for iso, dados, ids in [('mod1', args.dados_mod1, casos['animacoes']['mod1']),
                            ('mod2', args.dados_mod2, casos['animacoes']['mod2'])]:
        for i in ids:
            b = arquivo(dados, i); saida = converter(b, f'pzs3us1/{i:05d}.bin')
            t = struct.unpack_from('<254I', b)
            raw.write_bytes(b); out.write_bytes(saida)
            for j, (a, z) in enumerate(zip(t[29:37], t[30:38]), 29):
                if a != z:
                    comparar(animacao, b[a:z], saida[a:z]); total += 1
                    amostra = b[a:z]
                    x = subprocess.run([str(p/'carga-x86'), str(raw), str(j), 'sem-saida', 'modelo'],
                                       check=True, capture_output=True).stdout
                    if args.ppc:
                        y = subprocess.run(['qemu-ppc', str(p/'carga-ppc'), str(out), str(j), 'sem-saida', 'modelo'],
                                           check=True, capture_output=True).stdout
                        exigir(x == y, 'leitor real de animação interna diferente')
                        ruim = bytearray(saida); ruim[a+2] ^= 1; out.write_bytes(ruim)
                        y = subprocess.run(['qemu-ppc', str(p/'carga-ppc'), str(out), str(j), 'sem-saida', 'modelo'],
                                           check=True, capture_output=True).stdout
                        exigir(x != y, 'comparador dos leitores aceitou duração adulterada')
                        out.write_bytes(saida)
            print(f'{iso}/{i}: animações internas inteiras conformes', flush=True)
    s = converter(amostra, formato='animacao')
    for pos in (2, 6, len(s)-1): negativo(animacao, amostra, s, pos)
    converter(bytes(147), formato='animacao', motivo='menor que o cabeçalho')
    ruim = bytearray(amostra); struct.pack_into('<H', ruim, 6, 0xffff)
    converter(ruim, formato='animacao', motivo='passa do fim')

    nome_bpe = f"pzs3us1/{casos['bpe']['id']:05d}.bin"
    b = arquivo(args.dados_mod2, casos['bpe']['id']); s = converter(b, nome_bpe)
    comparar(tabela_bpe, b, s)
    n = u32(b, 0); t = struct.unpack_from('<'+'I'*(n+1), b, 4)
    exigir(any(b[t[-1]:]), 'amostra sem cauda')
    for pos in (4, t[0]+4, t[-1]): negativo(tabela_bpe, b, s, pos)
    raw.write_bytes(b); out.write_bytes(s)
    cargas = 0
    for i, (a, z) in enumerate(zip(t, t[1:]), 1):
        if a == z or i > casos['bpe']['max_indice']:
            continue
        if u32(b, a) == 0:
            # Gramática vazia real: tabela identidade e bloco de zero bytes.
            exigir(u32(b, a+4) == 6 and b[a+8:a+14] == b'\xfe\x7f\xfe\xff\x00\x00', 'BPE vazio diferente')
            esperado = b''
        else:
            esperado = abrir(b[a:z], '<', exato=False)
        xfile, yfile = p/'animacao-x86.bin', p/'animacao-ppc.bin'
        leitor_x = subprocess.run([str(p/'carga-x86'), str(raw), str(i), str(xfile)],
                                  check=True, capture_output=True).stdout
        x = xfile.read_bytes()
        exigir(x[:len(esperado)] == esperado and not any(x[len(esperado):]), 'decodificador real diferente')
        if x:
            comparar(animacao, x, converter(x, formato='animacao'))
        if args.ppc:
            leitor_y = subprocess.run(['qemu-ppc', str(p/'carga-ppc'), str(out), str(i), str(yfile)],
                                      check=True, capture_output=True).stdout
            exigir(leitor_x == leitor_y, 'leitor real de eventos diferente')
            if x:
                comparar(animacao, x, yfile.read_bytes())
            else:
                exigir(yfile.read_bytes() == b'', 'carga vazia produziu dados')
        cargas += 1
    for pos, valor, motivo in [(0, 513, 'contagem inválida'), ((n+1)*4, len(b)+1, 'fim fora'),
                               (8, t[0]+4, 'cabeçalho curto'), (t[0]+4, 0xffffffff, 'passa do fim')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, nome_bpe, motivo=motivo)
    print(f'Movimentos: {total} animações internas, {cargas} cargas BPE reais, lábios e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
