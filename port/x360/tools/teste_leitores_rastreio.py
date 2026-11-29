#!/usr/bin/env python3
"""A lista de leitores do rastreio (roteiros.leitores): "cheia" é nenhuma vaga vazia, com 4 ou com 8 vagas.

Uso: teste_leitores_rastreio.py

O rastreio grava as vagas da lista de pcs de cada posição (as vazias com zero). A lista encheu, e pode haver um leitor
que ela não anotou, quando nenhuma vaga ficou vazia. O id de item do GSDT (comando 12) é lido por mais de quatro
chamadas das mesmas duas funções: com 4 vagas a lista enchia e o veredito por leitor falhava; com 8 a mesma leitura
deixa vagas vazias. Mutante: "cheia" pelo número de pcs diferente de 4 (a conta antiga) é acusado.
"""
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import roteiros  # noqa: E402


def linha(arq, ofs, pcs, vagas):
    todas = list(pcs) + [0] * (vagas - len(pcs))
    return f"{arq}\t{ofs}\t2\t5\t0\t{','.join(f'{p:08x}' for p in todas)}\t0\t0\t0\t00000000,00000000,00000000,00000000\t" \
           "00000000,00000000,00000000,00000000\n"


def provas(leitores):
    falhas = []
    casos = [
        ("4 vagas ocupadas (rodada antiga)", linha("a.bin", 1, [0x1000, 0x1004, 0x1008, 0x100C], 4), True),
        ("4 vagas, 3 ocupadas", linha("a.bin", 1, [0x1000, 0x1004, 0x1008], 4), False),
        ("8 vagas, 4 ocupadas (a leitura que enchia as 4)", linha("a.bin", 1, [0x1000, 0x1004, 0x1008, 0x100C], 8), False),
        ("8 vagas ocupadas", linha("a.bin", 1, [0x1000 + 4 * i for i in range(8)], 8), True),
    ]
    for nome, texto, cheia in casos:
        with tempfile.NamedTemporaryFile("w", suffix=".tsv") as f:
            f.write(texto)
            f.flush()
            r = leitores(f.name, sys.executable, {("a.bin", 1)})
        v = r.get(("a.bin", 1))
        if v is None or v[1] != cheia:
            falhas.append(f"{nome}: cheia={v and v[1]}, esperado {cheia}")
    return falhas


def main():
    falhas = provas(roteiros.leitores)
    for f in falhas:
        print("FALHA:", f)
    if falhas:
        return 1
    print("lista de leitores: cheia só sem vaga vazia, com 4 ou 8 vagas")
    original = roteiros.leitores

    def mutante(rastreio, prog, chaves):  # a conta antiga: cheia com 4 pcs diferentes, qualquer que seja o número de vagas
        r = original(rastreio, prog, chaves)
        out = {}
        for k, (fs, _) in r.items():
            n = 0
            for l in open(rastreio):
                c = l.split("\t")
                if (c[0], int(c[1])) == k:
                    n = len([p for p in c[5].split(",") if int(p, 16)])
            out[k] = (fs, n >= 4)
        return out
    if not provas(mutante):
        print("FALHA: o mutante da conta antiga (4 pcs) passou")
        return 1
    print("ACUSOU o mutante: cheia com 4 pcs diferentes")
    print("teste_leitores_rastreio: tudo certo; 1 mutante acusado")
    return 0


if __name__ == "__main__":
    sys.exit(main())
