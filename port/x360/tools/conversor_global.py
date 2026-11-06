#!/usr/bin/env python3
"""Pesquisa 05: resume cargas e leituras observadas; não converte nem aprova ISOs.

Os bytes numéricos são a união das faixas lidas com largura maior que um,
inclusive as ambíguas. O plano repete essa união a cada carga da mesma origem:
é um orçamento conservador para a amostra, não uma receita de conversão.
"""
import argparse
import collections
import hashlib
import json
from pathlib import Path

import rastreio


def cargas(caminho):
    linhas = []
    anterior = -1
    for n, l in enumerate(caminho.read_text().splitlines(), 1):
        c = l.split('\t')
        if len(c) not in (5, 6) or c[0] not in ('arquivo', 'bpe', 'bloqueante', 'fila'):
            raise ValueError(f'carga inválida na linha {n}')
        tipo, vb, nome, ofs, tam = c[:5]
        vb, ofs, tam = int(vb), int(ofs), int(tam)
        ns = int(c[5]) if len(c) == 6 else 0
        if vb < anterior or min(ofs, tam, ns) < 0 or not nome:
            raise ValueError(f'carga fora de ordem ou negativa na linha {n}')
        anterior = vb
        linhas.append((tipo, vb, nome, ofs, tam, ns))
    if not linhas:
        raise ValueError('nenhuma carga')
    return linhas


def resumo(trace, eventos, dados, originais, programa):
    nome_pc = rastreio.simbolos(programa)
    por = {}
    for arq, ofs, tam, usos, esc, pcs, cop, impar, desal in rastreio.ler(trace):
        if arq.startswith('ELF:'):
            continue
        if min(ofs, usos, esc, cop, impar, desal) < 0 or tam & ~31:
            raise ValueError('rastreio inválido')
        d = por.setdefault(arq, {'posicoes': 0, 'numericas': 0, 'mistas': 0, 'reescritas': 0,
                                'desalinhadas': 0, 'leitores': collections.Counter(), '_bytes': bytearray()})
        d['posicoes'] += 1
        d['reescritas'] += esc > 0
        d['desalinhadas'] += desal > 0
        ws = rastreio.larguras(tam)
        if ws:
            d['numericas'] += 1
            d['mistas'] += bool(tam & 1) or len(ws) > 1
            for pc in pcs:
                d['leitores'][nome_pc(pc)] += 1
            fim = ofs + max(ws)
            if fim > 64 * 1024 * 1024:
                raise ValueError('origem acima do limite da sonda (64 MiB)')
            b = d['_bytes']
            if fim > len(b):
                b.extend(b'\0' * (fim - len(b)))
            b[ofs:fim] = b'\1' * (fim - ofs)
    if not por:
        raise ValueError('rastreio sem arquivos')
    eventos = cargas(eventos)
    volumes = collections.Counter()
    vezes = collections.Counter()
    for tipo, vb, arq, ofs, tam, ns in eventos:
        if tipo in ('arquivo', 'bpe'):
            volumes[arq] += tam
            vezes[arq] += 1
    cache = {}
    for arq, d in por.items():
        pai = arq.split('@0x')[0]
        if pai not in cache:
            a, b = dados / pai, originais / pai
            cache[pai] = not b.exists() or hashlib.sha256(a.read_bytes()).digest() != hashlib.sha256(b.read_bytes()).digest()
        d['modificado'] = cache[pai]
        d['bytes_numericos_unicos'] = sum(d.pop('_bytes'))
        d['cargas'] = vezes[arq]
        d['bytes_carregados'] = volumes[arq]
        # Não há fatias nos roteiros desta pesquisa. Rejeitar para não cobrar
        # a união do arquivo inteiro para cada bloco parcial de um fluxo.
        if any(t in ('arquivo', 'bpe') and a == arq and o != 0 for t, v, a, o, n, ns in eventos):
            d['plano_bytes'] = None
        else:
            d['plano_bytes'] = d['bytes_numericos_unicos'] * d['cargas']
        d['leitores'] = dict(d['leitores'].most_common())
    return {'metodo': __doc__, 'origens': por,
            'arquivos_bytes': sum(n for t, v, a, o, n, ns in eventos if t == 'arquivo'),
            'bpe_bytes': sum(n for t, v, a, o, n, ns in eventos if t == 'bpe'),
            'sem_origem_nos_eventos': sorted(set(por) - set(vezes))}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('rastreio', type=Path)
    p.add_argument('cargas', type=Path)
    p.add_argument('--dados', type=Path, required=True)
    p.add_argument('--originais', type=Path, required=True)
    p.add_argument('--programa', required=True)
    p.add_argument('--saida', type=Path, required=True)
    a = p.parse_args()
    r = resumo(a.rastreio, a.cargas, a.dados, a.originais, a.programa)
    a.saida.write_text(json.dumps(r, ensure_ascii=False, indent=2) + '\n')
    print(f"{len(r['origens'])} origens; arquivo {r['arquivos_bytes']} bytes, BPE {r['bpe_bytes']} bytes; sem aprovação da ISO")


if __name__ == '__main__':
    main()
