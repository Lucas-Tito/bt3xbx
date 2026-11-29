#!/usr/bin/env python3
"""Provas dos formatos BT4 em cópias dos recursos do próprio disco."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from bt4_sonda_formatos import converter, sem_cauda


def main():
    dados, ferramenta = sys.argv[1:]
    dados = Path(dados)
    provas = 0
    with tempfile.TemporaryDirectory(prefix='bt4-negativos-', dir=Path.home()) as tmp:
        destino = Path(tmp)

        def recusar(raw, formato, rel, nome):
            nonlocal provas
            try:
                converter(raw, formato, ferramenta, destino, rel)
            except ValueError:
                provas += 1
                print('RECUSOU '+nome)
            else:
                raise AssertionError('aceitou '+nome)

        def perfil_bt3(raw, formato, rel):
            nonlocal provas
            entrada = destino/'perfil-bt3'/rel
            entrada.parent.mkdir(parents=True, exist_ok=True)
            entrada.write_bytes(sem_cauda(raw)[0])
            r = subprocess.run([str(Path(ferramenta).resolve()), '--formato', formato,
                                str(destino/'perfil-bt3'), rel], capture_output=True, text=True)
            assert r.returncode == 1 and 'cobertura' in r.stdout, r
            provas += 1
            print('RECUSOU perfil BT3 pelo conversor C: '+rel)

        for indice, formato in ((1, 'bt4_comum1'), (2, 'comum2'), (3, 'comum3'), (4, 'comum4'),
                                (5, 'hud'), (329, 'bt4_som'), (330, 'bt4_som'), (331, 'bt4_som'),
                                (961, 'folha_bpe')):
            rel = f'pzs4us1/{indice:05d}.bin'
            raw = (dados/rel).read_bytes()
            corpo, cauda = sem_cauda(raw, formato)
            converter(raw, formato, ferramenta, destino, rel)
            saida = (destino/rel).read_bytes()
            assert len(saida) == len(raw) and saida[len(corpo):] == cauda
            assert struct.unpack_from('>I', saida)[0] == struct.unpack_from('<I', raw)[0]
            recusar(raw[:-1], formato, rel, 'setor truncado '+rel)
            estrago = bytearray(raw)
            assert cauda, 'amostra precisa de enchimento de setor'
            estrago[-1] = 1
            recusar(estrago, formato, rel, 'cauda não nula '+rel)
            estrago = bytearray(raw)
            struct.pack_into('<I', estrago, 4, 4)
            recusar(estrago, formato, rel, 'entrada ou tamanho comprimido inválido '+rel)
            if formato == 'bt4_comum1':
                a, b = struct.unpack_from('<II', raw, 12*4)
                assert saida[a:b] == b''.join(raw[i:i+4][::-1] for i in range(a, b, 4))
                perfil_bt3(raw, 'comum1', rel)
                estrago = bytearray(raw)
                struct.pack_into('<I', estrago, 13*4, b-16)
                recusar(estrago, formato, rel, 'quantidade incorreta de flags de personagens')
            if formato == 'bt4_som':
                corpo_ini, hd, sq = struct.unpack_from('<III', raw, 4)
                vagi = struct.unpack_from('<I', raw, hd+0x30)[0]
                assert saida[corpo_ini:hd] == raw[corpo_ini:hd], 'ADPCM alterado'
                for off in (hd+0x30, hd+vagi+0xc):
                    assert struct.unpack_from('>I', saida, off)[0] == struct.unpack_from('<I', raw, off)[0]
                if corpo_ini == 0x20:
                    perfil_bt3(raw, 'som', rel)
                estrago = bytearray(raw)
                struct.pack_into('<I', estrago, 4, 0x24)
                recusar(estrago, formato, rel, 'início de amostras desconhecido')
                estrago = bytearray(raw)
                struct.pack_into('<I', estrago, hd+0x30, sq-hd)
                recusar(estrago, formato, rel, 'Vagi fora da seção')
            converter(raw, formato, ferramenta, destino, rel)
            assert (destino/rel).read_bytes() == saida
        recusar(raw, 'formato_inventado', rel, 'formato desconhecido')
        recusar(raw, 'bt4_som', '../fora.bin', 'caminho externo')
    print(f'TUDO CERTO: nove recursos, {provas} estragos recusados; restaurados conformes')


if __name__ == '__main__':
    main()
