#!/usr/bin/env python3
"""Confere os oito menus B14 de Torneio, Ultimate Battle, História, Referência, Shenlong e Disc Fusion.

Os oito arquivos convertem e recomprimem; cada tela sai igual à conversão direta, em bytes e em bits; as receitas
USA recusam as telas B14 e, nos conteúdos USA, saem iguais à biblioteca da revisão --base; cada estrago é recusado
e o positivo restaurado sai igual. Com --ppc, a ferramenta C89 do PC e a da PPC (qemu-ppc) saem iguais.
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho
from teste_menus_selecao_b14 import abrir, direto, iguais

ARQUIVOS = {450: 'bt4_menu_torneio', 451: 'bt4_menu_ub', 460: 'bt4_menu_historia', 463: 'bt4_menu_ref',
            472: 'bt4_menu_desejo', 474: 'bt4_menu_sim_dia', 475: 'bt4_menu_ranking', 476: 'bt4_menu_cursos'}
INTEIROS = {'bt4_menu_sim_dia', 'bt4_menu_ranking', 'bt4_menu_cursos'}
TELAS = {450: ('menu_tourmenu', 'bt4_entrysel'),
         451: ('menu_ub_menu', 'bt4_ub_selecao', 'menu_ub_resultado', 'bt4_ubsel', 'bt4_sim_inicio',
               'menu_discfusion'),
         460: ('bt4_hist_sagas', 'menu_hist_lista', 'menu_hist_resultado', 'menu_hist_save'),
         463: ('bt4_charref',), 472: (None, 'menu_shenlong'),
         474: ('bt4_sim_dia',), 475: ('bt4_ub_ranking',), 476: ('bt4_ub_cursos',)}
USA = {'bt4_entrysel': 'menu_entrysel', 'bt4_ub_selecao': 'menu_ub_selecao', 'bt4_ubsel': 'menu_ubsel',
       'bt4_sim_inicio': 'menu_sim_inicio', 'bt4_hist_sagas': 'menu_hist_sagas', 'bt4_charref': 'menu_charref',
       'bt4_sim_dia': 'menu_sim_dia', 'bt4_ub_ranking': 'menu_ub_ranking', 'bt4_ub_cursos': 'menu_ub_cursos'}
# Onde cada formato USA que ganhou variante B14 está na USA: arquivo e seção (0: o BPE inteiro).
NA_USA = {'menu_entrysel': (450, 2), 'menu_ub_selecao': (451, 2), 'menu_ubsel': (451, 4),
          'menu_sim_inicio': (451, 5), 'menu_hist_sagas': (460, 1), 'menu_charref': (463, 1),
          'menu_sim_dia': (474, 0), 'menu_ub_ranking': (475, 0), 'menu_ub_cursos': (476, 0)}


def entradas(raw):
    n = struct.unpack_from('<I', raw)[0]
    return struct.unpack_from('<' + str(n + 1) + 'I', raw, 4)


def sec(raw, k):
    e = entradas(raw)
    return e[k - 1], e[k]


def u32(raw, o):
    return struct.unpack_from('<I', raw, o)[0]


def com(raw, *trocas):
    """cópia com palavras trocadas: (deslocamento, valor, formato)"""
    r = bytearray(raw)
    for o, v, f in trocas:
        struct.pack_into('<' + f, r, o, v)
    return r


def textos_curtos(raw, k, n):
    """tabela de textos da seção k com n linhas em vez de n + 1, a tabela continua coerente"""
    x, _ = sec(raw, k)
    assert u32(raw, x) == n + 1
    return com(raw, (x, n, 'I'), (x + (n + 1) * 4, u32(raw, x + (n + 2) * 4), 'I'))


def estragos(tipo, raw):
    """(nome, cópia estragada) de cada tela B14; todos têm de ser recusados"""
    s = lambda k: sec(raw, k)[0]
    if tipo == 'bt4_entrysel':
        x40 = s(40)
        filme = bytearray(raw)
        filme[sec(raw, 16)[1] - 1] = 1
        return [('fichas sem os 250 registros', com(raw, (s(32), 249, 'I'))),
                ('nomes de traje sem as 249 tabelas', com(raw, (x40, 248, 'I'))),
                ('traje sem oito textos', com(raw, (x40 + u32(raw, x40 + 4), 7, 'I'))),
                ('seção 40 ausente', com(raw, (0, 39, 'I'))),
                ('nomes com 249 linhas', textos_curtos(raw, 30, 249)),
                ('forma 250 fora do perfil', com(raw, (s(29) + 20, 1, 'I'), (s(29) + 24, 250, 'I'))),
                ('filme 16 com sobra depois da raiz', filme)]
    if tipo == 'bt4_ub_selecao':
        m = s(10)
        k0 = next(i for i in range(100) if struct.unpack_from('<H', raw, m + i * 0x34 + 0x18)[0] != 9)
        return [('adversário 250 fora do perfil', com(raw, (s(11), 250, 'I'))),
                ('estágio 99 fora das posições', com(raw, (m + 0xC, 99, 'I'))),
                ('kind 8 sem lutadores', com(raw, (m + 0x18, 8, 'H'))),
                ('kind 11 fora da tabela de saltos', com(raw, (m + 0x18, 11, 'H'))),
                ('roteiro num kind que não o lê', com(raw, (m + k0 * 0x34 + 0x1A, 5, 'H'))),
                ('fichas sem os 250 registros', com(raw, (s(15), 249, 'I')))]
    if tipo == 'bt4_ubsel':
        filme = bytearray(raw)
        filme[sec(raw, 17)[1] - 1] = 1
        return [('seção 35 ausente', com(raw, (0, 34, 'I'))),
                ('nomes de traje sem as 249 tabelas', com(raw, (s(35), 248, 'I'))),
                ('fichas sem os 250 registros', com(raw, (s(27), 249, 'I'))),
                ('nomes com 249 linhas', textos_curtos(raw, 28, 249)),
                ('filme 17 com sobra depois da raiz', filme)]
    if tipo == 'bt4_sim_inicio':
        return [('fichas sem os 250 registros', com(raw, (s(7), 249, 'I')))]
    if tipo == 'bt4_hist_sagas':
        e = entradas(raw)
        return [('seção 34 com bytes', com(raw, (4 + 33 * 4, e[33] - 4, 'I')))]
    if tipo == 'bt4_charref':
        return [('tabela 17 além das 227 entradas', com(raw, (s(17) + 227 * 4, 1, 'I'))),
                ('comentário de duas falas além das legendas', com(raw, (s(28) + 183 * 4, 2, 'I'))),
                ('nomes com 249 linhas', textos_curtos(raw, 22, 249))]
    if tipo == 'bt4_sim_dia':
        return [('retrato do lutador sem registro', com(raw, (s(8), 0, 'I'))),
                ('adversário 250 sem retrato', com(raw, (s(26), 250, 'I')))]
    if tipo == 'bt4_ub_ranking':
        x11, y11 = sec(raw, 11)
        assert y11 - x11 > 37 * 0x2C
        return [('lutador 250 fora do perfil', com(raw, (s(10), 250, 'I'))),
                ('fichas sem os 250 registros', com(raw, (s(6), 249, 'I'))),
                ('nomes com 249 linhas', textos_curtos(raw, 14, 249)),
                ('sobra dos intrusos não nula', com(raw, (x11 + 37 * 0x2C, 1, 'B')))]
    if tipo == 'bt4_ub_cursos':
        return [('lutador 250 fora do perfil', com(raw, (s(9), 250, 'I'))),
                ('fichas sem os 250 registros', com(raw, (s(6), 249, 'I')))]
    return []


def regioes(tipo, raw):
    """trechos novos com a largura esperada, sem usar as marcas do conversor como oráculo"""
    partes = []
    if tipo in {'bt4_entrysel', 'bt4_ubsel', 'bt4_sim_inicio', 'bt4_ub_selecao', 'bt4_ub_ranking', 'bt4_ub_cursos'}:
        k = {'bt4_entrysel': 32, 'bt4_ubsel': 27, 'bt4_sim_inicio': 7, 'bt4_ub_selecao': 15,
             'bt4_ub_ranking': 6, 'bt4_ub_cursos': 6}[tipo]
        x, _ = sec(raw, k)
        assert u32(raw, x) == 250
        partes.append((x, x + u32(raw, x + 4), 4))
    if tipo in {'bt4_entrysel', 'bt4_ubsel'}:
        x, _ = sec(raw, 40 if tipo == 'bt4_entrysel' else 35)
        n = u32(raw, x)
        sub = struct.unpack_from('<' + str(n + 1) + 'I', raw, x + 4)
        partes.append((x, x + sub[0], 4))
        for p, q in zip(sub, sub[1:]):
            e = u32(raw, x + p + 4)
            partes.extend(((x + p, x + p + e, 4), (x + p + e, x + q, 2)))
    if tipo == 'bt4_ub_selecao':
        m = sec(raw, 10)[0]
        for i in range(100):
            partes.append((m + i * 0x34 + 0x18, m + i * 0x34 + 0x1C, 2))
    if tipo == 'bt4_ub_ranking':
        x, y = sec(raw, 10)
        partes.extend(((x, x + 99 * 0x2C, 4), (x + 99 * 0x2C, y, 1)))
    if tipo == 'bt4_charref':
        x, y = sec(raw, 28)
        partes.extend(((x, x + 227 * 4, 4), (x + 227 * 4, y, 1)))
    if tipo == 'bt4_sim_dia':
        x, _ = sec(raw, 8)
        assert u32(raw, x) == 1
    return partes


def biblioteca_base(raiz, rev, destino):
    fontes = destino/'fontes'
    fontes.mkdir()
    arq = subprocess.run(['git', '-C', str(raiz), 'archive', rev, 'port/x360/conv'], check=True,
                         capture_output=True).stdout
    subprocess.run(['tar', '-x', '-C', str(fontes)], input=arq, check=True)
    lista = sorted(str(p) for p in (fontes/'port/x360/conv').glob('*.c') if p.stem not in {'conv_jogo', 'conv_tool'})
    lib = destino/'base.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-std=c89', '-O2', '-Wall', '-o', str(lib)] + lista, check=True)
    return Conversor(lib)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--usa', type=Path, default=Path('/srv/bt3/dados/gamedata'))
    p.add_argument('--base', default='384ceced', help='revisão anterior às receitas destes oito menus')
    p.add_argument('--ppc', type=Path)
    p.add_argument('--grupo', type=int, choices=range(4))
    a = p.parse_args()
    arquivos = {i: f for j, (i, f) in enumerate(ARQUIVOS.items()) if a.grupo is None or j % 4 == a.grupo}
    raiz = Path(__file__).resolve().parents[3]
    provas = recusas = folhas = usa = 0
    with tempfile.TemporaryDirectory(prefix='bt4-menus8-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos, telas = {}, {}
        for i, formato in arquivos.items():
            assert receita(1, i, 0) == formato
            rel = f'pzs4us1/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            corpo, cauda = (bruto, b'') if formato in INTEIROS else sem_cauda(bruto, formato)
            positivo = conv.converter(bruto, formato, rel)
            assert direto(conv, corpo, formato, True)[0] + cauda == positivo[0]
            ents = [(0, len(bruto))] if formato in INTEIROS else list(zip(entradas(bruto), entradas(bruto)[1:]))
            for (x, y), tipo in zip(ents, TELAS[i]):
                if tipo is None:
                    # Shenlong s1: sem leitor no B14, 32 bytes zerados guardados como estão.
                    assert y - x == 32 and not any(bruto[x:y])
                    trecho(bruto, *positivo, x, y, 1)
                    for teste in ('byte', 'marca'):
                        saida, marcas = map(bytearray, positivo)
                        if teste == 'byte':
                            saida[x] ^= 1
                        else:
                            marcas[x] = 4
                        try:
                            trecho(bruto, saida, marcas, x, y, 1)
                        except ValueError:
                            provas += 1
                        else:
                            raise AssertionError('prova adulterada aceita')
                    continue
                raw = abrir(conv, bruto, x, '<')
                fim = direto(conv, raw, tipo)
                assert direto(conv, raw, tipo, True)[0] == fim[0]
                iguais(abrir(conv, positivo[0], x, '>'), fim[0])
                folhas += 1
                if tipo in USA:
                    telas.setdefault(tipo, (raw, fim))
                    for q0, q1, w in regioes(tipo, raw):
                        trecho(raw, *fim, q0, q1, w)
                        for teste in ('byte', 'marca'):
                            saida, marcas = map(bytearray, fim)
                            if teste == 'byte':
                                saida[q0] ^= 1
                            else:
                                marcas[q0] = 8
                            try:
                                trecho(raw, saida, marcas, q0, q1, w)
                            except ValueError:
                                provas += 1
                            else:
                                raise AssertionError('prova adulterada aceita')
                    try:
                        direto(conv, raw, USA[tipo])
                    except ValueError as e:
                        recusas += 1
                        print('RECUSOU USA na tela B14', tipo, ':', e, flush=True)
                    else:
                        raise AssertionError('receita USA aceitou a tela B14 ' + tipo)
                print('CONFORME CONTEÚDO', rel, tipo, flush=True)
            positivos[rel] = positivo[0]
            print('CONFORME ARQUIVO', rel, formato, '; BPE preparado e recomprimido', flush=True)
        # Estragos nas telas: recusa em bytes e em bits, e o positivo restaurado sai igual.
        ruins = []
        for tipo, (bom, fim) in telas.items():
            for nome, ruim in estragos(tipo, bom):
                for bits in (False, True):
                    try:
                        direto(conv, ruim, tipo, bits)
                    except ValueError as e:
                        msg = e
                    else:
                        raise AssertionError('aceitou ' + tipo + ' ' + nome)
                    assert direto(conv, bom, tipo, bits)[0] == fim[0]
                assert direto(conv, bom, tipo) == fim
                print('RECUSOU', tipo, nome, ':', msg, flush=True)
                recusas += 1
                ruins.append((tipo, nome, bytes(ruim), bom, fim[0]))
        # Estrago no arquivo: a seção 1 do Shenlong tem de continuar zerada.
        if 472 in arquivos:
            rel = 'pzs4us1/00472.bin'
            bom = (a.dados/rel).read_bytes()
            x = entradas(bom)[0]
            ruim = bytearray(bom)
            ruim[x + 31] = 1
            try:
                conv.converter(ruim, 'bt4_menu_desejo', rel)
            except ValueError as e:
                print('RECUSOU arquivo', rel, 'seção 1 não nula :', e, flush=True)
                recusas += 1
            else:
                raise AssertionError('aceitou a seção 1 do Shenlong não nula')
            assert conv.converter(bom, 'bt4_menu_desejo', rel)[0] == positivos[rel]
        # A USA não muda: os formatos que ganharam variante convertem os conteúdos USA como a revisão base.
        if a.grupo in (None, 0):
            antes = biblioteca_base(raiz, a.base, Path(tmp))
            for fmt, (i, s) in NA_USA.items():
                bruto = (a.usa/f'pzs3us1/{i:05}.bin').read_bytes()
                x = 0 if s == 0 else entradas(bruto)[s - 1]
                raw = abrir(conv, bruto, x, '<')
                for bits in (False, True):
                    novo = direto(conv, raw, fmt, bits)
                    velho = direto(antes, raw, fmt, bits)
                    assert novo == velho, ('USA mudou', fmt, bits)
                usa += 1
                print('USA IGUAL', fmt, f'pzs3us1/{i:05}.bin', 'seção', s, flush=True)
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_' + v))] + fontes, check=True)
            casos = []
            for rel, exato in positivos.items():
                f = ARQUIVOS[int(Path(rel).stem)]
                bruto = (a.dados/rel).read_bytes()
                corpo, cauda = (bruto, b'') if f in INTEIROS else sem_cauda(bruto, f)
                casos.append((rel, corpo, f, 0, exato, cauda))
            casos += [(f'negativos/{k:05}.bin', ruim, t, 1, None, b'') for k, (t, _, ruim, _, _) in enumerate(ruins)]
            casos += [(f'restaurados/{t}.bin', bom, t, 0, fim, b'') for t, _, _, bom, fim in
                      {r[0]: r for r in ruins}.values()]
            for rel, raw, tipo, rc, exato, cauda in casos:
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(raw)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_' + v)), '--formato', tipo,
                                                                  '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=1800)
                    assert r.returncode == rc, (v, rel, r.returncode, r.stdout)
                    if rc == 0:
                        iguais((saida/v/rel).read_bytes() + cauda, exato)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', rel, tipo, flush=True)
        print(f'== tudo certo: {len(positivos)} menus, {folhas} conteúdos; {recusas} recusas; {provas} provas '
              f'adulteradas; {usa} formatos USA iguais à base; restauração', flush=True)


if __name__ == '__main__':
    main()
