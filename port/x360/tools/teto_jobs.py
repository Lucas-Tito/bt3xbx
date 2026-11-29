"""Teto de compilações simultâneas das filas Python (c89.py, headless.py).

Cada compilação com o cl do XDK roda num wine próprio e as do gcc/clang não são leves: dez ou doze juntas, com outras
frentes ocupando a máquina, esgotam a memória e deixam o PC inutilizável. O teto vale BT3_JOBS (padrão 8); sem
variável, jobs() = min(núcleos, 8). BT3_JOBS=12 em máquina folgada, BT3_JOBS=2 em máquina apertada.
O mesmo teto vale nos scripts de shell (cl_jogo.sh, survey.sh), que leem a mesma variável.
"""
import os

PADRAO = 8


def teto():
    v = os.environ.get("BT3_JOBS", "")
    if v.strip():
        try:
            n = int(v)
        except ValueError:
            raise SystemExit("BT3_JOBS=%r: esperava um inteiro maior que zero" % v)
        if n < 1:
            raise SystemExit("BT3_JOBS=%r: esperava um inteiro maior que zero" % v)
        return n
    return PADRAO


def jobs(pedido=None):
    """Quantos processos usar: o pedido (ou os núcleos) limitado pelo teto."""
    return max(1, min(pedido or os.cpu_count() or 1, teto()))
