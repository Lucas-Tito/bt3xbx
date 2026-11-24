#!/usr/bin/env python3
"""Prova de equivalencia entre duas rodadas do roteiros.sh do mesmo roteiro (por exemplo antes e depois de uma mudanca
que so deve mudar o tempo): o veredito, o rastro, as leituras, os saves, as imagens, os quadros da luta, as memorias
e o tempo de cada etapa.

    compara_rodadas.py PASTA_A PASTA_B       (as pastas $O/NOME das duas rodadas)

Sai com 1 se algo diferir fora do que se espera diferente: o hash da memoria inteira (coluna 2 das linhas do hash,
zerada de proposito na PPC com BT3_HASH_MEMORIA=0) nao entra, nem a contagem de globais do --tipos. As memorias
(.dump) e os pontos de cada tela so informam, nao reprovam: de builds diferentes nao saem iguais byte a byte (o mapa
das globais muda com qualquer variavel nova, e a raiz da rodada fica em caminhos dentro da memoria); quem julga a
memoria e o memdiff, e o resumo dele esta no veredito. Para memorias byte a byte, a mesma build e a mesma raiz.
"""
import hashlib
import os
import re
import sys


def md5(p):
    h = hashlib.md5()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def texto(p, filtro=None):
    try:
        L = open(p, errors="replace").read().split("\n")
    except OSError:
        return None
    return [l for l in L if filtro is None or filtro(l)]


def quadros_luta(p):
    # so o que importa da luta (vida, posicoes, relogio, gerador): as colunas 4 em diante das linhas "hp"
    L = texto(p, lambda l: " hp " in l)
    return None if L is None else [" ".join(l.split()[0:1] + l.split()[3:]) for l in L]


def arvore(d):
    r = {}
    for raiz, _, fs in os.walk(d):
        for f in fs:
            p = os.path.join(raiz, f)
            r[os.path.relpath(p, d)] = md5(p)
    return r


def tempos(p):
    t = {}
    for l in texto(p) or []:
        if "\t" in l:
            k, v = l.rsplit("\t", 1)
            k = re.sub(r".*/", "", k) if k.startswith("/") else k
            try:
                t[k] = float(v)
            except ValueError:
                pass
    return t


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    A, B = sys.argv[1:3]
    ruim = []

    def linha(nome, igual, detalhe=""):
        print(f"  {'igual    ' if igual else 'DIFERENTE'}  {nome}{(': ' + detalhe) if detalhe else ''}")
        return igual

    def confere(nome, a, b, obrigatorio=True):
        ok = a is not None and a == b
        linha(nome, ok, "" if ok else ("ausente" if a is None or b is None else f"{len(a)} e {len(b)} itens"))
        if not ok and obrigatorio:
            ruim.append(nome)

    # veredito: o resumo do semmapa (sem os tempos e caminhos) e a ultima linha de tudo certo da rodada
    def sem_tempo(p):
        # (a linha "--tipos: N globais ... de M com tipo" conta as globais da build: muda com qualquer variavel nova)
        L = texto(p, lambda l: True)
        return None if L is None else [re.sub(r"\d+", "N", l) if "--tipos:" in l else l for l in L]
    confere("veredito (semmapa.txt)", sem_tempo(f"{A}/semmapa.txt"), sem_tempo(f"{B}/semmapa.txt"))
    for n in ("telas_a.txt", "telas_b.txt", "telas_p.txt", "telas_r.txt"):
        if os.path.exists(f"{A}/{n}") or os.path.exists(f"{B}/{n}"):
            confere(f"rastro ({n})", texto(f"{A}/{n}"), texto(f"{B}/{n}"))
    for n in ("ppcsm.txt", "x86_a.txt", "gdb.txt"):
        f = lambda l: l.startswith("LEU ")
        if texto(f"{A}/{n}", f):
            confere(f"leituras de arquivo (LEU) em {n}", texto(f"{A}/{n}", f), texto(f"{B}/{n}", f))
    confere("arquivos lidos (lidos.txt)", texto(f"{A}/lidos.txt"), texto(f"{B}/lidos.txt"))
    for s in ("sa", "sq"):
        if os.path.isdir(f"{A}/{s}"):
            ta, tb = arvore(f"{A}/{s}"), arvore(f"{B}/{s}") if os.path.isdir(f"{B}/{s}") else None
            confere(f"saves ({s}, {len(ta)} arquivos)", ta, tb)
    for b in ("x86", "ppc"):
        if os.path.isdir(f"{A}/img/{b}"):
            ia = {k: v for k, v in arvore(f"{A}/img/{b}").items() if k.endswith(".ppm")}
            ib = {k: v for k, v in arvore(f"{B}/img/{b}").items() if k.endswith(".ppm")} if os.path.isdir(f"{B}/img/{b}") else None
            confere(f"imagens ({b}, {len(ia)} ppm)", ia, ib)
    for n in ("ha.txt", "hq.txt", "hm.txt"):
        qa, qb = quadros_luta(f"{A}/{n}"), quadros_luta(f"{B}/{n}")
        if qa:
            confere(f"quadros da luta em {n} ({len(qa)} quadros)", qa, qb)
    # as memorias: depois do corte do GS podem diferir de proposito, por isso so informam
    for n in ("hm.txt.dump", "hq.txt.dump"):
        if os.path.exists(f"{A}/{n}"):
            confere(f"memoria do fim ({n})", md5(f"{A}/{n}"), md5(f"{B}/{n}") if os.path.exists(f"{B}/{n}") else None, False)
    mems = sorted(d for d in os.listdir(A) if d.startswith("mem_") and os.path.isdir(f"{A}/{d}"))
    dif = []
    for d in mems:
        for n in ("hm.txt.dump", "hq.txt.dump"):
            pa, pb = f"{A}/{d}/{n}", f"{B}/{d}/{n}"
            if os.path.exists(pa) and (not os.path.exists(pb) or md5(pa) != md5(pb)):
                dif.append(f"{d}/{n}")
    linha(f"memorias das telas ({len(mems)} pontos; informativo)", not dif, ", ".join(dif[:6]) + (" ..." if len(dif) > 6 else ""))
    # tempos
    ta, tb = tempos(f"{A}/tempos.tsv"), tempos(f"{B}/tempos.tsv")
    print("  tempos (s), A contra B:")
    for k in sorted(set(ta) | set(tb)):
        print(f"    {k:40s} {ta.get(k, float('nan')):9.1f} {tb.get(k, float('nan')):9.1f}")
    print("equivalentes" if not ruim else "DIFERENTES: " + "; ".join(ruim))
    sys.exit(1 if ruim else 0)


main()
