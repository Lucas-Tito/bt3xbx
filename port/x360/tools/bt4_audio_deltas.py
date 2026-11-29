#!/usr/bin/env python3
"""Diagnóstico nominal BT3 após o Tag Team, sem alterar o aceite de som.py.

Compara SOM_BASE SOM_ATUAL GRAVACAO_BASE GRAVACAO_ATUAL. As classes abaixo
explicam mudanças de representação lidas nos fontes. Resíduos são falhas,
não exceções novas do comparador oficial. Não prova fim de roteiro.
"""
from collections import Counter
import difflib
from pathlib import Path
import re
import sys

import som


def exige(condicao, motivo):
    if not condicao:
        raise ValueError(motivo)


def rastro(texto, atual):
    linhas = []
    classes = Counter()
    criados = []
    fila = 0
    for linha in texto.splitlines():
        p = linha.split()
        exige(len(p) >= 2 and re.fullmatch(r'\d+(?:-\d+)?', p[0]), 'linha sem vblank')
        if p[1] != 'se':
            exige(fila == 0, 'fila RPC sem todos os comandos no rastro')
        if p[1:3] == ['rpc', '0xd']:
            exige(len(p) == 5 and p[3] == 'n', 'fila RPC inválida')
            fila = int(p[4])
            exige(0 < fila <= 32, 'fila fora da cobertura atual do rastreador')
        if p[1] == 'se':
            exige(fila > 0, 'comando sem fila')
            fila -= 1
            exige(len(p) == 18 and p[2::2] ==
                  ['tipo', 'laco', 'handle', 'banco', 'id', 'vol', 'pan', 'pitch'], 'comando inválido')
            tipo, banco = int(p[3]), int(p[9])
            exige(tipo in (0, 1, 2), 'tipo de comando desconhecido')
            if atual and tipo in (0, 1):
                exige(0 <= banco < 8, 'banco adicional ativo no BT3 comum')
                p[9] = str(1 << banco)
                classes['banco: índice para máscara'] += 1
        if p[1] == 'create':
            criados.append(p[2])
        if p[1] == 'rpc' and p[2] == '0x7':
            exige(p == ['2', 'rpc', '0x7', 'tam', '8',
                         '0x3fff' if atual else '0xff', '0x7f'], 'máscara/volume inicial inesperados')
            if atual:
                p[5] = '0xff'
                classes['máscara dos 14 bancos'] += 1
        if p[1] == 'dma':
            exige(len(p) == 9 and p[3] == '->' and p[4].startswith('iop') and
                  p[5] == 'tam' and p[7:] == ['modo', '0'], 'DMA desconhecido')
            exige(int(p[2], 16) > 0 and int(p[6]) > 0, 'DMA vazio')
            p[2] = 'ORIGEM'
            classes['origem DMA deslocada, destino/tamanho/modo preservados'] += 1
        if atual and p[1] == 'stat':
            extras = [x for x in p[2:] if re.fullmatch(r'p(?:[6-9]|1\d|2[01])=\d+', x)]
            if extras:
                exige(extras == [f'p{i}=0' for i in range(6, 22)], 'estado ativo ou incompleto dos canais extras')
                p = [x for x in p if x not in extras]
                classes['consulta dos 16 canais extras parados'] += 1
        if atual and len(p) >= 3 and re.fullmatch(r'p(?:[6-9]|1\d|2[01])', p[2]):
            exige((p[1] == 'create' and p[3:] == ['maxnch', '2', 'worksize', '197092']) or
                  (p[1] == 'stop' and len(p) == 3) or
                  (p[1] == 'pause' and p[3:] in (['0'], ['1'])),
                  'operação ativa/desconhecida no canal extra')
            classes['canal extra: '+p[1]] += 1
            continue
        linhas.append(' '.join(p))
    exige(fila == 0, 'fila final truncada')
    exige(criados == [f'p{i}' for i in range(22 if atual else 6)], 'canais criados fora de ordem')
    exige(any(' start ' in l for l in linhas), 'rastro sem reprodução')
    # BtlScript_StopVoices passou de dois laços para um laço por ator.
    if not atual:
        for i in range(len(linhas)-3):
            vb = linhas[i].split()[0]
            if linhas[i:i+4] == [f'{vb} stop p{p}' for p in (4, 5, 2, 3)]:
                linhas[i:i+4] = [f'{vb} stop p{p}' for p in (4, 2, 5, 3)]
                classes['BtlScript_StopVoices: ordem por ator'] += 1
    return linhas, classes


def compara_rastro(base, atual):
    a, ca = rastro(base, False)
    b, cb = rastro(atual, True)
    print('RASTRO base:', dict(ca))
    print('RASTRO atual:', dict(cb))
    # A chamada nova Voice_Stop só é explicada se a base já leu fim do PCM.
    # O mixer confere separadamente que nenhum bloco audível desapareceu.
    estados, antes = {}, []
    for linha in a:
        antes.append(dict(estados))
        p = linha.split()
        if p[1] == 'stat':
            for item in p[2:]:
                chave, valor = item.split('=')
                estados[chave] = int(valor)
        elif p[1] == 'start':
            estados[p[2]] = -1
        elif p[1] == 'stop':
            estados[p[2]] = 0
    antes.append(dict(estados))
    residuos = []
    for op, i, j, k, l in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if op == 'equal':
            continue
        extras = [x.split() for x in b[k:l]]
        if op == 'insert' and all(len(x) == 3 and x[1] == 'stop' and x[2] in ('p4', 'p5') and
                                  antes[i].get(x[2]) == 5 and
                                  i > 0 and int(a[i-1].split()[0].split('-')[-1]) <= int(x[0]) and
                                  (i == len(a) or int(x[0]) <= int(a[i].split()[0].split('-')[0]))
                                  for x in extras):
            print('Voice_Stop após estado 5:', '; '.join(b[k:l]))
        else:
            residuos.append((op, a[i:j], b[k:l]))
    for op, aa, bb in residuos[:8]:
        print('RESÍDUO', op, aa[:5], bb[:5])
    exige(not residuos, f'{len(residuos)} diferenças de rastro sem classe')


def gravação(nome):
    regs = som.le_gravacao(nome)
    exige(Path(nome).stat().st_size == 32*len(regs)+sum(r[4]*4 for r in regs if r[7] & 1),
          'gravação truncada ou com cauda')
    chaves = [(r[0], r[1], r[2]) for r in regs]
    exige(len(set(chaves)) == len(regs), 'bloco repetido')
    exige(any(r[0] == 0 for r in regs) and any(r[0] == 1 and r[7] & 1 for r in regs),
          'gravação sem ADX ou efeitos com som')
    return regs, dict(zip(chaves, regs))


def silencio(r):
    h = 0xcbf29ce484222325
    for _ in range(r[4]*4):
        h = (h*0x100000001b3) & 0xffffffffffffffff
    return r[0] == 0 and r[4] > 0 and r[4] == r[5] and r[6] == r[7] == 0 and r[9] == h


def compara_mixer(base, atual):
    a, aa = gravação(base)
    b, bb = gravação(atual)
    faltam = aa.keys()-bb.keys()
    exige(not bb.keys()-aa.keys(), 'blocos novos no mixer')
    exige(all(aa[k] == bb[k] for k in bb), 'PCM, ganho, falta, vozes ou cabeçalho comum diferente')
    exige(all(silencio(aa[k]) for k in faltam), 'bloco removido diferente de silêncio completo')
    exige([r for r in a if (r[0], r[1], r[2]) in bb] == b, 'ordem dos blocos comuns diferente')
    print(f'MIXER: {len(a)}/{len(b)} blocos; {len(bb)} comuns exatos; {len(faltam)} silêncios exclusivos da base')


def main():
    exige(len(sys.argv) == 5, 'Uso: bt4_audio_deltas.py SOM_BASE SOM_ATUAL GRAVACAO_BASE GRAVACAO_ATUAL')
    compara_rastro(Path(sys.argv[1]).read_text(), Path(sys.argv[2]).read_text())
    compara_mixer(*sys.argv[3:])
    print('DIAGNÓSTICO CONFORME: classes explicadas; som.py e referências oficiais permanecem integrais')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, IndexError) as erro:
        print('FALHA:', erro)
        sys.exit(1)
