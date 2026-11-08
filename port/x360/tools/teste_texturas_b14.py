#!/usr/bin/env python3
"""Confere os TexFile B14 com pacotes antigos, a entrada 52 e os vãos do cenário.

Prova, sobre cópias, as regiões que nenhum leitor B14 alcança (MIPS do
SLUS_219.78 e do DBZP.BIN, citados em personagem.c e cenario.c): pacotes de
imagem que nenhum registro aponta, a entrada 52 com a 26 vazia, a palavra
antiga no alinhamento da lista de partes da árvore e as malhas de colisão
sem referência. Os negativos mostram que o resto continua conferido.
"""
import argparse
import ctypes
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, identificar, receita
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

PERSONAGEM = {2271: 14, 2275: 14, 2448: 13, 2451: 13, 2455: 13, 2809: 12, 2812: 12,
              2931: 12, 2935: 12, 3304: 12, 3308: 12, 3709: 12, 3778: 12,
              2557: 52, 3094: 52, 3095: 52}
CENARIO = (1546, 1547, 1579, 1583, 1594, 1600, 1645, 1646, 1678, 1682, 1693, 1699)
# A entrada 6 passa a converter; a recusa seguinte é outra (malha rolante).
CONTINUA = {'pzs4us1/01560.bin': 'entrada 7: byte 0x43E5E0 não reconhecido (não é enchimento) [entrada 7]'}
FAMILIA = re.compile(r'^texturas(: byte| em 0x)')
U32 = lambda d, p: struct.unpack_from('<I', d, p)[0]  # noqa: E731


def tabela(bruto, base=0):
    n = U32(bruto, base)
    return [base + U32(bruto, base + 4 * i) for i in range(1, n + 2)]


def particao(partes, a, b):
    """Ordena intervalos vivos e completa os vãos com largura 1; devolve também os vãos."""
    fim = a
    saida, vaos = [], []
    for x, y, w in sorted(set(partes)):
        if not fim <= x < y <= b:
            raise ValueError('partição sobreposta ou fora')
        if fim < x:
            vaos.append((fim, x))
        saida.append((x, y, w))
        fim = y
    if fim < b:
        vaos.append((fim, b))
    return sorted(saida + [(x, y, 1) for x, y in vaos]), vaos


def regioes_texfile(bruto, a, b, vaos=False):
    """TexFile com base em a: cabeçalho, registros e pacotes; o resto em bytes."""
    n, ent = U32(bruto, a), U32(bruto, a + 4)
    partes = [(a, a + 0x14, 4)]
    pacotes = set()
    for i in range(n):
        e = a + ent * 4 + i * 0x40
        partes += [(e, e + 0x28, 4), (e + 0x28, e + 0x30, 1), (e + 0x30, e + 0x38, 8), (e + 0x38, e + 0x40, 4)]
        for k in (0, 1):
            ofs, tam = U32(bruto, e + k * 4), U32(bruto, e + 8 + k * 4)
            if ofs:
                pacotes.add((a + ofs * 4, tam))
    for p, tam in pacotes:
        partes += [(p, p + 0x60, 4), (p + 0x60, p + tam - 0x20, 1), (p + tam - 0x20, p + tam, 4)]
    regioes, livres = particao(partes, a, b)
    return livres if vaos else regioes


def lacunas_texfile(bruto, a, b):
    """O que nenhum registro aponta e não é zero: pacotes antigos do B14."""
    return [(x, y) for x, y in regioes_texfile(bruto, a, b, vaos=True) if any(bruto[x:y])]


def malhas_referidas(bruto, a):
    h = struct.unpack_from('<24I', bruto, a)
    refs = set()
    for i in range(h[14]):
        z = a + h[15] * 4 + i * 0x40
        refs.add(U32(bruto, z + 4))
        for r in range(U32(bruto, z + 0x14)):
            refs.add(U32(bruto, a + U32(bruto, z + 0x18) * 4 + r * 16 + 8))
    return refs - {0}


def orfas(bruto, a, b):
    """Malhas de colisão de forma exata (§4.9) que nenhuma zona aponta."""
    refs = malhas_referidas(bruto, a)
    achadas = []
    p = a
    while p + 0x30 <= b:
        nn, npol, z, no, po, vo = struct.unpack_from('<6I', bruto, p)
        rel = (p - a) // 4
        if (npol and nn == 2 * npol - 1 and z == 0 and vo == rel + 12 and po > vo and no == po + npol * 8
                and rel not in refs and a + no * 4 + nn * 32 <= b):
            fim = a + no * 4 + nn * 32
            achadas.append((p, fim))
            p = fim
        else:
            p += 16
    return achadas


def lista_raiz(bruto, a):
    h = struct.unpack_from('<24I', bruto, a)
    c = a + h[20] * 4
    n, partes = U32(bruto, c + 0x38), U32(bruto, c + 0x3C)
    fim = a + partes * 4 + n * 4
    return fim, (fim + 15) & ~15


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path, help='pasta nova para a comparação PC x PPC (rodar dentro do vez.sh)')
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='b14-texturas-', dir=Path.home()) as tmp:
        lib = Path(tmp) / 'conv.so'
        construir(lib)
        conv = Conversor(lib)
        bits_fn = conv.lib.Conv_FormatoBits
        bits_fn.argtypes = conv.fn.argtypes
        bits_fn.restype = ctypes.c_int

        def converter(bruto, formato, rel):
            convertido, marcas = conv.converter(bruto, formato, rel)
            corpo, cauda = sem_cauda(bruto, formato)
            buf = ctypes.create_string_buffer(corpo)
            bits = ctypes.create_string_buffer((len(corpo) + 7) // 8)
            msg = ctypes.create_string_buffer(512)
            assert bits_fn(formato.encode(), rel.encode(), buf, len(corpo), bits, msg, 512) == 1, msg.value
            assert buf.raw[:len(corpo)] + cauda == convertido
            assert all(v == 255 for v in bits.raw[:len(corpo) // 8])
            assert all(bits.raw[i // 8] & (1 << (i % 8)) for i in range(len(corpo) // 8 * 8, len(corpo)))
            assert len(convertido) == len(bruto) and all(marcas)
            return convertido, marcas

        def recusar(bruto, formato, rel, nome, mensagem):
            nonlocal recusas
            try:
                conv.converter(bruto, formato, rel)
            except ValueError as erro:
                assert mensagem in str(erro), (nome, str(erro))
                recusas += 1
                print('RECUSOU', nome, ':', erro, flush=True)
            else:
                raise AssertionError('aceitou estrago: ' + nome)

        def provar(bruto, positivo, regioes):
            nonlocal provas
            for x, y, w in regioes:
                trecho(bruto, *positivo, x, y, w)
            for x, y, w in (regioes[0], regioes[len(regioes) // 2], regioes[-1]):
                for tipo in ('byte', 'marca'):
                    saida, marcas = map(bytearray, positivo)
                    if tipo == 'byte':
                        saida[x] ^= 1
                    else:
                        marcas[x] = 8 if w != 8 else 4
                    try:
                        trecho(bruto, saida, marcas, x, y, w)
                    except ValueError:
                        provas += 1
                    else:
                        raise AssertionError('prova adulterada aceita')
                trecho(bruto, *positivo, x, y, w)

        positivos = {}
        # 1. Modelos: TexFile com pacotes antigos (12, 13, 14) e a 52 sem a 26.
        for indice, entrada in PERSONAGEM.items():
            rel = f'pzs4us2/{indice:05d}.bin'
            bruto = (a.dados / rel).read_bytes()
            ent = tabela(bruto)
            ini, fim = ent[entrada - 1], ent[entrada]
            com26 = ent[25] != ent[26]
            positivo = converter(bruto, 'bt4_personagem', rel)
            positivos[rel] = positivo
            if entrada == 52:
                assert not com26 and bruto[ini:ini + 2] != b'\xff\xfe'
                regioes = [(ini, fim, 1)]
                antigas = [(ini, fim)]
            else:
                assert entrada != 14 or not com26
                regioes = regioes_texfile(bruto, ini, fim)
                antigas = lacunas_texfile(bruto, ini, fim)
                assert antigas, rel
            provar(bruto, positivo, regioes)
            print('CONFORME', rel, 'entrada', entrada, '26' if com26 else 'sem 26',
                  'antigos', ' '.join(f'{x:#x}+{y - x:#x}' for x, y in antigas), flush=True)

        # 2. Cenários: palavra antiga após a lista da raiz e malhas de colisão órfãs.
        for indice in CENARIO:
            rel = f'pzs4us1/{indice:05d}.bin'
            bruto = (a.dados / rel).read_bytes()
            ini, fim = tabela(bruto)[0:2]
            positivo = converter(bruto, 'bt4_cenario', rel)
            positivos[rel] = positivo
            fl, lim = lista_raiz(bruto, ini)
            achadas = orfas(bruto, ini, fim)
            regioes = [(fl, lim, 1)] if any(bruto[fl:lim]) else []
            regioes += [(x, y, 1) for x, y in achadas]
            assert regioes, rel
            palavras = {U32(bruto, q) for q in range(0, len(bruto) - 3, 4)}
            for x, y in achadas:
                # Nenhuma palavra do recurso tem o deslocamento da órfã.
                assert (x - ini) // 4 not in palavras and x - ini not in palavras, (rel, hex(x))
            # Uma malha referida continua em palavras: a órfã é só a sem referência.
            viva = ini + 4 * min(malhas_referidas(bruto, ini))
            trecho(bruto, *positivo, viva, viva + 0x30, 4)
            provar(bruto, positivo, regioes)
            print('CONFORME', rel, 'vão da raiz', f'{fl:#x}..{lim:#x}', 'malhas órfãs', len(achadas), flush=True)
        assert sum(len(orfas((a.dados / f'pzs4us1/{i:05d}.bin').read_bytes(), 0x70, 0x69F2B0))
                   for i in (1600, 1699)) == 126

        # 3. A entrada 6 do 01560 converte; o recurso para na entrada 7.
        rel = 'pzs4us1/01560.bin'
        bruto = (a.dados / rel).read_bytes()
        corpo, _ = sem_cauda(bruto, 'bt4_cenario')
        buf = ctypes.create_string_buffer(corpo)
        marcas = ctypes.create_string_buffer(len(corpo))
        msg = ctypes.create_string_buffer(512)
        assert conv.fn(b'bt4_cenario', rel.encode(), buf, len(corpo), marcas, msg, 512) == -1
        assert msg.value.decode() == CONTINUA[rel], msg.value.decode()
        e6, e7 = tabela(bruto)[5:7]
        vivos = regioes_texfile(bruto, e6, e7)
        assert vivos[-1] == (0x43E5A0, e7, 1) and any(bruto[0x43E5A0:e7])
        trecho(bruto, buf.raw, marcas.raw, 0x43E5A0, e7, 1)
        recusas += 1
        print('CONTINUA RECUSADO', rel, ':', msg.value.decode(), '; entrada 6 conforme', flush=True)

        # 4. Negativos em cópias, cada um seguido do positivo restaurado.
        rel = 'pzs4us2/02809.bin'
        bom = (a.dados / rel).read_bytes()
        ent = tabela(bom)
        t12, t52 = ent[11], ent[51]
        e0 = t12 + U32(bom, t12 + 4) * 4
        for off, valor, nome, mensagem in (
                (t12, 0xFFFF, 'contagem de registros excessiva', 'registros em'),
                (e0 + 8, U32(bom, e0 + 8) + 16, 'pacote maior que o DIRECT', 'DIRECT não cobre'),
                (e0, U32(bom, e0) + 1, 'pacote desalinhado', 'pacote de imagem'),
                (t52, 0x6C646D70, 'olhos da 52 sem TexFile com a 26 presente', 'registros em')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, valor)
            recusar(bytes(ruim), 'bt4_personagem', rel, nome, mensagem)
            assert converter(bom, 'bt4_personagem', rel) == positivos[rel]
        # Com a 26 presente, a boca 14 continua exigindo zero (GetFaceTexture lê o registro 1).
        rel14 = None
        for i in range(2250, 3355):
            r = f'pzs4us2/{i:05d}.bin'
            d = (a.dados / r).read_bytes()
            if len(d) < 0x100 or U32(d, 0) not in (52, 252) or tabela(d)[-1] > len(d):
                continue
            t = tabela(d)
            if t[25] != t[26] and t[13] != t[14]:
                zeros = [x for x, y in regioes_texfile(d, t[13], t[14], vaos=True) if not any(d[x:y])]
                if zeros:
                    rel14, d14, z14 = r, d, zeros[-1]
                    break
        assert rel14, 'sem modelo com a 26 e boca 14'
        positivo14 = converter(d14, 'bt4_personagem', rel14)
        ruim = bytearray(d14)
        ruim[z14] = 0x5A
        recusar(bytes(ruim), 'bt4_personagem', rel14, 'byte antigo na boca 14 com a 26', 'texturas: byte')
        assert converter(d14, 'bt4_personagem', rel14) == positivo14
        # Sem a 26, o mesmo tipo de byte na boca 14 é preservado.
        rel = 'pzs4us2/02271.bin'
        bom = (a.dados / rel).read_bytes()
        x, _ = lacunas_texfile(bom, *tabela(bom)[13:15])[0]
        copia = bytearray(bom)
        copia[x + 0x40] ^= 0x5A
        conv_copia = converter(bytes(copia), 'bt4_personagem', rel)
        trecho(bytes(copia), *conv_copia, x + 0x40, x + 0x41, 1)
        assert converter(bom, 'bt4_personagem', rel) == positivos[rel]
        # O Conv_TexFile das receitas USA (aqui pela menu_texfile) continua recusando o pacote antigo.
        ini, fim = tabela(bom)[13:15]
        pedaco = bom[ini:fim]
        buf = ctypes.create_string_buffer(pedaco)
        m = ctypes.create_string_buffer(len(pedaco))
        msg = ctypes.create_string_buffer(512)
        assert conv.fn(b'menu_texfile', rel.encode(), buf, len(pedaco), m, msg, 512) == -1
        assert 'texturas: byte' in msg.value.decode(), msg.value
        recusas += 1
        print('RECUSOU Conv_TexFile da USA no mesmo TexFile:', msg.value.decode(), flush=True)

        rel = 'pzs4us1/01546.bin'
        bom = (a.dados / rel).read_bytes()
        for off, nome, mensagem in (
                (0x2E8884, 'byte fora do vão da árvore', 'entrada 1: byte 0x2E8884 não reconhecido (não é enchimento)'),
                (0x2E8880, 'palavra alinhada sem forma de malha', 'nem malha de colisão órfã')):
            ruim = bytearray(bom)
            ruim[off] = 1
            recusar(bytes(ruim), 'bt4_cenario', rel, nome, mensagem)
            assert converter(bom, 'bt4_cenario', rel) == positivos[rel]
        rel = 'pzs4us1/01600.bin'
        bom = (a.dados / rel).read_bytes()
        ini = tabela(bom)[0]
        o, _ = orfas(bom, ini, tabela(bom)[1])[0]
        nn, npol, _, no, po, vo = struct.unpack_from('<6I', bom, o)
        estragos = []
        for off, valor, nome, mensagem in (
                (o, nn + 1, 'nós diferentes de 2 x polígonos - 1', 'nem malha de colisão órfã'),
                (o + 0x14, vo + 4, 'vértices longe do cabeçalho', 'nem malha de colisão órfã'),
                (o + 0x0C, no + 8, 'nós longe dos polígonos', 'nem malha de colisão órfã'),
                (ini + po * 4 + 4, (po - vo) // 4, 'polígono com vértice além', 'vértice'),
                (ini + no * 4 + 0x18, nn, 'nó com filho além', 'fora')):
            ruim = bytearray(bom)
            struct.pack_into('<I', ruim, off, valor)
            estragos.append((nome, bytes(ruim)))
            recusar(bytes(ruim), 'bt4_cenario', rel, nome, mensagem)
            assert converter(bom, 'bt4_cenario', rel) == positivos[rel]
        rel6 = 'pzs4us1/01560.bin'
        ruim = bytearray((a.dados / rel6).read_bytes())
        struct.pack_into('<I', ruim, tabela(bytes(ruim))[5], 0xFFFF)
        recusar(bytes(ruim), 'bt4_cenario', rel6, 'contagem excessiva na entrada 6', 'registros em')

        # 5. Varredura: a família de recusas "texturas" some dos modelos e cenários.
        trajes = identificar(a.dados)
        fim_modelos = 2250 + 2 * sum(trajes)
        restantes = {}
        for vol, n in ((1, 3400), (2, 32775)):
            for i in range(n):
                formato = receita(vol, i, fim_modelos)
                if formato not in ('bt4_personagem', 'bt4_cenario'):
                    continue
                r = f'pzs4us{vol}/{i:05d}.bin'
                d = (a.dados / r).read_bytes()
                if not any(d):
                    continue
                try:
                    conv.converter(d, formato, r)
                except ValueError as erro:
                    restantes[r] = str(erro)
        familia = sorted(r for r, m in restantes.items() if FAMILIA.match(m))
        assert not familia, familia
        assert all(r not in restantes for r in positivos), [r for r in positivos if r in restantes]
        assert restantes.get('pzs4us1/01560.bin') == CONTINUA['pzs4us1/01560.bin']
        print(f'VARREDURA: {len(restantes)} recusas restantes em modelos e cenários, nenhuma da família texturas; '
              f'01560 segue recusado na entrada 7', flush=True)

        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz / 'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida / ('conv_' + v))] + fontes, check=True)
            casos = [(r, 'bt4_personagem' if 'us2' in r else 'bt4_cenario', (a.dados / r).read_bytes(), 0)
                     for r in ('pzs4us2/02809.bin', 'pzs4us2/02271.bin', 'pzs4us2/02448.bin', 'pzs4us2/02557.bin',
                               'pzs4us2/03778.bin', 'pzs4us1/01546.bin', 'pzs4us1/01594.bin', 'pzs4us1/01600.bin')]
            casos += [(f'negativos/{i:02d}.bin', 'bt4_cenario', b, 1) for i, (_, b) in enumerate(estragos[:2])]
            for caminho, formato, bruto, rc in casos:
                corpo, cauda = sem_cauda(bruto, formato)
                e = saida / 'entrada' / caminho
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida / ('conv_' + v)), '--formato', formato,
                                                                 '--saida', str(saida / v), str(saida / 'entrada'), caminho]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
                    assert r.returncode == rc, (v, caminho, r.returncode, r.stdout, r.stderr)
                    if rc == 0:
                        assert (saida / v / caminho).read_bytes() + cauda == positivos[caminho][0], (v, caminho)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', caminho, flush=True)
    print(f'== tudo certo: {len(PERSONAGEM)} modelos e {len(CENARIO)} cenários convertidos; 01560 recusado na '
          f'entrada 7; {recusas} recusas; {provas} provas adulteradas; bytes e bits iguais; positivos restaurados',
          flush=True)


if __name__ == '__main__':
    main()
