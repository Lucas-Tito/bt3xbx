#!/usr/bin/env python3
"""Confere os menus B14 de Duelo/Treino/Opções e os fundos da História no PC."""
import argparse
import ctypes
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho

ARQUIVOS = {448: 'bt4_menu_duelo', 453: 'bt4_menu_opcoes', 461: 'bt4_menu_treino_telas',
            **{i: 'bt4_menu_fundo_historia' for i in range(7, 12)}}
TELAS = {448: ('menu_duelo', 'bt4_selecao'), 453: ('bt4_opcoes',), 461: ('menu_treino', 'bt4_selecao')}


def direto(conv, bruto, formato, bits=False):
    buf = ctypes.create_string_buffer(bytes(bruto))
    marcas = ctypes.create_string_buffer((len(bruto) + 7) // 8 if bits else len(bruto))
    msg = ctypes.create_string_buffer(512)
    fn = conv.lib.Conv_FormatoBits if bits else conv.fn
    fn.argtypes = conv.fn.argtypes
    fn.restype = ctypes.c_int
    rc = fn(formato.encode(), b'tela.bin', buf, len(bruto), marcas, msg, 512)
    if rc != 1:
        raise ValueError(msg.value.decode(errors='replace'))
    m = marcas.raw[:(len(bruto) + 7) // 8 if bits else len(bruto)]
    if bits:
        assert all(m[i // 8] & (1 << (i % 8)) for i in range(len(bruto)))
    else:
        assert all(m)
    return buf.raw[:len(bruto)], m


def abrir(conv, blob, offset, ordem):
    raw, pack = struct.unpack_from(ordem + 'II', blob, offset)
    saida = ctypes.create_string_buffer(raw)
    fn = conv.lib.Conv_BpeAbrir
    fn.argtypes = [ctypes.c_char_p, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_ulong]
    assert fn(blob[offset + 8:offset + 8 + pack], pack, saida, raw) == 1, 'BPE não fecha'
    return saida.raw[:raw]


def novas_regioes(raw):
    """Partição dos campos novos, sem usar as marcas do conversor como oráculo."""
    ent = struct.unpack_from('<58I', raw, 4)
    partes = [(0, ent[0], 4)]
    for j in (39, 56):
        a, b = ent[j - 1:j + 1]
        n = struct.unpack_from('<I', raw, a)[0]
        partes.extend(((a, a + 4, 4), (a + 4, a + 16, 1), (a + 16, a + 16 + n * 4, 4)))
        if a + 16 + n * 4 < b:
            partes.append((a + 16 + n * 4, b, 1))
    for j in (41, 42):
        a, b = ent[j - 1:j + 1]
        n = struct.unpack_from('<I', raw, a)[0]
        partes.extend(((a, a + 4, 4), (a + 4, a + 16, 1), (a + 16, a + 16 + n * 36, 4)))
        if a + 16 + n * 36 < b:
            partes.append((a + 16 + n * 36, b, 1))
    for j in (45, 46, 57):
        a, b = ent[j - 1:j + 1]
        n = struct.unpack_from('<I', raw, a)[0]
        sub = struct.unpack_from('<' + str(n + 1) + 'I', raw, a + 4)
        partes.append((a, a + sub[0], 4))
        if j == 57:
            for x, y in zip(sub, sub[1:]):
                x += a; y += a
                e = struct.unpack_from('<9I', raw, x + 4)
                partes.append((x, x + e[0], 4))
                partes.append((x + e[0], y, 2))
    return partes


def iguais(a, b):
    if a != b:
        raise ValueError('conteúdo diferente ou ainda little-endian')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--mapa', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    recusas = provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-menus-selecao-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos = {}
        folhas = {}
        selecao = None
        for i, formato in ARQUIVOS.items():
            assert receita(1, i, 0) == formato
            rel = f'pzs4us1/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            convertido, marcas = conv.converter(bruto, formato, rel)
            positivos[rel] = convertido
            if i in TELAS:
                n = struct.unpack_from('<I', bruto)[0]
                ent = struct.unpack_from('<' + str(n + 1) + 'I', bruto, 4)
                tipos = TELAS[i]
            else:
                ent = (0,)
                tipos = ('bt4_fundo_historia_tela',)
            for j, f in enumerate(tipos):
                raw = abrir(conv, bruto, ent[j], '<')
                esperado, m = direto(conv, raw, f)
                iguais(abrir(conv, convertido, ent[j], '>'), esperado)
                assert direto(conv, raw, f, bits=True)[0] == esperado
                folhas[(rel, j)] = (f, raw, esperado, m)
                if f == 'bt4_selecao' and selecao is None:
                    selecao = (raw, esperado, m)
            print('CONFORME arquivo e conteúdo', rel, formato, flush=True)
        assert selecao is not None
        raw, convertido, marcas = selecao
        for x, y, w in novas_regioes(raw):
            trecho(raw, convertido, marcas, x, y, w)
            for tipo in ('byte', 'marca'):
                saida, m = bytearray(convertido), bytearray(marcas)
                if tipo == 'byte':
                    saida[x] ^= 1
                else:
                    m[x] = 8
                try:
                    trecho(raw, saida, m, x, y, w)
                except ValueError:
                    provas += 1
                else:
                    raise AssertionError('prova adulterada aceita')
                trecho(raw, convertido, marcas, x, y, w)
        ent = struct.unpack_from('<58I', raw, 4)
        estragos = []
        simples = next(ent[41] + 16 + i * 36 for i in range(struct.unpack_from('<I', raw, ent[41])[0])
                       if struct.unpack_from('<I', raw, ent[41] + 20 + i * 36)[0] == 0)
        for o, v, nome in (
            (0, 56, 'seção 57 ausente'),
            (ent[38] + 16, 99, 'estágio fora da tabela'),
            (ent[55] + 16, 256, 'música fora do perfil'),
            (simples, 250, 'personagem fora do perfil'),
            (ent[41] + 24, 250, 'forma fora do perfil'),
            (ent[41] + 20, 8, 'mais de sete formas'),
            (ent[44], 249, 'fichas sem os 250 registros'),
            (ent[45], 98, 'ícones sem as 99 posições'),
            (ent[56], 248, 'nomes de traje sem as 249 tabelas')):
            ruim = bytearray(raw)
            struct.pack_into('<I', ruim, o, v)
            estragos.append((nome, ruim))
        # O filme 32 termina depois da raiz e de um byte nulo, sem tag 0.
        filme = raw[ent[31]:ent[32]]
        try:
            # A receita USA da seleção continua recusando a estrutura B14.
            direto(conv, raw, 'menu_selecao')
        except ValueError:
            recusas += 1
        else:
            raise AssertionError('seleção B14 aceita na USA')
        r = bytearray(raw); r[ent[32] - 1] = 1; estragos.append(('cauda da raiz Flash não nula', r))
        r = bytearray(raw); r[ent[31]:ent[31] + 3] = b'XXX'; estragos.append(('Flash sem FOD', r))
        # As tabelas de texto do nome de traje também são validadas.
        primeiro = ent[56] + struct.unpack_from('<I', raw, ent[56] + 4)[0]
        r = bytearray(raw); struct.pack_into('<I', r, primeiro, 7); estragos.append(('traje sem oito textos', r))
        for nome, ruim in estragos:
            try:
                direto(conv, ruim, 'bt4_selecao')
            except ValueError as e:
                recusas += 1
                print('RECUSOU seleção', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert direto(conv, raw, 'bt4_selecao') == (convertido, marcas)
        # O verificador de conteúdo recusa a receita antiga, que troca só
        # a tabela e os cabeçalhos BPE, sem converter a tela descomprimida.
        for i in (448, 453, 461):
            rel = f'pzs4us1/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            antigo = conv.converter(bruto, 'menu_pacote', rel)[0]
            inicio = struct.unpack_from('<I', bruto, 4)[0]
            esperado = folhas[(rel, 0)][2]
            try:
                iguais(abrir(conv, antigo, inicio, '>'), esperado)
            except ValueError:
                recusas += 1
                print('RECUSOU receita antiga sem conteúdo', rel, flush=True)
            else:
                raise AssertionError('verificador aceitou conteúdo cru')
            iguais(abrir(conv, positivos[rel], inicio, '>'), esperado)
        # BPE inválido é recusado antes de haver saída utilizável.
        base = (a.dados/'pzs4us1/00448.bin').read_bytes()
        for off, v, nome in ((0, 3, 'contagem externa'), (32, 0x1000001, 'limite do preparo PC'),
                             (36, len(base), 'fluxo além da seção')):
            ruim = bytearray(base); struct.pack_into('<I', ruim, off, v)
            try:
                conv.converter(ruim, 'bt4_menu_duelo', 'pzs4us1/00448.bin')
            except ValueError as e:
                recusas += 1
                print('RECUSOU arquivo', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(base, 'bt4_menu_duelo', 'pzs4us1/00448.bin')[0] == positivos['pzs4us1/00448.bin']
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            for rel, esperado in positivos.items():
                f = ARQUIVOS[int(Path(rel).stem)]
                corpo, cauda = sem_cauda((a.dados/rel).read_bytes(), f)
                entrada = saida/'entrada'/rel; entrada.parent.mkdir(parents=True, exist_ok=True); entrada.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', f,
                          '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=1800)
                    assert r.returncode == 0, (v, rel, r.stdout)
                    assert (saida/v/rel).read_bytes() + cauda == esperado, (v, rel)
                print('CONFORME PC/PPC arquivo', rel, flush=True)
            # A ferramenta usa o contêiner original e o nome real do rastreio.
            rel = 'pzs4us1/00448.bin@0xADC10#bpe'
            for v in ('pc', 'ppc'):
                cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_selecao']
                if a.mapa and v == 'pc':
                    cmd += ['--mapa', str(a.mapa)]
                r = subprocess.run(cmd + [str(a.dados), rel], capture_output=True, text=True, timeout=1800)
                (saida/(v+'-selecao-mapa.log')).write_text(r.stdout + r.stderr)
                assert r.returncode == 0, (v, r.stdout)
            # Um estrago na tabela passa diretamente às duas ferramentas C.
            rel = 'negativos/selecao.bin'
            entrada = saida/'entrada'/rel; entrada.parent.mkdir(exist_ok=True)
            for nome, ruim in estragos:
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_selecao',
                          '--saida', str(saida/(v+'-negativo')), str(saida/'entrada'), rel]
                    for bruto, rc in ((ruim, 1), (raw, 0)):
                        entrada.write_bytes(bruto)
                        r = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
                        assert r.returncode == rc, (v, nome, r.stdout)
                        if rc == 0:
                            assert (saida/(v+'-negativo')/rel).read_bytes() == convertido
                print('RECUSOU PC/PPC e restaurou', nome, flush=True)
        print(f'== tudo certo: oito arquivos e seus conteúdos; {recusas} recusas; {provas} provas adulteradas; '
              'bytes e bits iguais; positivos restaurados', flush=True)


if __name__ == '__main__':
    main()
