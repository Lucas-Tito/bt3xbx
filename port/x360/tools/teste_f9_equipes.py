#!/usr/bin/env python3
"""Recusa cópias incompletas ou adulteradas dos três logs reais das equipes."""
from pathlib import Path
import contextlib
import io
import re
import shutil
import sys
import tempfile
from f9_equipes import confere, lista
from roteiros import compara_imagens

pasta = Path(sys.argv[1])
provas = 0
for humanos in (1, 2, 4):
    texto = (pasta/f'bt3-equipe{humanos}-x86.log').read_text(errors='replace')
    confere(texto, humanos, 0)
    assert len(lista(humanos).splitlines()) == humanos+2
    negativos = [
        ('saída com erro', texto, 2),
        ('falha apesar do fim', texto+'\nroteiro: FALHA: estrago\n', 0),
        ('fim ausente', re.sub(r'^roteiro: .* fim vblank .*$', '', texto, flags=re.M), 0),
        ('equipe ausente', re.sub(r'^roteiro: equipe .*$', '', texto, flags=re.M), 0),
        ('portas erradas', texto.replace(f'portas {(1 << humanos)-1:x}', 'portas 0'), 0),
        ('vista errada', texto.replace(f'equipe vistas {humanos}', 'equipe vistas 3'), 0),
        ('lutadores errados', texto.replace('lutadores 4', 'lutadores 2'), 0),
        ('ação ausente', re.sub(r'^roteiro: .* ok acao 0 .*$', '', texto, flags=re.M), 0),
        ('ação errada', texto.replace('ok acao 0 0x37-0x37 (0x37)', 'ok acao 0 0x37-0x37 (0x38)'), 0),
        ('outro roteiro', texto.replace(f'f9_equipe{humanos}.txt:', 'outro.txt:'), 0),
        ('ordem errada', '\n'.join(reversed(texto.splitlines())), 0),
        ('log vazio', '', 0),
    ]
    for nome, alterado, rc in negativos:
        try:
            confere(alterado, humanos, rc)
        except ValueError:
            provas += 1
            print(f'RECUSOU {humanos} humanos: {nome}')
        else:
            raise AssertionError(f'aceitou {humanos} humanos: {nome}')
    confere(texto, humanos, 0)
    print(f'CONFORME: {humanos} humanos, log real restaurado')
print(f'TUDO CERTO: três positivos, {provas} recusas e restauração')

if len(sys.argv) > 2:
    base = Path(sys.argv[2])
    with tempfile.TemporaryDirectory(prefix='f9-imagens-negativos-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        x, p = pasta/'x86', pasta/'ppc'
        x.mkdir()
        p.mkdir()
        for destino in (x, p):
            shutil.copy2(base/'img/x86/luta.ppm', destino/'luta.ppm')
        log = (base/'img/x86/output.txt').read_text()
        sx, sp = pasta/'x86.log', pasta/'ppc.log'
        sx.write_text(log)
        sp.write_text(log)

        def imagem(nome, esperado):
            with contextlib.redirect_stdout(io.StringIO()) as mensagens:
                rc = compara_imagens([('luta', 50, 'ok luta')], x, p, sx, sp, base/'telas_a.txt')
            assert rc == esperado, (nome, rc, mensagens.getvalue())
            print(nome+': '+('conforme' if rc == 0 else 'recusado'))

        imagem('captura real preservada', 0)
        original = (p/'luta.ppm').read_bytes()
        (p/'luta.ppm').unlink()
        imagem('imagem ausente', 1)
        (p/'luta.ppm').write_bytes(original[:-1])
        imagem('PPM truncado', 1)
        (p/'luta.ppm').write_bytes(original[:-1]+bytes([original[-1] ^ 1]))
        imagem('pixel alterado', 1)
        (p/'luta.ppm').write_bytes(original)
        sp.write_text(log.replace('imagem: luta quadro ', 'imagem: outro quadro '))
        imagem('momento ausente', 1)
        sp.write_text(log)
        preto = b'P6\n640 448\n255\n'+bytes(640*448*3)
        for destino in (x, p):
            (destino/'luta.ppm').write_bytes(preto)
        imagem('duas imagens pretas iguais', 1)
        for destino in (x, p):
            (destino/'luta.ppm').write_bytes(original)
        imagem('captura restaurada', 0)
    print('TUDO CERTO: cinco negativos de captura e restauração')
