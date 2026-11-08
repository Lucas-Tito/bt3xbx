#!/usr/bin/env python3
"""Vê a prova de reaproveitamento recusar cópias de objetos e executáveis."""
import contextlib
import io
from pathlib import Path
import shutil
import subprocess
import tempfile

from reusa_origem import ALVOS, verifica


def main():
    with tempfile.TemporaryDirectory() as tmp:
        raiz = Path(tmp)
        base, atual = raiz / 'base', raiz / 'atual'
        for destino, sha in ((base, '11111111'), (atual, '22222222')):
            for alvo in ALVOS:
                pasta = destino / alvo
                (pasta / 'obj').mkdir(parents=True)
                carimbo = f'{sha} diff:da39a3ee5e'
                (pasta / 'CARIMBO').write_text(carimbo + '\n')
                fonte = raiz / 'passos.c'
                fonte.write_text('static const char kCarimbo[64] = "' + carimbo + '";\n'
                                 'const char *origem(void) { return kCarimbo; }\n')
                cc = ['powerpc-linux-gnu-gcc'] if alvo.startswith('ppc') else ['gcc', '-m32']
                subprocess.run(cc + ['-c', '-g', '-O0', str(fonte), '-o',
                                     str(pasta / 'obj/x360_passos.o')], check=True)
                shutil.copy2(pasta / 'obj/x360_passos.o', pasta / ('bt3_' + alvo))

        def confere():
            with contextlib.redirect_stderr(io.StringIO()):
                assert verifica(base, atual) == '11111111 diff:da39a3ee5e'

        confere()
        casos = [
            ('instrução x86', atual / 'x86/obj/x360_passos.o', b'\x55\x89\xe5', b'\x54\x89\xe5'),
            ('instrução PPC', atual / 'ppc/obj/x360_passos.o', b'\x94\x21', b'\x94\x22'),
            ('carimbo diferente', atual / 'x86/obj/x360_passos.o', b'22222222 diff:', b'33333333 diff:'),
            ('preenchimento', atual / 'ppc/obj/x360_passos.o', b'diff:da39a3ee5e\0\0', b'diff:da39a3ee5e\0X'),
            ('executável diferente', atual / 'x86/bt3_x86', b'\x55\x89\xe5', b'\x54\x89\xe5'),
            ('origens diferentes', base / 'x86r/CARIMBO', b'11111111', b'33333333'),
            ('origem suja', base / 'x86/CARIMBO', b'da39a3ee5e', b'1234567890'),
            ('atual suja', atual / 'x86/CARIMBO', b'da39a3ee5e', b'1234567890'),
        ]
        for nome, arquivo, antes, depois in casos:
            original = arquivo.read_bytes()
            assert antes in original, nome
            arquivo.write_bytes(original.replace(antes, depois, 1))
            try:
                try:
                    confere()
                except (OSError, ValueError, subprocess.CalledProcessError):
                    print(f'recusado: {nome}')
                else:
                    raise AssertionError(f'estrago aceito: {nome}')
            finally:
                arquivo.write_bytes(original)
            confere()
        objeto = atual / 'x86/obj/x360_passos.o'
        extra = objeto.with_name('extra.o')
        shutil.copy2(objeto, extra)
        try:
            try:
                confere()
            except ValueError:
                print('recusado: lista de objetos diferente')
            else:
                raise AssertionError('objeto extra aceito')
        finally:
            extra.unlink()
        confere()
    print('== tudo certo: oito variantes, nove estragos recusados e restauração')


if __name__ == '__main__':
    main()
