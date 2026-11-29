#!/usr/bin/env python3
"""Estraga cópias reais do par Sim Dragon; nenhum emulador é necessário."""
from pathlib import Path
import subprocess
import sys
import tempfile

import som


def main():
    base, atual = map(Path, sys.argv[1:])
    ferramenta = Path(__file__).with_name('bt4_audio_deltas.py')
    originais = [(base/'som_a.txt').read_bytes(), (atual/'som_a.txt').read_bytes(),
                 (base/'grav_x.bin').read_bytes(), (atual/'grav_x.bin').read_bytes()]
    with tempfile.TemporaryDirectory(prefix='bt4-audio-negativos-', dir=Path.home()) as tmp:
        caminhos = [Path(tmp)/str(i) for i in range(4)]

        def executa(nome, indice=None, estrago=None):
            for i, (caminho, original) in enumerate(zip(caminhos, originais)):
                caminho.write_bytes(estrago if i == indice else original)
            r = subprocess.run([sys.executable, str(ferramenta), *map(str, caminhos)],
                               capture_output=True, text=True)
            assert (r.returncode == 1 and 'FALHA:' in r.stdout) if indice is not None else r.returncode == 0, (nome, r)
            print(nome+(': recusado' if indice is not None else ': conforme'))

        executa('Sim Dragon real')
        atual_som = originais[1].decode()
        casos = [
            ('máscara inicial', '0x3fff 0x7f', '0x3ffe 0x7f'),
            ('volume inicial', '0x3fff 0x7f', '0x3fff 0x7e'),
            ('criação extra ausente', '2 create p6 maxnch 2 worksize 197092\n', ''),
            ('canal extra ativo', 'p6=0', 'p6=3'),
            ('comando ativo extra', '2 create p6', '2 start p6'),
            ('destino DMA', '-> iop0 tam', '-> iop999 tam'),
            ('tamanho DMA', 'iop0 tam 704', 'iop0 tam 700'),
            ('estado comum', 'stat p4=5', 'stat p4=3'),
            ('CRC SPU', 'crc 1b56c568', 'crc 1b56c569'),
            ('pitch', 'pitch 0', 'pitch 1'),
            ('banco de efeito', 'banco 0 id 4', 'banco 1 id 4'),
            ('fila acima da cobertura', 'rpc 0xd n 1', 'rpc 0xd n 33'),
        ]
        for nome, antes, depois in casos:
            assert antes in atual_som, nome
            executa(nome, 1, atual_som.replace(antes, depois, 1).encode())
        executa('rastro truncado', 1, originais[1][:400])
        # Retira a prova do estado 5 anterior ao primeiro stop adicional.
        executa('stop sem fim do PCM', 1,
                atual_som.replace('12117 stop p4', '12116 stop p4', 1).encode())
        regs = som.le_gravacao(caminhos[2])
        offset = 0
        comum = None
        removido = None
        chaves = {(r[0], r[1], r[2]) for r in som.le_gravacao(caminhos[3])}
        for r in regs:
            chave = r[0], r[1], r[2]
            if r[0] == 0 and chave in chaves and comum is None:
                comum = offset
            if r[0] == 0 and chave not in chaves and removido is None:
                removido = offset
            offset += 32+(r[4]*4 if r[7] & 1 else 0)
        assert comum is not None and removido is not None
        for nome, off in [('hash comum', comum+24), ('ganho comum', comum+20),
                          ('vozes comuns', comum+16), ('hash de silêncio', removido+24),
                          ('falta de silêncio', removido+14)]:
            estrago = bytearray(originais[2])
            estrago[off] ^= 1
            executa(nome, 2, estrago)
        # O fim exato e a unicidade não podem depender do leitor permissivo de som.py.
        executa('cauda do mixer', 3, originais[3]+b'x')
        executa('cabeçalho truncado', 3, originais[3][:-1])
        executa('bloco repetido', 3, originais[3]+originais[3][:32])
        executa('restaurado')
    print('TUDO CERTO: positivo real, 22 estragos recusados e restauração; sem aceite oficial do jogo')


if __name__ == '__main__':
    main()
