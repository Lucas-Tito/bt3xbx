#!/usr/bin/env python3
"""Vê o comparador de memória recusar violações do contrato CRU_LE."""
import hashlib
from pathlib import Path
import struct
import tempfile

from hibrido_memoria import preparar, referencia, referencia_legada
from memdiff import pelo_formato


def main():
    # Dois BPE com fluxo sintético: só o primeiro foi consumido neste ponto.
    original = bytearray(range(96))
    struct.pack_into('<4I', original, 0, 2, 16, 48, 0)
    struct.pack_into('<II', original, 16, 64, 24)
    struct.pack_into('<II', original, 48, 128, 40)
    original = bytes(original)
    esperado, marcas = referencia(original, 'menu_pacote', {16: 64})
    assert esperado[24:] == original[24:], 'fluxo ou cabeçalho futuro alterado'
    assert esperado[:16] != original[:16] and esperado[16:24] != original[16:24]
    cab = bytearray(32)
    struct.pack_into('<I', cab, 0x14, 0x1020)

    def aceita(ppc):
        return not pelo_formato(0x1000, cab+original, cab+ppc, marcas,
                                original=original, convertido=esperado)[2]['fora-do-formato']

    assert aceita(esperado)
    for nome, pos in [('índice cru', 4), ('cabeçalho consumido cru', 16),
                      ('fluxo adulterado', 30), ('cabeçalho futuro convertido', 48)]:
        ruim = bytearray(esperado)
        if nome == 'fluxo adulterado':
            ruim[pos] ^= 1
        else:
            ruim[pos:pos+4] = ruim[pos:pos+4][::-1]
        assert not aceita(ruim), nome+' aceito'
        print(nome+': recusado pelo memdiff')

    with tempfile.TemporaryDirectory(prefix='bt3-hibrido-memoria-') as tmp:
        d = Path(tmp)
        m = d/'marcas'; m.mkdir()
        base = m/'pzs3us1_00449.bin'
        Path(str(base)+'.orig').write_bytes(original)
        Path(str(base)+'.marcas').write_bytes(bytes(len(original)))
        b = bytearray(160+112)
        b[:16] = b'BT3HIB-SEMANTICO'.ljust(16, b'\0')
        struct.pack_into('<4I', b, 16, 2, 112, 1, 1)
        struct.pack_into('<IIQII', b, 160, 1, 449, 4096, len(original), 2)
        b[184:195] = b'menu_pacote'
        b[240:272] = hashlib.sha256(original).digest()
        r = bytearray(512)
        r[:16] = b'BT3HIB-PILOTO'.ljust(16, b'\0')
        struct.pack_into('<II', r, 16, 2, 512)
        struct.pack_into('<I', r, 40, len(b))
        r[48:80] = hashlib.sha256(b).digest()
        manifesto = d/'manifesto'; manifesto.write_bytes(b+r)
        cargas = d/'cargas'
        log = ('arquivo\t1\tpzs3us1/00449.bin\t0\t96\n'
               'bpe\t2\tpzs3us1/00449.bin@0x10#bpe\t0\t64\n'
               'bpe\t4\tpzs3us1/00449.bin@0x30#bpe\t0\t128\n'
               'arquivo\t5\tpzs3us1/00449.bin\t0\t96\n')
        cargas.write_text(log)
        saida = d/'saida'
        preparar(m, manifesto, cargas, 3, saida)
        assert (saida/(base.name+'.convertido')).read_bytes() == esperado
        preparar(m, manifesto, cargas, 5, saida)
        assert (saida/(base.name+'.convertido')).read_bytes() == referencia(original, 'menu_pacote', {})[0]
        print('ponto anterior ao BPE futuro e recarga: referências exatas')

        def recusa(nome, texto=log, conteudo=original, manifest=b+r):
            cargas.write_text(texto)
            Path(str(base)+'.orig').write_bytes(conteudo)
            manifesto.write_bytes(manifest)
            try:
                preparar(m, manifesto, cargas, 3, saida)
            except ValueError:
                print(nome+': recusado pelo preparador')
            else:
                raise AssertionError(nome+' aceito')

        recusa('sequência vazia', '')
        recusa('geração parcial', log.replace('\t0\t96', '\t4\t96'))
        recusa('tamanho BPE', log.replace('\t0\t64', '\t0\t65'))
        recusa('ordem temporal', log.replace('bpe\t4', 'bpe\t0'))
        recusa('origem BPE perdida', log.replace('@0x10#bpe', '#bpe'))
        recusa('hash da origem', conteudo=bytes([original[0]^1])+original[1:])
        ruim = bytearray(b+r); ruim[200] ^= 1
        recusa('manifesto adulterado', manifest=ruim)

        # Receita simulada sobre bytes sintéticos. A referência dos ícones
        # precisa vir da receita e coincidir com o hash, sem consultar a PPC.
        convertido = bytearray(esperado)
        convertido[30] ^= 1
        convertido = bytes(convertido)
        conversor = d/'conversor'
        conversor.write_text(
            '#!/usr/bin/env python3\nimport pathlib, sys\n'
            'assert sys.argv[1:3] == ["--icones360", "--saida"]\n'
            'p=pathlib.Path(sys.argv[3])/sys.argv[5]\n'
            'p.parent.mkdir(parents=True)\n'
            'p.write_bytes(bytes.fromhex('+repr(convertido.hex())+'))\n')
        conversor.chmod(0o700)
        sha = hashlib.sha256(convertido).digest()
        assert referencia_legada(original, 'pzs3us1/00004.bin', sha, conversor) == convertido
        assert pelo_formato(0x1000, cab+original, cab+esperado, marcas,
                            original=original, convertido=convertido)[2]['fora-do-formato']
        print('ícones legados ausentes: recusados pelo memdiff')

        # Inclui a escolha por estado no mesmo preparador usado pela rede.
        b2 = bytearray(b)
        struct.pack_into('<IIQII', b2, 160, 1, 4, 4096, len(original), 1)
        b2[184:208] = b'comum4'.ljust(24, b'\0')
        b2[208:240] = sha
        r2 = bytearray(r); r2[48:80] = hashlib.sha256(b2).digest()
        manifesto.write_bytes(b2+r2)
        base2 = m/'pzs3us1_00004.bin'
        Path(str(base2)+'.orig').write_bytes(original)
        Path(str(base2)+'.marcas').write_bytes(marcas)
        cargas.write_text('arquivo\t1\tpzs3us1/00004.bin\t0\t96\n')
        preparar(m, manifesto, cargas, 3, saida, conversor)
        assert Path(str(saida/base2.name)+'.convertido').read_bytes() == convertido
        for nome, ferramenta, resumo in [
                ('receita ausente', None, sha),
                ('hash armazenado', conversor, bytes(32))]:
            try:
                referencia_legada(original, 'pzs3us1/00004.bin', resumo, ferramenta)
            except ValueError:
                print(nome+': recusado pelo preparador legado')
            else:
                raise AssertionError(nome+' aceito')
        conversor.write_text('#!/usr/bin/env python3\nraise SystemExit(1)\n')
        try:
            preparar(m, manifesto, cargas, 3, saida, conversor)
        except ValueError:
            print('falha do conversor: recusada pelo preparador legado')
        else:
            raise AssertionError('conversor falho aceito')
    print('tudo certo')


if __name__ == '__main__':
    main()
