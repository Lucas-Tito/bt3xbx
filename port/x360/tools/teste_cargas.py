#!/usr/bin/env python3
"""Confere os contadores da pesquisa 05 e exige recusa de uma cópia adulterada."""
import os
from pathlib import Path
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
CASO = r'''
#include "cargas.c"
unsigned gPortVBlanks = 7;
size_t __real_Port_FileReadAt(const char *r, long o, void *b, size_t n) { return n - 2; }
void *__real_Bpe_Decode(void *s, void *d, int32_t *n) { *n = 12; return d; }
void __real_Load_RunBlocking(void) {}
void __real_Load_RunFileQueue(void) {}
int main(void) {
    char b[16]; int32_t n;
    __wrap_Port_FileReadAt("teste", 3, b, 10);
    __wrap_Port_FileReadAt("teste", 3, b, 10);
    __wrap_Bpe_Decode(b, b, &n);
    __wrap_Bpe_Decode(b, b, NULL);
    __wrap_Load_RunBlocking(); __wrap_Load_RunFileQueue();
    return 0;
}
'''


def confere(p):
    linhas = [l.split('\t') for l in p.read_text().splitlines()]
    esperado = [('arquivo', '7', 'teste', '3', '8')] * 2 + [('bpe', '7', '-', '0', '12')] * 2
    esperado += [(t, '7', '-', '7', '0') for t in ('bloqueante', 'fila')]
    if [tuple(l[:5]) for l in linhas] != esperado or any(len(l) != 6 or int(l[5]) < 0 for l in linhas):
        raise ValueError('contagens, repetições ou regiões incorretas')


def main():
    with tempfile.TemporaryDirectory(prefix='convglobal-cargas-') as tmp:
        p = Path(tmp)
        (p / 'cargas.c').write_bytes((RAIZ / 'port/x360/headless/cargas.c').read_bytes())
        (p / 'caso.c').write_text(CASO)
        subprocess.run(['clang', '-m32', '-O2', str(p / 'caso.c'), '-o', str(p / 'caso')], check=True)
        log = p / 'cargas.tsv'
        subprocess.run([str(p / 'caso')], env={**os.environ, 'BT3_CARGAS': str(log)}, check=True)
        confere(log)
        print('leituras parciais, repetição, BPE sem tamanho e regiões: corretos')
        log.write_text(log.read_text().replace('\tteste\t3\t8\t', '\tteste\t3\t10\t', 1))
        try:
            confere(log)
        except ValueError as e:
            print('cópia adulterada recusada:', e)
        else:
            raise RuntimeError('a contagem estragada foi aceita')
        subprocess.run([str(p / 'caso')], env={k: v for k, v in os.environ.items() if k != 'BT3_CARGAS'}, check=True)
    print('tudo certo')


if __name__ == '__main__':
    main()
