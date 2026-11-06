#!/usr/bin/env python3
"""Exercita a coleta de vários pontos sem jogo, dados ou emulador."""
from pathlib import Path
import os
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
CODIGO = r'''
#include <sys/mman.h>
#include "port/x360/headless/memoria.c"
unsigned gPortVBlanks;
int gPortResim;
void *gBtlPool;
static BtlPool pool;
static unsigned dados[4], chamadas;
void Port_HeapRegion(uint8_t **p, uint32_t *n) { *p = (uint8_t *)dados; *n = sizeof(dados); }
void *__real_BtlPool_Alloc(int s, int n) { return dados; }
void __real_BtlPool_Reset(int s) {}
void __real_BtlPool_Free(int s, void *p) {}
void __real_BtlPool_Init(int a) { gBtlPool = &pool; }
void __real_BtlPool_Term(void) {}
void __real_Port_StateLog(unsigned v, const void *f, unsigned n) { chamadas++; }
int main(int argc, char **argv) {
    FILE *fp;
    unsigned i;
    void *p = mmap((void *)0x70000000, 0x4000, PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (p == MAP_FAILED) return 3;
    fp = fopen(argv[1], "w");
    fprintf(fp, "0 %llx\n1 %llx\n", (unsigned long long)(uintptr_t)&gPortResim,
            (unsigned long long)(uintptr_t)&gPortVBlanks + (getenv("BT3_TESTE_CARIMBO") != NULL));
    fprintf(fp, "%llx %llx\n", (unsigned long long)(uintptr_t)dados, (unsigned long long)sizeof(dados));
    fclose(fp);
    __wrap_BtlPool_Init(0);
    __wrap_BtlPool_Alloc(BTL_POOL_SLOT_COUNT-1, 16);
    __wrap_BtlPool_Reset(BTL_POOL_SLOT_COUNT-1);
    __wrap_BtlPool_Alloc(9, 16);
    __wrap_BtlPool_Free(9, dados);
    if (getenv("BT3_TESTE_SLOT")) __wrap_BtlPool_Alloc(BTL_POOL_SLOT_COUNT, 16);
    for (i = 1; i <= 4; i++) {
        dados[0] = i;
        __wrap_Port_StateLog(i, 0, 0);
    }
    return chamadas == 4 ? 0 : 4;
}
'''


def main():
    with tempfile.TemporaryDirectory(prefix='teste-memorias-', dir=Path.home()) as tmp:
        d = Path(tmp)
        (d / 'teste.c').write_text(CODIGO)
        exe = d / 'teste'
        subprocess.run(['gcc', '-std=gnu99', '-O2', '-no-pie', '-I', str(RAIZ), '-I', str(RAIZ/'include'),
                        '-I', str(RAIZ/'port/include'), '-DPORT_TEST_X360', '-include', 'port_compat.h',
                        str(d / 'teste.c'), '-o', str(exe)], check=True)
        lista = d / 'pontos'
        lista.write_text(f'2 {d}/dois\n4 {d}/quatro\n2 {d}/repetido\n')
        env = {k: v for k, v in os.environ.items() if not k.startswith('BT3_')}
        env['BT3_MEMORIAS'] = str(lista)
        subprocess.run([str(exe), str(exe) + '.mem'], env=env, check=True)
        for ext in ('dump', 'pages', 'pool'):
            assert (d / f'dois.{ext}').read_bytes() == (d / f'repetido.{ext}').read_bytes()
        assert (d / 'dois.dump').read_bytes() != (d / 'quatro.dump').read_bytes()
        assert (d / 'dois.pool').read_text().startswith('POOL 1 2 ')
        assert (d / 'quatro.pool').read_text().startswith('POOL 1 4 ')
        linhas = (d / 'dois.pool').read_text().splitlines()
        slots = [l for l in linhas if l.startswith('S ')]
        assert len(slots) == 25 and slots[-1] == 'S 24 1 0', linhas
        assert not any(l.startswith('A ') for l in linhas), 'reset/liberação conservaram alocações mortas'
        env['BT3_TESTE_SLOT'] = '1'
        subprocess.run([str(exe), str(exe) + '.mem'], env=env, check=True)
        assert (d / 'dois.pool').read_text().splitlines()[0].endswith(' 1'), 'slot inválido aceito'
        del env['BT3_TESTE_SLOT']
        env['BT3_TESTE_CARIMBO'] = '1'
        r = subprocess.run([str(exe), str(exe) + '.mem'], env=env, capture_output=True, text=True)
        assert r.returncode == 2 and 'carimbo de outra build' in r.stderr, r
        del env['BT3_TESTE_CARIMBO']
        for texto in ('', 'inválido\n', '0 destino\n', '2 destino lixo\n', '2 destino\n' * 129):
            lista.write_text(texto)
            r = subprocess.run([str(exe), str(exe) + '.mem'], env=env, capture_output=True, text=True)
            assert r.returncode == 2 and 'FALHA:' in r.stderr, r
        print('memórias: três destinos, 25 slots, reset sem arena, liberação, slot inválido, carimbo e cinco listas inválidas: tudo certo')


if __name__ == '__main__':
    main()
