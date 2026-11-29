#!/usr/bin/env python3
"""Caudas externas e lábios sobrepostos, com leitores reais x86/PPC.

Exige o conv_tool anterior à mudança como referência dos recursos que não
mudaram. Com --ppc, executar pela vez do emulador. Não inicia personagens,
técnicas ou lutas, nem aprova uma ISO integralmente.
"""
import argparse
import ctypes as C
from pathlib import Path
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def tabela(b):
    n, = struct.unpack_from('<I', b)
    exigir(n in (6, 251, 252) and len(b) >= (n+2)*4, 'tabela curta ou contagem')
    if n == 251:
        exigir(struct.unpack_from('<I', b, 4)[0] == 1024 and len(b) >= 1024,
               'modelo de 251 sem tabela completa')
    usados = 252 if n == 251 else n
    t = struct.unpack_from('<'+'I'*(usados+2), b)
    anteriores = t[1:54] if usados == 252 else t[1:]
    exigir((n+2)*4 <= t[1] and list(anteriores) == sorted(anteriores) and t[-1] <= len(b), 'índices inválidos')
    if usados == 252:
        exigir(all(t[53] <= a <= t[-1] for a in t[54:253]), 'lábio fora da área')
    return t


def labios(b, t):
    campos = set()
    for a, z in zip(t[53:253], t[54:254]):
        if a == z:
            continue
        a &= ~3
        exigir(a+16 <= t[-1], 'cabeçalho de lábio inválido')
        n, = struct.unpack_from('<H', b, a+8)
        exigir(a+16+4*n <= t[-1], 'chaves fora da área')
        campos.add(a+8)
        if not n:
            campos.add(a+12)
        campos.update(range(a+16, a+16+4*n, 2))
    saida = bytearray(b)
    for a in campos:
        saida[a:a+2] = b[a:a+2][::-1]
    return bytes(saida), campos


def comparar(b, saida, referencia):
    t = tabela(b)
    inicio = t[53] if t[0] in (251, 252) else t[-1]
    exigir(len(saida) == len(b), 'tamanho mudou')
    exigir(saida[:inicio] == referencia[:inicio], 'recursos anteriores aos lábios mudaram')
    if t[0] in (251, 252):
        esperado, _ = labios(b, t)
        exigir(saida[inicio:t[-1]] == esperado[inicio:t[-1]], 'área inteira de lábios diferente')
    exigir(saida[t[-1]:] == b[t[-1]:], 'cauda externa alterada')


def conferir_leitores(b, texto):
    t = tabela(b)
    esperado = []
    for i in range(1, len(t)-1):
        a, z = t[i:i+2]
        esperado.append(f'{i} {a & ~3 if a != z else -1} {a & ~3} {z-a}\n')
    exigir(texto == ''.join(esperado).encode(), 'leitores reais dos índices diferentes')


def main():
    casos = carregar('slots')
    m1, m2 = casos['mod1'], casos['mod2']
    nome1 = f"pzs3us1/{m1['negativos']:05d}.bin"
    nome_ordem = f"pzs3us1/{m1['ordem']:05d}.bin"
    nome2 = f"pzs3us1/{m2['negativos']:05d}.bin"
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--dados-mod1', type=Path, required=True)
    ap.add_argument('--dados-mod2', type=Path, required=True)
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
                    '-o', str(p/'slots.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'slots.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(b, nome, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        parametros = [nome.encode(), buf, len(b), marcas, msg, 256]
        formato = b'personagem' if struct.unpack_from('<I', b)[0] in (251, 252) else b'personagem_efeitos'
        rc = lib.Conv_FormatoBits(formato, *parametros) if bits else lib.Conv_Arquivo(*parametros)
        texto = msg.value.decode()
        if motivo:
            exigir(rc == -1 and motivo in texto, f'negativo: {rc}, {texto}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1, f'{nome}: {rc}, {texto}')
            cobertura = marcas.raw
            exigir(all((cobertura[i//8] >> (i % 8)) & 1 for i in range(len(b))) if bits
                    else all(cobertura), 'cobertura incompleta')
        return buf.raw

    comandos = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')])]
    if args.ppc:
        comandos.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char', '-DPORT_BIG_ENDIAN']))
    (p/'malloc_sonda.h').write_text('#undef malloc\n')
    for alvo, cc in comandos:
        comum = [*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffunction-sections', '-fdata-sections',
                 '-fno-strict-aliasing', '-include', str(RAIZ/'port/include/port_compat.h'),
                 '-include', str(p/'malloc_sonda.h'),
                 '-I', str(RAIZ/'include'), '-Wl,--gc-sections']
        subprocess.run([*comum, '-o', str(p/('indices-'+alvo)),
                        str(RAIZ/'port/x360/headless/teste_tabelas_slot.c'),
                        str(RAIZ/'src/battle/bobj_a.c'), str(RAIZ/'src/battle/btl_scene.c')], check=True)
        subprocess.run([*comum, '-o', str(p/('labios-'+alvo)),
                        str(RAIZ/'port/x360/headless/teste_labios_modelo.c'),
                        str(RAIZ/'src/battle/bobj_a.c')], check=True)

    raw, out = p/'cru.bin', p/'convertido.bin'
    dados, ref = p/'origem', p/'referencia'
    (dados/'pzs3us1').mkdir(parents=True)
    ref.mkdir()
    amostras = [('usa', args.dados_usa, [1473, 1482]),
                ('mod1', args.dados_mod1, m1['amostras']),
                ('mod2', args.dados_mod2, m2['amostras'])]
    arredondados = {'mod1': set(m1['arredondados']),
                   'mod2': set(m2['arredondados']), 'usa': set()}
    especiais = set(m1['especiais'])
    total = 0
    for iso, origem, ids in amostras:
        for i in ids:
            nome = f'pzs3us1/{i:05d}.bin'
            b = (origem/nome).read_bytes()
            if iso == 'usa':
                b += b'cauda externa do ensaio'
            t = tabela(b)
            (dados/nome).write_bytes(b)
            antigo = subprocess.run([str(args.conv_anterior), str(dados), nome], capture_output=True)
            exigir(antigo.returncode == (0 if i in arredondados[iso] else 1) and b'; cobertura ' in antigo.stdout,
                    'resultado da versão anterior mudou')
            normal = bytearray(b[:t[-1]])
            if t[0] in (251, 252):
                normal[t[53]:] = bytes(t[-1]-t[53])
                if t[0] == 251:
                    # Referência somente dos recursos anteriores: a cópia
                    # declara os 252 índices que já existem na origem.
                    # A contagem original será conferida separadamente.
                    struct.pack_into('<I', normal, 0, 252)
                if iso == 'mod1' and i in especiais:
                    # Só a cópia usada como referência dos outros recursos tem
                    # índices normalizados. A origem continua intacta.
                    for k in range(53, 253):
                        struct.pack_into('<I', normal, k*4, t[53])
            (dados/nome).write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(dados), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = bytearray((ref/nome).read_bytes())
            if t[0] == 251:
                referencia[:4] = struct.pack('>I', 251)
            if iso == 'mod1' and i in especiais:
                # A tabela original é conferida independentemente da referência.
                for k in range(t[1]//4):
                    referencia[k*4:k*4+4] = b[k*4:k*4+4][::-1]
            saida = converter(b, nome)
            exigir(converter(b, nome, bits=True) == saida, 'mapa de bits divergiu')
            comparar(b, saida, referencia)
            raw.write_bytes(b); out.write_bytes(saida)
            for leitor, extra in [('indices', [str(len(t)-2)])]+([('labios', [])] if t[0] in (251, 252) else []):
                x = subprocess.run([str(p/(leitor+'-x86')), str(raw), *extra], check=True, capture_output=True).stdout
                if leitor == 'indices':
                    conferir_leitores(b, x)
                    try:
                        conferir_leitores(b, x.replace(b' ', b' 1', 1))
                    except ValueError:
                        print('comparador dos índices recusou registro adulterado', flush=True)
                    else:
                        raise ValueError('comparador dos índices aceitou registro adulterado')
                else:
                    exigir(len(x.splitlines()) == 200, 'faltam lábios no leitor real')
                if args.ppc:
                    y = subprocess.run(['qemu-ppc', str(p/(leitor+'-ppc')), str(out), *extra],
                                       check=True, capture_output=True).stdout
                    exigir(x == y, f'{iso}/{i}: leitor real {leitor} divergiu')
                (p/f'{iso}-{i}-{leitor}.txt').write_bytes(x)
            posicoes = [0, 4, t[-1]]+([t[53], t[53]+8] if t[0] in (251, 252) and t[53] < t[-1] else [])
            if t[0] == 251:
                posicoes += [252*4, 253*4, t[252]+8, t[252]+16]
            if iso == 'mod1' and i in especiais:
                posicoes += [226*4, t[226]+8, t[226]+16]
            for pos in posicoes:
                if pos == len(saida):
                    continue
                ruim = bytearray(saida); ruim[pos] ^= 1
                try:
                    comparar(b, ruim, referencia)
                except ValueError:
                    print(f'comparador recusou cópia adulterada em {pos}', flush=True)
                else:
                    raise ValueError('comparador aceitou alteração')
            if iso == 'mod1' and i == m1['chave_compartilhada'] and args.ppc:
                # Uma chave compartilhada, lida por mais de um lábio.
                ruim = bytearray(saida); ruim[t[60]+16] ^= 1; out.write_bytes(ruim)
                x = subprocess.run([str(p/'labios-x86'), str(raw)], check=True, capture_output=True).stdout
                y = subprocess.run(['qemu-ppc', str(p/'labios-ppc'), str(out)], check=True, capture_output=True).stdout
                exigir(x != y, 'comparador dos leitores aceitou chave adulterada')
                print('comparador dos leitores recusou chave compartilhada adulterada', flush=True)
            print(f'{iso}/{i}: índices, recursos anteriores, área de lábios e cauda conformes', flush=True)
            total += 1

    b = (args.dados_mod1/nome1).read_bytes()
    t = tabela(b)
    for pos, valor, motivo in [(0, 253, 'contagem inválida'), (253*4, t[252]-1, 'fora de ordem'),
                               (53*4, t[52]-4, 'fora de ordem'), (4, 4, 'dentro da tabela')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, nome1, motivo=motivo)
    ruim = bytearray(b); struct.pack_into('<H', ruim, t[252]+8, 0xffff)
    converter(ruim, nome1, motivo='chaves fora da área')
    converter(b[:1015], nome1, motivo='tabela curta')
    for i in m1['chaves_fora']:
        converter((args.dados_mod1/f'pzs3us1/{i:05d}.bin').read_bytes(),
                  f'pzs3us1/{i:05d}.bin', motivo='chaves fora da área')
    b = (args.dados_mod1/nome_ordem).read_bytes()
    t = tabela(b)
    for valor in (t[53]-4, len(b)+4):
        ruim = bytearray(b); struct.pack_into('<I', ruim, 226*4, valor)
        converter(ruim, nome_ordem, motivo='fora de ordem ou do arquivo')
    b = (args.dados_mod2/nome2).read_bytes()
    t = tabela(b)
    for pos, valor, motivo in [(0, 250, 'file[0] com 250 entradas'),
                               (4, 1016, 'modelo de 251 sem tabela'),
                               (253*4, t[252]-4, 'fora de ordem ou do arquivo')]:
        ruim = bytearray(b); struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, nome2, motivo=motivo)
    ruim = bytearray(b); struct.pack_into('<H', ruim, t[252]+8, 65535)
    converter(ruim, nome2, motivo='chaves fora da área')
    converter(b[:t[252]+8], nome2, motivo='cabeçalho curto')
    print(f'Slots: {total} arquivos, 30 recusas antigas, leitores reais e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
