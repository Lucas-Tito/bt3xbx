"""Captura RGB24 do ScrXfade: pixels iguais por byte, pacote pela regra normal.

O tamanho do bloco sozinho não autoriza a visão. A raiz tipada, os dois
ponteiros vivos e o pacote de 512 x 224 nas duas ordens identificam os pixels.
"""
import struct


def capturas(x, p, lx, lp, pares, donos, ler):
    simbolos = [{q[-1]: int(q[0], 16) for l in ls if len(q := l.split()) >= 3} for ls in (lx, lp)]
    raizes, buffers = [], []
    for regioes, ss, ordem in zip((x, p), simbolos, ('<', '>')):
        if 'gScrXfade' not in ss:
            return {}
        raw = ler(regioes, ss['gScrXfade'], 4)
        if raw is None:
            return {}
        raiz, = struct.unpack(ordem + 'I', raw)
        raw = ler(regioes, raiz, 8)
        if raw is None:
            return {}
        raizes.append(raiz)
        buffers.append(struct.unpack(ordem + 'II', raw))
    dono = donos.get(raizes[0])
    if not dono or dono[0] != 'ScrXfade' or len(dono[1]) != 0x70 or \
            not dono[2].startswith('ScrXfade_Init@stg_b.c:'):
        return {}
    # A raiz precisa ser o mesmo par de blocos vivos de 0x70 bytes.
    raiz_viva = False
    for (nome, _, dx), (_, _, dp) in pares:
        if not nome.startswith('heap#') or min(len(dx), len(dp)) < 0x20:
            continue
        if all(struct.unpack_from(o + 'I', d, 0)[0] == 0x53484254 and
               struct.unpack_from(o + 'i', d, 4)[0] != 0 and
               struct.unpack_from(o + 'II', d, 0x14) == (r, 0x70)
               for d, o, r in zip((dx, dp), ('<', '>'), raizes)):
            raiz_viva = True
            break
    if not raiz_viva:
        return {}
    out = {}
    for slot in range(2):
        if not buffers[0][slot] or not buffers[1][slot]:
            continue
        for (nome, ax, dx), (_, ap, dp) in pares:
            if not nome.startswith('heap#') or min(len(dx), len(dp)) < 0x20:
                continue
            offsets = []
            for a, d, ordem, buf in zip((ax, ap), (dx, dp), ('<', '>'), (buffers[0][slot], buffers[1][slot])):
                magic, usado = struct.unpack_from(ordem + 'Ii', d)
                ptr, pedido = struct.unpack_from(ordem + 'II', d, 0x14)
                off = ptr - a
                if magic != 0x53484254 or not usado or ptr != buf or pedido != 0x60090 or \
                        off < 0x20 or off + pedido > len(d):
                    break
                def pacote64(pos):
                    baixo, alto = struct.unpack_from(ordem + 'II', d, off + pos)
                    return baixo | (alto << 32)
                # VIF DIRECT, TRXREG de 512 x 224 e IMAGE de 0x5400 qwords.
                if struct.unpack_from(ordem + 'I', d, off + 0xc)[0] != 0x50005408 or \
                        pacote64(0x40) != (512 | (224 << 32)) or \
                        pacote64(0x60) != ((2 << 58) | 0xd400):
                    break
                offsets.append(off)
            if len(offsets) == 2 and offsets[0] == offsets[1]:
                out[nome] = (offsets[0] + 0x70, offsets[0] + 0x54070, slot)
    return out


def compara(dx, dp, inicio, fim):
    """Não inverte pixels nem tolera canal diferente; informa os bytes ruins."""
    ruins, trechos = 0, []
    for i in range(inicio, fim):
        if dx[i] == dp[i]:
            continue
        ruins += 1
        if trechos and i - trechos[-1][1] <= 16:
            trechos[-1] = (trechos[-1][0], i + 1)
        else:
            trechos.append((i, i + 1))
    return {'conforme': fim - inicio - ruins, 'fora-do-formato': ruins}, trechos
