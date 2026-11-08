#!/usr/bin/env python3
"""Confere fichas e células B14 de Evolution Z, torneios e Data Center."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda
from teste_malhas_labios_b14 import trecho
from teste_menus_selecao_b14 import abrir, direto, iguais

ARQUIVOS = {452: 'bt4_menu_evolution', 459: 'bt4_menu_dc',
            **{i: 'bt4_menu_bracket' for i in range(454, 459)}}
TELAS = {452: ('menu_evo_topo', 'menu_loja', 'bt4_evoz'),
         459: ('menu_dc_topo', 'menu_dc_lista', 'bt4_dc_senha', 'bt4_replay')}
CAMPOS = {'bt4_evoz': (33, 36), 'bt4_bracket': (24, 23),
          'bt4_dc_senha': (20, 0), 'bt4_replay': (0, 8)}
USA = {'bt4_evoz': 'menu_evoz', 'bt4_bracket': 'menu_bracket',
       'bt4_dc_senha': 'menu_dc_senha', 'bt4_replay': 'menu_replay'}


def secoes(raw):
    n = struct.unpack_from('<I', raw)[0]
    ent = struct.unpack_from('<' + str(n + 1) + 'I', raw, 4)
    return [(x, y) for x, y in zip(ent, ent[1:])]


def regioes(raw, formato):
    celulas, fichas = CAMPOS[formato]
    partes, ent = [], secoes(raw)
    if celulas:
        x, y = ent[celulas - 1]
        n = struct.unpack_from('<I', raw, x)[0]
        partes.extend(((x, x + 4, 4), (x + 4, x + 16, 1), (x + 16, x + 16 + n * 36, 4)))
        if x + 16 + n * 36 < y:
            partes.append((x + 16 + n * 36, y, 1))
    if fichas:
        x, y = ent[fichas - 1]
        assert struct.unpack_from('<I', raw, x)[0] == 250
        fim = struct.unpack_from('<I', raw, x + 4)[0]
        partes.append((x, x + fim, 4))
    return partes


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    p.add_argument('--grupo', type=int, choices=range(4))
    a = p.parse_args()
    arquivos = {i: f for j, (i, f) in enumerate(ARQUIVOS.items()) if a.grupo is None or j % 4 == a.grupo}
    raiz = Path(__file__).resolve().parents[3]
    provas = recusas = folhas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-menus-fichas-', dir=Path.home()) as tmp:
        lib = Path(tmp)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos, telas = {}, {}
        for i, formato in arquivos.items():
            assert receita(1, i, 0) == formato
            rel = f'pzs4us1/{i:05}.bin'
            bruto = (a.dados/rel).read_bytes()
            corpo, cauda = (bruto, b'') if formato == 'bt4_menu_bracket' else sem_cauda(bruto, formato)
            positivo = conv.converter(bruto, formato, rel)
            bits = direto(conv, corpo, formato, True)[0] + cauda
            assert bits == positivo[0]
            entradas = [(0, len(bruto))] if formato == 'bt4_menu_bracket' else secoes(bruto)
            tipos = ('bt4_bracket',) if formato == 'bt4_menu_bracket' else TELAS[i]
            for (x, y), tipo in zip(entradas, tipos):
                raw = abrir(conv, bruto, x, '<')
                fim = direto(conv, raw, tipo)
                assert direto(conv, raw, tipo, True)[0] == fim[0]
                iguais(abrir(conv, positivo[0], x, '>'), fim[0])
                folhas += 1
                if tipo in CAMPOS:
                    telas.setdefault(tipo, (raw, fim))
                    for p, q, w in regioes(raw, tipo):
                        trecho(raw, *fim, p, q, w)
                        for teste in ('byte', 'marca'):
                            saida, marcas = map(bytearray, fim)
                            if teste == 'byte':
                                saida[p] ^= 1
                            else:
                                marcas[p] = 8
                            try:
                                trecho(raw, saida, marcas, p, q, w)
                            except ValueError:
                                provas += 1
                            else:
                                raise AssertionError('prova adulterada aceita')
                            trecho(raw, *fim, p, q, w)
                    try:
                        direto(conv, raw, USA[tipo])
                    except ValueError:
                        recusas += 1
                    else:
                        raise AssertionError('USA ampliada para ' + tipo)
                print('CONFORME CONTEÚDO', rel, tipo, '; BPE preparado e recomprimido', flush=True)
            positivos[rel] = positivo[0]
        estragos = []
        for tipo, (bom, _) in telas.items():
            celulas, fichas = CAMPOS[tipo]
            ent = secoes(bom)
            for sec in {'bt4_evoz': (34, 35), 'bt4_bracket': (21, 22), 'bt4_dc_senha': (13, 14)}.get(tipo, ()):
                x = ent[sec - 1][0]
                assert struct.unpack_from('<I', bom, x)[0] == 250
                fim = struct.unpack_from('<I', bom, x + 251 * 4)[0]
                ruim = bytearray(bom)
                struct.pack_into('<I', ruim, x, 249)
                struct.pack_into('<I', ruim, x + 250 * 4, fim)
                estragos.append((tipo, f'249 nomes na seção {sec}', ruim, bom))
            if fichas:
                x = ent[fichas - 1][0]
                ruim = bytearray(bom)
                struct.pack_into('<I', ruim, x, 249)
                estragos.append((tipo, '249 fichas', ruim, bom))
            if celulas:
                x = ent[celulas - 1][0]
                for off, v, nome in ((x, 9999, 'grade excessiva'), (x + 20, 8, 'oito formas'),
                                      (x + 20, 1, 'forma 250 fora do perfil')):
                    ruim = bytearray(bom)
                    struct.pack_into('<I', ruim, off, v)
                    if nome == 'forma 250 fora do perfil':
                        struct.pack_into('<I', ruim, x + 24, 250)
                    estragos.append((tipo, nome, ruim, bom))
        for tipo, nome, ruim, bom in estragos:
            for bits in (False, True):
                try:
                    direto(conv, ruim, tipo, bits)
                except ValueError as e:
                    print('RECUSOU', tipo, nome, 'bits' if bits else 'bytes', ':', e, flush=True)
                else:
                    raise AssertionError('aceitou ' + nome)
                assert direto(conv, bom, tipo, bits)[0] == telas[tipo][1][0]
            recusas += 1
        if a.ppc:
            saida = a.ppc.resolve()
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_' + v))] + fontes, check=True)
            casos = [(r, (a.dados/r).read_bytes(), ARQUIVOS[int(Path(r).stem)], 0, exato)
                     for r, exato in positivos.items()]
            casos += [(f'negativos/{i:05}.bin', bytes(d), t, 1, None) for i, (t, _, d, _) in enumerate(estragos)]
            casos += [(f'restaurados/{t}.bin', raw, t, 0, exato[0]) for t, (raw, exato) in telas.items()]
            for rel, raw, tipo, rc, exato in casos:
                if tipo in ARQUIVOS.values() and tipo != 'bt4_menu_bracket':
                    raw, cauda = sem_cauda(raw, tipo)
                else:
                    cauda = b''
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(raw)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_' + v)), '--formato', tipo,
                            '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
                    assert r.returncode == rc, (v, rel, r.returncode, r.stdout)
                    if rc == 0:
                        iguais((saida/v/rel).read_bytes() + cauda, exato)
                print('CONFORME PC/PPC' if rc == 0 else 'RECUSOU PC/PPC', rel, tipo, flush=True)
        print(f'== tudo certo: {len(positivos)} menus, {folhas} conteúdos; {recusas} recusas; {provas} provas adulteradas; restauração', flush=True)


if __name__ == '__main__':
    main()
