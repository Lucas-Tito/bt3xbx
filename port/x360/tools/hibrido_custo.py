#!/usr/bin/env python3
"""O que a carga híbrida vai fazer com cada entrada CRU_LE de uma instalação, e quanto custa, no x86 nativo.

Para cada entrada CRU_LE do manifesto (hibrido_memoria.entradas), roda sobre os bytes crus extraídos o mesmo chamado do
hibrido_carga.c:materializar (Conv_FormatoMedido, modo de bits, com o formato do manifesto) e anota o resultado
(1 aceita, -1 recusa, com a mensagem) e a mediana do tempo de REPETICOES conversões sobre uma cópia nova. Os
contêineres de menu (menu_pacote, menu_bpe, folha_bpe) não se materializam inteiros na carga; entram assim mesmo,
como referência do tamanho, e o resumo os separa. O tempo é do x86 do WSL, sem relação direta com o Xenon: serve
para comparar formatos entre si e com a mesma medida da USA.
  hibrido_custo.py MANIFESTO PASTA_CRU SAIDA.tsv [--repeticoes N]
Saída: rel, tam, formato, rc, ns (mediana), mensagem; no fim, o resumo por formato.
"""
import argparse
import ctypes
from pathlib import Path
import statistics
import subprocess
import tempfile
import time

from hibrido_memoria import entradas

RAIZ = Path(__file__).resolve().parents[3]
CONTEINERES = {'menu_pacote', 'menu_bpe', 'folha_bpe'}


def biblioteca(d):
    fontes = [str(p) for p in sorted((RAIZ/'port/x360/conv').glob('*.c')) if p.stem not in ('conv_jogo', 'conv_tool')]
    lib = Path(d)/'conv.so'
    subprocess.run(['gcc', '-shared', '-fPIC', '-std=c89', '-O2', '-w', '-o', str(lib), *fontes], check=True)
    c = ctypes.CDLL(str(lib))
    c.Conv_FormatoMedido.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_ulong,
                                     ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int, ctypes.c_void_p]
    c.Conv_FormatoMedido.restype = ctypes.c_int
    return c


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('manifesto', type=Path)
    p.add_argument('cru', type=Path)
    p.add_argument('saida', type=Path)
    p.add_argument('--repeticoes', type=int, default=5)
    a = p.parse_args()
    reg = entradas(a.manifesto)
    with tempfile.TemporaryDirectory(prefix='bt3-custo-') as d:
        c = biblioteca(d)
        bits = ctypes.create_string_buffer(0x900000 // 8 + 1)
        msg = ctypes.create_string_buffer(400)
        resumo = {}
        with a.saida.open('w') as out:
            out.write('rel\ttam\tformato\trc\tns\tmensagem\n')
            for rel, (tam, estado, tipo, _, _) in sorted(reg.items()):
                if estado != 2:
                    continue
                dados = (a.cru/rel).read_bytes()
                if len(dados) != tam:
                    raise SystemExit(f'{rel}: {len(dados)} bytes na pasta, {tam} no manifesto')
                tempos, rc = [], 0
                for _ in range(a.repeticoes):
                    buf = ctypes.create_string_buffer(dados, tam)
                    ctypes.memset(bits, 0, (tam + 7) // 8)
                    msg.value = b''
                    t0 = time.perf_counter_ns()
                    rc = c.Conv_FormatoMedido(tipo.encode(), rel.encode(), buf, tam, bits, msg, 400, None)
                    tempos.append(time.perf_counter_ns() - t0)
                ns = int(statistics.median(tempos))
                out.write(f'{rel}\t{tam}\t{tipo}\t{rc}\t{ns}\t{msg.value.decode("utf-8", "replace")}\n')
                r = resumo.setdefault(tipo, [0, 0, 0, 0, 0, 0])
                if rc == 1:
                    r[0] += 1; r[1] += tam; r[2] += ns; r[3] = max(r[3], tam)
                    if tam == r[3]:
                        r[4] = ns
                else:
                    r[5] += 1
    print('formato\taceitas\tMB\tms\tns/B\tmaior (bytes, ms)\trecusas\t(contêiner: só referência)')
    for tipo, (n, b, ns, maior, ns_maior, rec) in sorted(resumo.items()):
        print(f'{tipo}\t{n}\t{b / 1e6:.2f}\t{ns / 1e6:.2f}\t{ns / b if b else 0:.2f}\t{maior}, {ns_maior / 1e6:.2f}\t{rec}'
              + ('\tcontêiner' if tipo in CONTEINERES else ''))


if __name__ == '__main__':
    main()
