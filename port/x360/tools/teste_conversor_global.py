#!/usr/bin/env python3
"""Exige contagens conhecidas e recusa entradas adulteradas numa cópia."""
from pathlib import Path
import tempfile
import conversor_global as cg


def main():
    with tempfile.TemporaryDirectory(prefix='convglobal-resumo-') as tmp:
        p = Path(tmp)
        (p / 'base').mkdir()
        (p / 'mod').mkdir()
        (p / 'base/a').write_bytes(b'12345678')
        (p / 'mod/a').write_bytes(b'12345679')
        trace, eventos = p / 'trace.tsv', p / 'cargas.tsv'
        trace.write_text('a\t0\t4\t1\t0\t123\t0\t0\t0\n'
                         'a\t2\t3\t1\t1\t123\t0\t0\t0\n')
        eventos.write_text('arquivo\t7\ta\t0\t8\n' * 2)
        cg.rastreio.simbolos = lambda _: lambda pc: 'leitor'
        d = cg.resumo(trace, eventos, p / 'mod', p / 'base', 'teste')['origens']['a']
        assert (d['bytes_numericos_unicos'], d['plano_bytes'], d['cargas']) == (4, 8, 2)
        assert (d['mistas'], d['reescritas'], d['modificado']) == (1, 1, True)
        print('união sem duplicar sobreposições, repetições e diferença por arquivo: corretas')
        for s in ('arquivo\t7\ta\t0\t-8\n', 'arquivo\t7\ta\t0\t8\narquivo\t6\ta\t0\t8\n', ''):
            eventos.write_text(s)
            try:
                cg.cargas(eventos)
            except ValueError:
                print('cópia adulterada recusada:', repr(s))
            else:
                raise RuntimeError('entrada estragada aceita')
    print('tudo certo')


if __name__ == '__main__':
    main()
