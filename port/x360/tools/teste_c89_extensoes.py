#!/usr/bin/env python3
"""Vê o verificador recusar extensões aceitas pelo GCC e ausentes no cl."""
from pathlib import Path
import subprocess
import sys
import tempfile

CHECA = Path(__file__).with_name('confere_limites_xdk.py')


def conferir(pasta, falha=None):
    r = subprocess.run([sys.executable, str(CHECA), 'c89', str(pasta)],
                       text=True, capture_output=True)
    if falha is None:
        assert r.returncode == 0, r.stdout + r.stderr
    else:
        assert r.returncode == 1, r.stdout + r.stderr
        assert 'extensão GNU sem suporte no cl: ' + falha in r.stdout, r.stdout
        print('RECUSOU:', falha)


def main():
    with tempfile.TemporaryDirectory(prefix='bt4-c89-', dir=Path.home()) as tmp:
        pasta = Path(tmp)
        (pasta / 'gs_gs_draw.c').write_text('void desenho(void) {}\n')
        fonte = pasta / 'menu.c'
        original = ('#line 20 "typeof.c"\n'
                    '/* __typeof__ e __auto_type só como texto. */\n'
                    'const char *texto = "typeof \\\"__typeof__\\\"";\n'
                    'void teste(void) { int *p = 0; (void)p; }\n')
        fonte.write_text(original)
        conferir(pasta)
        for token in ('__typeof__', '__typeof', 'typeof', '__auto_type'):
            declaracao = (f'{token} p = (int *)0;' if token == '__auto_type'
                          else f'{token}((int *)0) p = 0;')
            fonte.write_text('void teste(void) { ' + declaracao + ' (void)p; }\n')
            # Reproduz por que a prova anterior escondia o erro do XDK.
            if token != 'typeof':
                subprocess.run(['gcc', '-m32', '-std=c89', '-fsyntax-only', str(fonte)],
                               check=True, capture_output=True)
            conferir(pasta, token)
            fonte.write_text(original)
            conferir(pasta)
    print('C89: quatro extensões recusadas, literais e restaurações aceitos: tudo certo')


if __name__ == '__main__':
    main()
