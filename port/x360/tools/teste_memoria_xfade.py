#!/usr/bin/env python3
"""RGB24 só nos dois buffers apontados pela raiz ScrXfade tipada e pacote válido."""
import struct
from memoria_xfade import capturas, compara


def main():
    lados, pares = [], []
    for ordem in ('<', '>'):
        raiz = struct.pack(ordem + 'II', 0x2000, 0x70000)
        regioes = [('gScrXfade', 0x100, struct.pack(ordem + 'I', 0x1000)), ('raiz', 0x1000, raiz)]
        bufs = []
        for i, ptr in enumerate((0x2000, 0x70000)):
            d = bytearray(0x600b0)
            struct.pack_into(ordem + 'Ii', d, 0, 0x53484254, 1)
            struct.pack_into(ordem + 'II', d, 0x14, ptr, 0x60090)
            struct.pack_into(ordem + 'I', d, 0x20 + 0xc, 0x50005408)
            struct.pack_into(ordem + 'II', d, 0x20 + 0x40, 512, 224)
            struct.pack_into(ordem + 'II', d, 0x20 + 0x60, 0xd400, 2 << 26)
            d[0x90:0x54090] = bytes((0x22, 0x49, 0x68)) * (512 * 224)
            bufs.append((f'heap#{i}', ptr - 0x20, d))
        work = bytearray(0x90)
        struct.pack_into(ordem + 'Ii', work, 0, 0x53484254, 1)
        struct.pack_into(ordem + 'II', work, 0x14, 0x1000, 0x70)
        bufs.append(('heap#raiz', 0xfe0, work))
        lados.append((regioes, bufs))
    pares = list(zip(lados[0][1], lados[1][1]))
    def ler(rs, addr, tam):
        return next((d[addr - a:addr - a + tam] for _, a, d in rs if a <= addr and addr + tam <= a + len(d)), None)
    def chama(donos=None):
        return capturas(lados[0][0], lados[1][0], ['100 4 D gScrXfade'], ['100 4 D gScrXfade'], pares,
                        donos if donos is not None else {0x1000: ('ScrXfade', bytes(0x70), 'ScrXfade_Init@stg_b.c:1106')}, ler)
    assert len(chama()) == 2
    assert not chama({0x1000: ('Outro', bytes(0x70), 'ScrXfade_Init@stg_b.c:1106')})
    dp = pares[0][1][2]
    for off in (0x18, 0x20 + 0xc, 0x20 + 0x40, 0x20 + 0x60):
        dp[off] ^= 1
        assert 'heap#0' not in chama(), f'cabeçalho estragado aceito: {off:#x}'
        dp[off] ^= 1
    dx = pares[0][0][2]
    assert compara(dx, dp, 0x90, 0x54090)[0]['fora-do-formato'] == 0
    for off in (0x90, 0x5408f):
        dp[off] ^= 1
        assert compara(dx, dp, 0x90, 0x54090)[0]['fora-do-formato'] == 1
        dp[off] ^= 1
    dp[0x90:0x94] = dp[0x90:0x94][::-1]
    assert compara(dx, dp, 0x90, 0x54090)[0]['fora-do-formato'] > 0
    print('capturas: dois buffers válidos; dono, tamanho, pacote, pixels e inversão adulterados recusados')


if __name__ == '__main__':
    main()
