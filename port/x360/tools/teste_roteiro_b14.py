#!/usr/bin/env python3
"""Confere os roteiros de evento B14 (GSCF, pzs4us1 510..621) pela receita bt4_roteiro_luta, com negativos.

Uso: teste_roteiro_b14.py DADOS [--ppc PASTA]
"""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile

from bt4_censo_formatos import Conversor, construir, receita
from bt4_sonda_formatos import sem_cauda


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('dados', type=Path)
    p.add_argument('--ppc', type=Path)
    a = p.parse_args()
    raiz = Path(__file__).resolve().parents[3]
    with tempfile.TemporaryDirectory(prefix='bt4-roteiro-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'
        construir(lib)
        conv = Conversor(lib)
        positivos, recusados, vazios = {}, {}, 0
        for i in range(510, 622):
            assert receita(1, i, 0) == 'bt4_roteiro_luta', i
            rel = f'pzs4us1/{i:05d}.bin'
            bruto = (a.dados/rel).read_bytes()
            if not any(bruto):
                vazios += 1  # o censo trata como bt4_vazio antes da receita
                continue
            try:
                positivos[rel] = conv.converter(bruto, 'bt4_roteiro_luta', rel)[0]
            except ValueError as e:
                recusados[rel] = str(e)
        for fora in (509, 622):
            assert receita(1, fora, 0) != 'bt4_roteiro_luta', fora
        # O interpretador (Gsc_*) é igual ao do BT3; 40 roteiros do B14 usam construções que a receita USA recusa
        # (valor com dois tipos, valor sem operando, blocos): continuam recusados, com o motivo, no censo.
        for rel, motivo in sorted(recusados.items()):
            print('RECUSADO pela receita USA', rel, ':', motivo, flush=True)
        assert len(positivos) == 27 and len(recusados) == 40 and vazios == 45, (len(positivos), len(recusados), vazios)
        print(f'CONFORME {len(positivos)} roteiros, cobertura completa; {len(recusados)} recusados; {vazios} vazios',
              flush=True)
        rel = sorted(positivos)[0]
        bom = (a.dados/rel).read_bytes()
        dsf = struct.unpack_from('<I', bom, 8)[0]
        estragos = []
        r = bytearray(bom); r[-1] = 1; estragos.append(('cauda de setor', r))
        r = bytearray(bom); struct.pack_into('<I', r, 8, dsf + 0x10); estragos.append(('GSCF maior que o conteúdo', r))
        r = bytearray(bom); struct.pack_into('<I', r, 8, dsf + 0x1000); estragos.append(('GSCF além do setor', r))
        r = bytearray(bom); r[0x10:0x14] = b'XXXX'; estragos.append(('GSHD trocado', r))
        r = bytearray(bom); r[0:4] = b'GSCX'; estragos.append(('sem GSCF', r))
        recusas = 0
        for nome, ruim in estragos:
            try:
                conv.converter(bytes(ruim), 'bt4_roteiro_luta', rel)
            except ValueError as e:
                recusas += 1
                print('RECUSOU', nome, ':', e, flush=True)
            else:
                raise AssertionError('aceitou ' + nome)
            assert conv.converter(bom, 'bt4_roteiro_luta', rel)[0] == positivos[rel]
        if a.ppc:
            saida = a.ppc
            saida.mkdir(parents=True, exist_ok=False)
            fontes = [str(f) for f in sorted((raiz/'port/x360/conv').glob('*.c')) if f.stem != 'conv_jogo']
            for v, cc in (('pc', ['gcc']), ('ppc', ['powerpc-linux-gnu-gcc', '-static', '-fsigned-char'])):
                subprocess.run(cc + ['-std=c89', '-O2', '-Wall', '-o', str(saida/('conv_'+v))] + fontes, check=True)
            for rel in sorted(positivos)[::16]:
                corpo, cauda = sem_cauda((a.dados/rel).read_bytes(), 'bt4_roteiro_luta')
                e = saida/'entrada'/rel
                e.parent.mkdir(parents=True, exist_ok=True)
                e.write_bytes(corpo)
                for v in ('pc', 'ppc'):
                    cmd = (['qemu-ppc'] if v == 'ppc' else []) + [str(saida/('conv_'+v)), '--formato', 'bt4_roteiro_luta',
                                                                 '--saida', str(saida/v), str(saida/'entrada'), rel]
                    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
                    assert r.returncode == 0 and ': convertido' in r.stdout, (v, r.stdout)
                    if (saida/v/rel).read_bytes() + cauda != positivos[rel]:
                        raise AssertionError('ferramenta diferente da biblioteca: ' + rel + '/' + v)
                print('CONFORME PC/PPC', rel, flush=True)
        print(f'== tudo certo: {len(positivos)} roteiros; {recusas} recusas; positivo restaurado', flush=True)


if __name__ == '__main__':
    main()
