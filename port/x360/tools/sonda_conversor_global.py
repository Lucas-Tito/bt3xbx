#!/usr/bin/env python3
"""Rastreia consumidores reais de recursos que variaram nas dublagens.

Somente x86 nativa. O fread da sonda marca origem; só os módulos do jogo
recebem instrumentação. Não repara, converte ou preenche a origem.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess

import rastreio

RAIZ = Path(__file__).resolve().parents[3]
COLA = r'''
#include "rastreio.c"
unsigned gPortVBlanks;
extern void __real_free(void *);
void __wrap_free(void *p) { resolver(); __real_free(p); }
extern int __real_munmap(void *, size_t);
int __wrap_munmap(void *p, size_t n) { resolver(); return __real_munmap(p,n); }
extern size_t __real_fread(void *, size_t, size_t, FILE *);
size_t __wrap_fread(void *p, size_t n, size_t m, FILE *fp) {
    size_t got = __real_fread(p,n,m,fp), i;
    const char *nome = getenv("BT3_ORIGEM_SONDA");
    if (sAtivo && nome) {
        uint64_t f = (uint64_t)arquivo(nome) << 40;
        for (i=0; i<got*n; i++) marcar((uint32_t)(uintptr_t)p+i, f|i);
        carga("arquivo",nome,0,got*n);
    }
    return got;
}
'''


def u(b, o):
    return struct.unpack_from('<I', b, o)[0]


def conferir(casos):
    if not casos or any(c['codigo'] or not c['leitores'] for c in casos):
        raise ValueError('sonda incompleta: conferir tabela e logs')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--dados-latino', type=Path, required=True)
    p.add_argument('--dados-br', type=Path, required=True)
    a = p.parse_args()
    d = a.trabalho.resolve()
    if d.is_relative_to(RAIZ):
        raise ValueError('dados da sonda precisam ficar fora do repositório')
    d.mkdir(parents=True, exist_ok=True)
    (d / 'cola.c').write_text(COLA)
    (d / 'rastreio.c').write_bytes((RAIZ / 'port/x360/headless/rastreio.c').read_bytes())
    (d / 'malloc.h').write_text('#undef malloc\n')
    cc = ['clang', '-m32', '-O2', '-g', '-w', '-DM2CTX', '-DPORT', '-std=gnu89',
          '-ffp-contract=off', '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections',
          '-I', str(RAIZ / 'include'), '-include', str(RAIZ / 'port/include/port_compat.h'),
          '-include', str(d / 'malloc.h')]
    instr = ['-fsanitize=kernel-address', '-mllvm', '-asan-instrumentation-with-call-threshold=0',
             '-mllvm', '-asan-stack=0', '-mllvm', '-asan-globals=0',
             '-mllvm', '-asan-skip-promotable-allocas=0', '-mllvm', '-asan-use-stack-safety=0',
             '-mllvm', '-aggressive-instcombine-max-scan-instrs=0', '-fno-slp-vectorize', '-fno-vectorize']
    grupos = {'labios': ('teste_labios_modelo.c', ['bobj_a.c']),
              'camera': ('teste_cameras_dublagens.c', ['btl_demo_cam.c']),
              'conjuntos': ('teste_conjuntos_dublagens.c', ['eft_h.c', 'eft_s.c', 'btl_scene.c']),
              'indices': ('teste_indices_cameras.c', ['eft_k.c', 'btl_scene.c']),
              'compacto': ('teste_pacote_personagem.c', ['btl_scene.c', 'eft_q.c'])}
    subprocess.run([*cc, '-c', str(d / 'cola.c'), '-o', str(d / 'cola.o')], check=True)
    for tipo, (h, fontes) in grupos.items():
        objs = [d / 'cola.o']
        for fonte, flags in [(RAIZ / 'port/x360/headless' / h, [])] + [(RAIZ / 'src/battle' / f, instr) for f in fontes]:
            obj = d / (fonte.stem + '.o')
            subprocess.run([*cc, *flags, '-c', str(fonte), '-o', str(obj)], check=True)
            objs.append(obj)
        subprocess.run(['clang', '-m32', '-no-pie', '-Wl,--gc-sections',
                        *['-Wl,--wrap=' + s for s in ('fread', 'memcpy', 'memmove', 'memset', 'free', 'munmap')],
                        *map(str, objs), '-o', str(d / tipo)], check=True)
    casos = []

    def caso(iso, id, tipo, b, inicio=0):
        nome = f'{iso}-{id:05d}-{tipo}-{inicio:x}'
        raw = d / 'recurso.bin'
        raw.write_bytes(b)
        trace = d / (nome + '.tsv')
        env = {**os.environ, 'BT3_RASTREIO': str(trace), 'BT3_RASTREIO_BITS': '18',
               'BT3_ORIGEM_SONDA': f'pzs3us1/{id:05d}.bin@0x{inicio:X}#sonda',
               'BT3_CARGAS': str(d / (nome + '-cargas.tsv'))}
        r = subprocess.run([str(d / tipo), str(raw)], env=env, capture_output=True, timeout=30)
        (d / (nome + '.log')).write_bytes(r.stdout + r.stderr)
        leitores = {}
        if trace.exists():
            simbolo = rastreio.simbolos(str(d / tipo))
            for arq, ofs, tam, usos, esc, pcs, cop, impar, desal in rastreio.ler(trace):
                if tam & 30:
                    for pc in pcs:
                        f = simbolo(pc)
                        leitores[f] = leitores.get(f, 0) + 1
        casos.append({'caso': nome, 'codigo': r.returncode, 'bytes': len(b), 'leitores': leitores})
        print(nome, r.returncode, leitores, flush=True)

    # Mesmas famílias das r10 a r16; seleção de amostras não escolhe receita.
    for iso, dados, ids in [('latino', a.dados_latino, [1476, 1765, 1769, 1680, 2348]),
                           ('br-beta2', a.dados_br, [1483, 2153, 1635, 2446])]:
        for id in ids:
            caso(iso, id, 'labios', (dados / f'pzs3us1/{id:05d}.bin').read_bytes())
    for id in [1772, 2112, 2422, 2532, 3002, 3012]:
        b = (a.dados_br / f'pzs3us1/{id:05d}.bin').read_bytes()
        base = u(b, 24)
        caso('br-beta2', id, 'indices', b[base:], base)
        x = base + u(b, base + 32)
        ativos = [x + (u(b, x + j * 4) & ~3) for j in range(1, 4)
                  if u(b, x + j * 4) != u(b, x + (j + 1) * 4)]
        for k, ini in enumerate(ativos):
            fim = ativos[k + 1] if k + 1 < len(ativos) else len(b)
            caso('br-beta2', id, 'camera', b[ini:fim], ini)
    b = (a.dados_br / 'pzs3us1/01782.bin').read_bytes()
    base = u(b, 24)
    x, y, z = (base + u(b, base + k * 4) for k in (2, 3, 4))
    cam = base + u(b, base + 32)
    for ini, fim in [(x, y), (y, z)]:
        caso('br-beta2', 1782, 'conjuntos', b[ini:fim], ini)
    caso('br-beta2', 1782, 'camera', b[cam + 64:], cam + 64)
    caso('br-beta2', 1782, 'indices', b[base:], base)
    for iso, dados, ids in [('latino', a.dados_latino, [2012, 2022, 2212, 2242, 2532, 2922]),
                           ('br-beta2', a.dados_br, [2142])]:
        for id in ids:
            b = (dados / f'pzs3us1/{id:05d}.bin').read_bytes()
            base, fim = u(b, 24), u(b, 28)
            caso(iso, id, 'compacto', b[base:fim], base)
    (d / 'tabela.json').write_text(json.dumps(casos, ensure_ascii=False, indent=2) + '\n')
    (d / 'recurso.bin').unlink()
    conferir(casos)
    for campo, valor in [('codigo', 3), ('leitores', {})]:
        copia = [dict(c) for c in casos]
        copia[0][campo] = valor
        try:
            conferir(copia)
        except ValueError:
            print('tabela adulterada recusada:', campo)
        else:
            raise RuntimeError('tabela incompleta aceita')
    print('sondas encerradas; não aprova conversão global nem ISO inteira')


if __name__ == '__main__':
    main()
