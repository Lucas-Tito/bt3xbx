#!/usr/bin/env python3
"""Modelos com enchimento final ausente, sem completar dados ou mudar índices.

Compara os lábios por interpretação independente e os recursos anteriores à
ferramenta anterior, numa cópia privada com lábios vazios e tamanho completo.
Exerce os leitores reais; --ppc exige a vez do emulador. Não aprova uma ISO.
"""
import argparse
import ctypes as C
from pathlib import Path
import signal
import struct
import subprocess

from teste_menus_iso import RAIZ, exigir
from dublagens_casos import carregar


def interpretar(b):
    exigir(len(b) >= 1016, 'tabela curta')
    t = struct.unpack_from('<254I', b)
    exigir(t[0] == 252 and 1016 <= t[1] and t[252] <= len(b)
           and list(t[1:]) == sorted(t[1:]), 'índices inválidos')
    fim = min(t[-1], len(b))
    campos = set()
    for i in range(53, 253):
        if t[i] == t[i+1]:
            continue
        a = t[i] & ~3
        exigir(a+16 <= fim, 'cabeçalho fora dos bytes presentes')
        n, = struct.unpack_from('<H', b, a+8)
        exigir(a+16+4*n <= fim, 'chaves fora dos bytes presentes')
        campos.add(a+8)
        if not n:
            campos.add(a+12)
        campos.update(range(a+16, a+16+4*n, 2))
    saida = bytearray(b)
    for a in campos:
        saida[a:a+2] = b[a:a+2][::-1]
    return t, bytes(saida), campos


def comparar(b, saida, referencia):
    t, esperado, _ = interpretar(b)
    exigir(len(saida) == len(b), 'tamanho alterado')
    exigir(saida[:t[53]] == referencia[:t[53]], 'recursos anteriores alterados')
    exigir(saida[t[53]:] == esperado[t[53]:], 'lábios ou bytes opacos alterados')


def main():
    casos = carregar('fins')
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
                    '-o', str(p/'fins.so'), *fontes], check=True)
    lib = C.CDLL(str(p/'fins.so'))
    lib.Conv_Arquivo.argtypes = [C.c_char_p, C.c_void_p, C.c_ulong, C.c_void_p, C.c_void_p, C.c_int]
    lib.Conv_FormatoBits.argtypes = [C.c_char_p, *lib.Conv_Arquivo.argtypes]

    def converter(b, bits=False, motivo=None):
        buf = C.create_string_buffer(bytes(b), len(b))
        marcas = C.create_string_buffer((len(b)+7)//8 if bits else len(b))
        msg = C.create_string_buffer(256)
        params = [casos['nome_conversor'].encode(), buf, len(b), marcas, msg, 256]
        rc = lib.Conv_FormatoBits(b'personagem', *params) if bits else lib.Conv_Arquivo(*params)
        if motivo:
            exigir(rc == -1 and motivo in msg.value.decode(), f'negativo: {rc}, {msg.value!r}')
            print(f'cópia recusada por {motivo}', flush=True)
        else:
            exigir(rc == 1, f'conversão: {rc}, {msg.value!r}')
            m = marcas.raw
            exigir(all((m[i//8] >> (i % 8)) & 1 for i in range(len(b))) if bits else all(m),
                   'cobertura incompleta')
        return buf.raw

    leitores = [('x86', ['gcc', '-m32', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c')], [])]
    if args.ppc:
        leitores.append(('ppc', ['powerpc-linux-gnu-gcc', '-include', str(RAIZ / 'port/x360/headless/teste_dublagens_compat.h'), str(RAIZ / 'port/x360/headless/teste_dublagens_compat.c'), '-static', '-fsigned-char',
                                  '-DPORT_BIG_ENDIAN'], ['qemu-ppc']))
    for alvo, cc, _ in leitores:
        subprocess.run([*cc, '-DM2CTX', '-DPORT', '-std=gnu89', '-O2', '-ffunction-sections',
                        '-fdata-sections', '-I', str(RAIZ/'include'), '-Wl,--gc-sections',
                        '-o', str(p/('labios-'+alvo)), str(RAIZ/'port/x360/headless/teste_labios_modelo.c'),
                        str(RAIZ/'src/battle/bobj_a.c')], check=True)

    controle = casos['mod2']['controle']
    origem, ref = p/'origem', p/'referencia'
    (origem/'pzs3us1').mkdir(parents=True)
    ref.mkdir()
    total = 0
    for iso, dados, ids in [('usa', args.dados_usa, [1473, 1483]),
                           ('mod1', args.dados_mod1, casos['mod1']['ids']),
                           ('mod2', args.dados_mod2, casos['mod2']['ids'])]:
        for i in ids:
            nome = f'pzs3us1/{i:05d}.bin'
            b = (dados/nome).read_bytes()
            t, _, campos = interpretar(b)
            (origem/nome).write_bytes(b)
            antes = subprocess.run([str(args.conv_anterior), str(origem), nome], capture_output=True)
            exigir(antes.returncode == (0 if iso == 'usa' else 1), 'resultado anterior mudou')
            if iso != 'usa':
                exigir(b'slot: fim fora do arquivo' in antes.stdout+antes.stderr, 'recusa anterior inesperada')
            # Referência dos demais formatos: nunca usada para interpretar os lábios.
            normal = b[:t[53]] + bytes(t[-1]-t[53])
            (origem/nome).write_bytes(normal)
            subprocess.run([str(args.conv_anterior), '--saida', str(ref), str(origem), nome],
                           check=True, stdout=subprocess.DEVNULL)
            referencia = (ref/nome).read_bytes()
            saida = converter(b)
            exigir(converter(b, bits=True) == saida, 'mapas de bytes/bits diferentes')
            comparar(b, saida, referencia)
            cru, convertido = p/'cru.bin', p/'convertido.bin'
            cru.write_bytes(b)
            convertido.write_bytes(saida)
            x = subprocess.run([str(p/'labios-x86'), str(cru)], check=True, capture_output=True).stdout
            exigir(len(x.splitlines()) == 200, 'faltam lábios')
            for alvo, _, prefixo in leitores:
                arquivo = cru if alvo == 'x86' else convertido
                cmd = [*prefixo, str(p/('labios-'+alvo)), str(arquivo), '--guarda']
                y = subprocess.run(cmd, check=True, capture_output=True).stdout
                exigir(x == y, f'{iso}/{i}: leitor {alvo} diferente')
                (p/f'{iso}-{i}-{alvo}.txt').write_bytes(y)
            for pos in [253*4, max(campos), len(b)-1]:
                ruim = bytearray(saida)
                ruim[pos] ^= 1
                try:
                    comparar(b, ruim, referencia)
                except ValueError:
                    print(f'comparador recusou byte alterado em {pos}', flush=True)
                else:
                    raise ValueError('comparador aceitou byte alterado')
            if iso == 'mod2' and i == controle:
                ultimo = t[252] & ~3
                n, = struct.unpack_from('<H', b, ultimo+8)
                exigir(n == 1, 'controle da última chave mudou')
                # Sem a última chave, a função real tenta ler sua duração.
                for alvo, _, prefixo in leitores:
                    arquivo = cru if alvo == 'x86' else convertido
                    arquivo.write_bytes((b if alvo == 'x86' else saida)[:ultimo+16])
                    r = subprocess.run([*prefixo, str(p/('labios-'+alvo)), str(arquivo), '--guarda'],
                                       capture_output=True)
                    exigir(r.returncode in (-signal.SIGSEGV, 128+signal.SIGSEGV),
                           f'guarda {alvo}: retorno {r.returncode}')
                    print(f'{alvo}: guarda acusou última chave ausente', flush=True)
                cru.write_bytes(b)
                ruim = bytearray(saida)
                ruim[ultimo+16] ^= 1
                convertido.write_bytes(ruim)
                if args.ppc:
                    y = subprocess.run(['qemu-ppc', str(p/'labios-ppc'), str(convertido), '--guarda'],
                                       check=True, capture_output=True).stdout
                    exigir(x != y, 'leitor real aceitou última chave alterada')
                    print('leitor real recusou última chave alterada', flush=True)
            print(f'{iso}/{i}: versão anterior, arquivo inteiro, 200 lábios e guarda conformes', flush=True)
            total += 1

    b = (args.dados_mod2/f'pzs3us1/{controle:05d}.bin').read_bytes()
    t, _, _ = interpretar(b)
    ultimo = t[252] & ~3
    converter(b[:ultimo+16], motivo='chaves fora da área')
    converter(b[:ultimo+12], motivo='cabeçalho curto')
    for pos, valor, motivo in [(252*4, len(b)+1, 'início fora'),
                              (253*4, t[252]-1, 'fora de ordem'),
                              (53*4, t[52]-4, 'fora de ordem')]:
        ruim = bytearray(b)
        struct.pack_into('<I', ruim, pos, valor)
        converter(ruim, motivo=motivo)
    converter(b[:1015], motivo='tabela curta')
    for dados, ids, motivo in [(args.dados_mod1, casos['mod1']['inicio_fora'], 'início fora'),
                               (args.dados_mod1, casos['mod1']['cabecalho_curto'], 'cabeçalho curto'),
                               (args.dados_mod2, casos['mod2']['inicio_fora'], 'início fora')]:
        for i in ids:
            converter((dados/f'pzs3us1/{i:05d}.bin').read_bytes(), motivo=motivo)
    # Textos fora de ordem na tabela: eram recusados aqui; a receita estrita passou a aceitá-los (conversor global, item
    # dos textos fora de ordem), com a cobertura inteira, nos dois modos de marca.
    for i in casos['mod2']['fora_de_ordem']:
        original = (args.dados_mod2/f'pzs3us1/{i:05d}.bin').read_bytes()
        convertido = converter(original)
        exigir(converter(original, bits=True) == convertido, 'mapas de bytes/bits diferentes')
        print(f'{i:05d}: textos fora de ordem aceitos pela receita estrita', flush=True)
    # A posição do sentinela destas malhas tem prova integral própria.
    # O fim externo ausente não pode voltar a esconder sua aceitação.
    for i in casos['mod2']['sentinela_vif']:
        original = (args.dados_mod2/f'pzs3us1/{i:05d}.bin').read_bytes()
        convertido = converter(original)
        exigir(converter(original, bits=True) == convertido, 'mapas de bytes/bits diferentes')
        print(f'{i:05d}: fim externo e sentinela VIF aceitos', flush=True)
    # As caudas de textura destes três modelos já têm prova integral no
    # teste_dublagens_caudas_texturas.py. Exigir agora sua aceitação aqui;
    # o fim externo ausente continua sem autorizar pacotes inválidos.
    for i in casos['mod2']['cauda_textura']:
        original = (args.dados_mod2/f'pzs3us1/{i:05d}.bin').read_bytes()
        convertido = converter(original)
        exigir(converter(original, bits=True) == convertido, 'mapas de bytes/bits diferentes')
        print(f'{i:05d}: fim externo e cauda de textura aceitos', flush=True)
    # O campo final é um comparando, não um endereço desreferenciado.
    ruim = bytearray(b)
    struct.pack_into('<I', ruim, 253*4, 0xffffffff)
    saida = converter(ruim)
    exigir(saida[253*4:254*4] == b'\xff'*4, 'sentinela alterado')
    print(f'Fins: {total} arquivos, recusas antigas, leitores e negativos; tudo certo', flush=True)


if __name__ == '__main__':
    main()
