#!/usr/bin/env python3
"""Complemento de save do BT4 (saves/bt4/card1 + native-bt4-custom.bin) nas duas builds, dentro de ~/vez.sh.

Uso: ensaio_save_bt4.py IMAGEM.idx REFERENCIA SAIDA [--desenvolvimento]

O BT4 guarda o save do jogo em saves/bt4/card1 e o equipamento dos personagens acima do slot 96 (a grade do BT4 tem
mais células que a do BT3) em saves/native-bt4-custom.bin: "BT4CUST1" + 153 slots de 56 bytes (24 x u16, s32, u16, u16),
na ordem de bytes da build (a PPC grava big-endian, a x86 little-endian). Pela imagem de teste, x86 e PPC (SEMMAPA=1):
  1. cria:      cartão vazio, New Game, painel do slot 113 (Broly SSJ3, que carrega o complemento), salvar pelas Opções:
                o cartão e o complemento nascem (zeros: o jogo não edita equipamento aqui); os dois cartões campo a campo;
  2. continua:  o cartão de 1 com um complemento semeado (valores distintos em cada campo, na ordem da build): Continue
                até o menu, painel (lê), salvar (regrava): o complemento volta igual ao semeado, e o da x86 e o da PPC
                têm os mesmos valores campo a campo (larguras certas, como a confere_save_mc.py);
  3. ausente:   o mesmo sem o complemento: o jogo cria zeros e grava no salvar;
  4. isolamento: o cartão do BT3 (saves/card1) não muda numa sessão do BT4, e o do BT4 não muda numa sessão do BT3;
  5. negativos: complemento truncado, de cabeçalho trocado, zerado ou ausente, sem cabeçalho, com byte a mais ou vazio:
                PortGame_CustomSlot recusa (fail: "native disc: Invalid BT4 equipment save...", saída 2), o jogo para
                no painel e nenhum arquivo muda (nem o complemento ruim é substituído por zeros);
  6. mutantes:  cada julgamento tem de falhar de propósito sobre cópias estragadas das saídas.
As builds precisam ser do HEAD limpo (CARIMBO), como no ensaio_jogo_imagem_bt4.py. Um emulador por vez (~/vez.sh).
"""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

import headless

RAIZ = Path(__file__).resolve().parents[3]
DADOS = 'BASLUS-21678DBZT3'
CAB = b'BT4CUST1'
SLOTS = 153
FMT = '24Hi2H'                        # um slot: 24 x u16, s32, u16, u16 = 56 bytes
TAMANHO = 8 + SLOTS * 56
ROTEIROS = RAIZ / 'port/x360/roteiros'
RUIM = re.compile(r'FALHA|abort|Segmentation|queda do port|sem conversor em|não implementado')


# ---------------------------------------------------------------- o complemento

def ordem(arq):
    return '<' if arq == 'x86' else '>'


def semente(arq):
    """O complemento com valores diferentes de zero e distintos por campo, na ordem de bytes da build. O jogo usa os
    campos ao abrir o painel (SaveCustom: 3 conjuntos de 8 números de item, 1 a 60 aqui; o nível, de 0 a 6, índice da
    tabela de experiência), então os valores têm de ser os de um save possível; os dois campos que ele não usa (s32 e
    u16 finais) levam números grandes, com os dois bytes de cada u16 diferentes. Uma troca de largura ou de ordem
    muda o valor lido de qualquer campo."""
    corpo = b''
    for s in range(SLOTS):
        ids = [1 + (7 * s + 3 * i) % 60 for i in range(24)]
        corpo += struct.pack(ordem(arq) + FMT, *ids, -(1000003 * s + 70001), s % 7, 0x8001 + s)
    return CAB + corpo


def campos(dados, arq):
    """Os slots como tuplas de valores, pela largura de cada campo; None se o arquivo não é um complemento."""
    if len(dados) != TAMANHO or dados[:8] != CAB:
        return None
    return [struct.unpack_from(ordem(arq) + FMT, dados, 8 + 56 * s) for s in range(SLOTS)]


def compara_complemento(x86, ppc):
    """Os mesmos valores campo a campo (x86 little-endian, PPC big-endian). Devolve a lista de divergências."""
    a, b = campos(x86, 'x86'), campos(ppc, 'ppc')
    if a is None or b is None:
        return ['o arquivo não é um complemento (tamanho ou cabeçalho)']
    div = []
    for s in range(SLOTS):
        for i, (u, v) in enumerate(zip(a[s], b[s])):
            if u != v:
                div.append(f'slot {97 + s} campo {i}: x86 {u:#x} contra PPC {v:#x}')
    return div


# ---------------------------------------------------------------- arquivos e rastro

def arvore(pasta):
    """caminho relativo -> sha1, de tudo o que está sob a pasta (um arquivo ou uma pasta)."""
    pasta = Path(pasta)
    if pasta.is_file():
        return {pasta.name: hashlib.sha1(pasta.read_bytes()).hexdigest()}
    return {str(p.relative_to(pasta)): hashlib.sha1(p.read_bytes()).hexdigest()
            for p in sorted(pasta.rglob('*')) if p.is_file()}


def bt4(saves):
    r = arvore(Path(saves) / 'bt4') if (Path(saves) / 'bt4').is_dir() else {}
    c = Path(saves) / 'native-bt4-custom.bin'
    if c.is_file():
        r['native-bt4-custom.bin'] = hashlib.sha1(c.read_bytes()).hexdigest()
    return r


def bt3(saves):
    return arvore(Path(saves) / 'card1') if (Path(saves) / 'card1').is_dir() else {}


def sentinela(saves, completo=True):
    """O cartão do BT3 (inventado: bytes quaisquer, nenhum dado do jogo) que a sessão do BT4 não pode tocar. Sem o
    arquivo de dados quando o roteiro usa "desbloqueia": o roteiro.c só aceita esse passo com card1/<dados> ausente
    (olha a pasta do BT3 mesmo no perfil BT4), então a sessão que cria o save do BT4 leva só os outros dois arquivos."""
    d = Path(saves) / 'card1' / DADOS
    d.mkdir(parents=True)
    if completo:
        (d / DADOS).write_bytes(bytes((i * 37 + 11) & 0xFF for i in range(16384)))
    (d / 'icon.sys').write_bytes(b'sentinela do cartao do BT3\n' * 8)
    (d / 'dbzsm.ico').write_bytes(bytes((i * 91 + 5) & 0xFF for i in range(5000)))


def mcflow(texto):
    return [int(m.group(1)) for l in texto.splitlines() for m in [re.match(r'mcflow (-?\d+) ', l)] if m]


def tem(texto, padrao):
    return any(re.match(padrao, l) for l in texto.splitlines())


def restos(saves):
    return [p.name for p in Path(saves).rglob('*') if p.is_file() and re.search(r'_tmp$|_new$|\.tmp$|\.new$', p.name)]


# ---------------------------------------------------------------- julgamentos (funções puras das sessões)
# s = dict(rc, texto, saves (Path), antes_bt3, antes_bt4, complemento_antes)

def comum(s, quer_rc=0, salvo=True):
    erros = []
    if s['rc'] != quer_rc:
        erros.append(f"saiu com {s['rc']} (esperado {quer_rc})")
    if quer_rc == 0:
        if not tem(s['texto'], r'roteiro: \S+ fim '):
            erros.append('o roteiro não chegou ao fim')
        for l in s['texto'].splitlines():
            if RUIM.search(l):
                erros.append('linha: ' + l.strip()[:140])
                break
        if salvo and not tem(s['texto'], r'roteiro: \S+ marca salvo '):
            erros.append('sem a marca "salvo"')
    if restos(s['saves']):
        erros.append(f"restos de gravação: {restos(s['saves'])}")
    return erros


def complemento(s):
    c = Path(s['saves']) / 'native-bt4-custom.bin'
    return c.read_bytes() if c.is_file() else None


def julga_cria(s):
    erros = comum(s)
    if 10 not in mcflow(s['texto']):
        erros.append('o New Game não abriu o "criar o save?" (McFlow 10)')
    if not tem(s['texto'], r'roteiro: \S+ marca painel '):
        erros.append('sem a marca "painel"')
    c = complemento(s)
    if c is None:
        erros.append('o complemento não foi gravado')
    elif len(c) != TAMANHO or c[:8] != CAB or any(c[8:]):
        erros.append(f'o complemento não é o de zeros esperado ({len(c)} bytes)')
    k = Path(s['saves']) / 'bt4/card1' / DADOS / DADOS
    if not k.is_file() or k.stat().st_size != 16384:
        erros.append('sem o arquivo de dados do cartão do BT4')
    if bt3(s['saves']) != s['antes_bt3']:
        erros.append('o cartão do BT3 mudou')
    return erros


def julga_continua(s, quer):
    erros = comum(s)
    mc = mcflow(s['texto'])
    if 19 not in mc or mc[mc.index(19) + 1:][:1] != [20]:
        erros.append('o boot não leu e carregou o save (McFlow 19 e depois 20)')
    if 10 in mc:
        erros.append('o título abriu o New Game (McFlow 10): sem o Continue')
    if not tem(s['texto'], r'tela 4 '):
        erros.append('não chegou ao menu principal')
    if not tem(s['texto'], r'roteiro: \S+ marca painel '):
        erros.append('sem a marca "painel"')
    c = complemento(s)
    if c is None:
        erros.append('o complemento sumiu')
    elif c != quer:
        erros.append('o complemento regravado não é o semeado (' + str(len(c)) + ' bytes)')
    if bt3(s['saves']) != s['antes_bt3']:
        erros.append('o cartão do BT3 mudou')
    return erros


def julga_negativo(s):
    erros = comum(s, quer_rc=2)
    mc = mcflow(s['texto'])
    if 19 not in mc or mc[mc.index(19) + 1:][:1] != [20]:
        erros.append('o Continue não chegou antes da recusa (McFlow 19 e 20)')
    if not tem(s['texto'], r'tela 4 '):
        erros.append('não chegou ao menu principal antes da recusa')
    if 'native disc: Invalid BT4 equipment save' not in s['texto']:
        erros.append('sem a mensagem de recusa do complemento')
    if tem(s['texto'], r'roteiro: \S+ marca painel ') or tem(s['texto'], r'roteiro: \S+ fim '):
        erros.append('o jogo passou do painel com o complemento ruim')
    if bt4(s['saves']) != s['antes_bt4']:
        erros.append('algum arquivo do BT4 mudou (o complemento ruim não pode ser substituído nem o cartão regravado)')
    if bt3(s['saves']) != s['antes_bt3']:
        erros.append('o cartão do BT3 mudou')
    return erros


def julga_bt3(s):
    erros = comum(s, salvo=False)
    if not (Path(s['saves']) / 'card1' / DADOS / DADOS).is_file():
        erros.append('a sessão do BT3 não gravou o cartão dele')
    if bt4(s['saves']) != s['antes_bt4']:
        erros.append('a sessão do BT3 mudou o cartão ou o complemento do BT4')
    return erros


# ---------------------------------------------------------------- execução

def roda(a, arq, nome, roteiro, saves, extra=None, bt3=False, dados=None):
    """Uma sessão (um emulador por vez: o chamador já está dentro do ~/vez.sh). Devolve a sessão (dict)."""
    pasta = a.saida / arq / nome
    pasta.mkdir(parents=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith('BT3_') and k not in ('PPC', 'SEMMAPA')}
    env.update(BT3_GS='none', BT3_SETTINGS='', BT3_SOUND_TICKS='1', BT3_NOMOVIE='1', BT3_MENU_ITEM4='0',
               BT3_WIDE='1', BT3_LEU='1', BT3_DESBLOQUEIO='1', BT3_ROTEIRO=str(ROTEIROS / (roteiro + '.txt')),
               BT3_SAVES=str(saves.resolve()), SEMMAPA='1')
    if not bt3:
        env.update(BT3_ISO=str(a.imagem.resolve()), BT3_IMAGEM_TESTE='1',
                   BT3_DATA=str(a.saida.resolve() / 'raiz-inexistente'))
        if arq == 'x86':
            env['BT3_ISO_REFERENCIA'] = str(a.referencia.resolve())
    elif arq == 'ppc':
        env.update(BT3_DATA=str(dados.resolve()), BT3_CONVERTIDOS=str((dados / 'mods/convertidos.txt').resolve()))
    env.update(extra or {})
    cmd = (['qemu-ppc'] if arq == 'ppc' else []) + [str(RAIZ / f'port/build/{arq}/bt3_{arq}')]
    with (pasta / 'output.txt').open('w') as f:
        try:
            rc = subprocess.run(cmd, cwd=RAIZ, env=env, stdout=f, stderr=subprocess.STDOUT,
                                stdin=subprocess.DEVNULL, timeout=a.teto).returncode
        except subprocess.TimeoutExpired:
            rc = 124
    (RAIZ / 'bt3_crash.txt').unlink(missing_ok=True)
    s = dict(rc=rc, texto=(pasta / 'output.txt').read_text(errors='replace'), saves=saves, pasta=pasta)
    return s


def prepara(a, arq, nome, de=None, complemento_bytes=None, sem_complemento=False, com_bt3=True, completo=True):
    """A pasta de saves de uma sessão: cópia de outra (o cartão do BT4 de uma etapa anterior), o complemento posto."""
    saves = a.saida / arq / (nome + '-saves')
    saves.mkdir(parents=True)
    if de is not None:
        if (de / 'bt4').is_dir():
            shutil.copytree(de / 'bt4', saves / 'bt4')
        if (de / 'native-bt4-custom.bin').is_file() and not sem_complemento:
            shutil.copy(de / 'native-bt4-custom.bin', saves / 'native-bt4-custom.bin')
    if complemento_bytes is not None:
        (saves / 'native-bt4-custom.bin').write_bytes(complemento_bytes)
    if com_bt3:
        sentinela(saves, completo)
    return saves


def principal(a):
    a.saida.mkdir(parents=True, exist_ok=False)
    carimbo = headless.carimbo()
    if not a.desenvolvimento:
        if subprocess.check_output(['git', 'status', '--porcelain'], cwd=RAIZ).strip():
            raise SystemExit('o ensaio exige HEAD limpo (ou --desenvolvimento)')
        for alvo in ('x86', 'ppc'):
            if (RAIZ / f'port/build/{alvo}/CARIMBO').read_text() != carimbo:
                raise SystemExit('build de outra origem: ' + alvo)
    resultado, falhas = {}, []

    def julga(nome, erros):
        resultado[nome] = erros
        print(('ok    ' if not erros else 'FALHA ') + nome + ('' if not erros else ': ' + '; '.join(erros)), flush=True)
        if erros:
            falhas.append(nome)

    sessoes, cartoes = {}, {}
    for arq in ('x86', 'ppc'):
        # 1. cria (cartão do BT3 inventado ao lado)
        saves = prepara(a, arq, 'cria', completo=False)
        antes = bt3(saves)
        s = roda(a, arq, 'cria', 'bt4_save_cria', saves)
        s.update(antes_bt3=antes)
        julga(f'{arq}: cria', julga_cria(s))
        sessoes[arq, 'cria'] = s
        cartoes[arq] = saves
        # 2. continua com o complemento semeado
        quer = semente(arq)
        saves = prepara(a, arq, 'continua', de=cartoes[arq], complemento_bytes=quer)
        s = roda(a, arq, 'continua', 'bt4_save_continua', saves)
        s.update(antes_bt3=bt3(saves), quer=quer)
        julga(f'{arq}: continua com o complemento semeado', julga_continua(s, quer))
        sessoes[arq, 'continua'] = s
        # 3. continua sem o complemento
        saves = prepara(a, arq, 'ausente', de=cartoes[arq], sem_complemento=True)
        s = roda(a, arq, 'ausente', 'bt4_save_continua', saves)
        s.update(antes_bt3=bt3(saves))
        julga(f'{arq}: continua sem o complemento (nasce de zeros)', julga_continua(s, CAB + bytes(TAMANHO - 8)))
        sessoes[arq, 'ausente'] = s
        # 5. negativos, sobre o complemento semeado
        estragos = {
            'truncado (um byte a menos)': quer[:-1],
            'truncado (metade)': quer[:TAMANHO // 2],
            'cabeçalho trocado (BT4CUST2)': b'BT4CUST2' + quer[8:],
            'cabeçalho zerado': bytes(8) + quer[8:],
            'sem cabeçalho (só os slots)': quer[8:],
            'com um byte a mais': quer + b'\x00',
            'vazio': b'',
        }
        for i, (rot, dados) in enumerate(estragos.items()):
            saves = prepara(a, arq, f'neg{i}', de=cartoes[arq], complemento_bytes=dados)
            s = roda(a, arq, f'neg{i}', 'bt4_save_continua', saves)
            s.update(antes_bt3=bt3(saves), antes_bt4=bt4(saves))
            julga(f'{arq}: recusa com o complemento {rot}', julga_negativo(s))
            sessoes[arq, f'neg{i}'] = s

    # 2'. os dois lado a lado
    for nome, titulo in (('continua', 'o complemento regravado (semeado)'), ('cria', 'o complemento criado (zeros)')):
        x = complemento(sessoes['x86', nome])
        p = complemento(sessoes['ppc', nome])
        div = ['sem o arquivo'] if x is None or p is None else compara_complemento(x, p)
        julga(f'x86 contra PPC campo a campo: {titulo}', div[:5])
        if x is not None and p is not None and nome == 'continua':
            print(f'      {len(x)} bytes por build; slots {SLOTS} x {len(struct.unpack(FMT, bytes(56)))} campos; '
                  f'bytes iguais entre as ordens: {sum(1 for u, v in zip(x, p) if u == v)} de {len(x)}', flush=True)
    for nome in ('cria', 'continua'):
        erros, saida = compara_cartao(a, sessoes['x86', nome]['saves'], sessoes['ppc', nome]['saves'], nome)
        print('      cartão do jogo (' + nome + '): ' + saida)
        julga(f'x86 contra PPC campo a campo: cartão do BT4 ({nome})', erros)

    # 4. isolamento: sessão do BT3 com o cartão do BT4 já cheio (do continua de cada build)
    bt3_ppc = prepara_bt3_ppc(a)
    for arq in ('x86', 'ppc'):
        saves = prepara(a, arq, 'bt3', de=sessoes[arq, 'continua']['saves'], com_bt3=False)
        antes4 = bt4(saves)
        s = roda(a, arq, 'bt3', 'bt3_save_isolado', saves, bt3=True, dados=bt3_ppc)
        s.update(antes_bt4=antes4)
        julga(f'{arq}: a sessão do BT3 não toca o cartão e o complemento do BT4', julga_bt3(s))
        sessoes[arq, 'bt3'] = s

    # 6. mutantes
    print('== mutantes: cada julgamento tem de falhar')
    mutantes(sessoes, resultado, falhas)

    (a.saida / 'resumo.json').write_text(json.dumps(dict(carimbo=carimbo.strip(), resultado=resultado), indent=2,
                                                       ensure_ascii=False) + '\n')
    if falhas:
        raise SystemExit(f'{len(falhas)} falha(s): ' + '; '.join(falhas)
                         + ('  [NÃO VALE COMO CRITÉRIO: --desenvolvimento]' if a.desenvolvimento else ''))
    print('tudo certo' + ('  [NÃO VALE COMO CRITÉRIO: --desenvolvimento]' if a.desenvolvimento else ''))


def compara_cartao(a, saves_x86, saves_ppc, nome):
    """O save do jogo (save_entre.py campos: cada campo na largura dele). O ícone é a exceção do código: a x86 grava os
    0x9C9A bytes do ícone do BT3, a PPC só a seção do ícone B14 (McFlow_SetupRequest); aqui a PPC tem de ser o começo
    da x86, e o resto é comparado depois de cortar a x86 no tamanho da PPC."""
    tmp = a.saida / f'cartao-{nome}'
    for rot, saves in (('x86', saves_x86), ('ppc', saves_ppc)):
        shutil.copytree(saves / 'bt4', tmp / rot)
    ix, ip = (tmp / r / 'card1' / DADOS / 'dbzsm.ico' for r in ('x86', 'ppc'))
    erros = []
    bx, bp = ix.read_bytes(), ip.read_bytes()
    if len(bp) > len(bx) or bx[:len(bp)] != bp:
        erros.append(f'o ícone da PPC ({len(bp)} bytes) não é o começo do da x86 ({len(bx)} bytes)')
    ix.write_bytes(bx[:len(bp)])
    r = subprocess.run(['python3', 'port/x360/tools/save_entre.py', 'campos', str(tmp / 'x86'), str(tmp / 'ppc')],
                       cwd=RAIZ, capture_output=True, text=True)
    if r.returncode != 0:
        erros.append(r.stdout[-300:])
    saida = f'ícone PPC {len(bp)} bytes, x86 {len(bx)} (cortado); ' + ' | '.join(r.stdout.strip().splitlines())
    return erros, saida


def prepara_bt3_ppc(a):
    """Os arquivos do BT3 que a PPC lê na sessão, convertidos (como o save_entre.sh): a lista sai de uma rodada da x86
    sob o gdb (linhas LEU de Port_FileReadAt). Devolve a pasta de dados da PPC."""
    pasta = a.saida / 'bt3-ppc-dados'
    pasta.mkdir()
    saves = a.saida / 'bt3-ppc-leu'
    saves.mkdir()
    env = {k: v for k, v in os.environ.items() if not k.startswith('BT3_')}
    env.update(BT3_GS='none', BT3_SETTINGS='', BT3_SOUND_TICKS='1', BT3_NOMOVIE='1', BT3_MENU_ITEM4='0',
               BT3_DESBLOQUEIO='1', BT3_ROTEIRO=str(ROTEIROS / 'bt3_save_isolado.txt'), BT3_SAVES=str(saves))
    r = subprocess.run(['gdb', '-batch', '-nx', '-ex', 'set pagination off', '-ex',
                        'dprintf Port_FileReadAt,"LEU %s\\n", rel', '-ex', 'run', '--args',
                        str(RAIZ / 'port/build/x86/bt3_x86')], cwd=RAIZ, env=env, capture_output=True, text=True,
                       stdin=subprocess.DEVNULL, timeout=900)
    lidos = sorted({l.split(' ', 1)[1] for l in r.stdout.splitlines() if l.startswith('LEU ')
                    and not l.split(' ', 1)[1].startswith('disc/')})
    (a.saida / 'bt3-lidos.txt').write_text('\n'.join(lidos) + '\n')
    shutil.rmtree(saves)
    (RAIZ / 'bt3_crash.txt').unlink(missing_ok=True)
    conv = a.saida / 'conv_tool'
    subprocess.run(['gcc', '-std=c89', '-O2', '-w', '-o', str(conv)]
                   + [str(p) for p in sorted((RAIZ / 'port/x360/conv').glob('*.c')) if p.name != 'conv_jogo.c'],
                   cwd=RAIZ, check=True)
    (pasta / 'mods').mkdir()
    for d in (RAIZ / 'gamedata').iterdir():
        (pasta / d.name).symlink_to(d.resolve())
    with (a.saida / 'conv.txt').open('w') as f:
        subprocess.run([str(conv), '--saida', str(pasta / 'mods'), 'gamedata'] + lidos, cwd=RAIZ, stdout=f,
                       stderr=subprocess.STDOUT, check=True)
    (pasta / 'mods/convertidos.txt').touch()
    print(f'BT3 na PPC: {len(lidos)} arquivos lidos pela x86, convertidos em {pasta}', flush=True)
    return pasta


def mutantes(sessoes, resultado, falhas):
    """Cada mutante estraga uma cópia da sessão (ou do arquivo) e o julgamento tem de apontar erro."""
    def copia(chave):
        s = dict(sessoes[chave])
        tmp = Path(s['saves']).parent / (Path(s['saves']).name + '-mutante')
        if tmp.exists():
            shutil.rmtree(tmp)
        shutil.copytree(s['saves'], tmp)
        s['saves'] = tmp
        return s

    casos = []
    for arq in ('x86', 'ppc'):
        quer = semente(arq)
        s = copia((arq, 'cria')); (s['saves'] / 'native-bt4-custom.bin').unlink()
        casos.append((f'{arq} cria sem o complemento (o que a PPC fazia antes da correção)', julga_cria(s)))
        s = copia((arq, 'cria')); c = bytearray((s['saves'] / 'native-bt4-custom.bin').read_bytes()); c[100] = 1
        (s['saves'] / 'native-bt4-custom.bin').write_bytes(bytes(c))
        casos.append((f'{arq} cria com um byte não nulo no complemento', julga_cria(s)))
        s = copia((arq, 'cria')); (s['saves'] / 'card1' / DADOS / 'icon.sys').write_bytes(b'x')
        casos.append((f'{arq} cria com o cartão do BT3 alterado', julga_cria(s)))
        s = copia((arq, 'cria')); (s['saves'] / 'native-bt4-custom.bin_tmp').write_bytes(b'x')
        casos.append((f'{arq} cria com um _tmp esquecido', julga_cria(s)))
        s = copia((arq, 'continua')); (s['saves'] / 'native-bt4-custom.bin').write_bytes(CAB + bytes(TAMANHO - 8))
        casos.append((f'{arq} continua com o complemento zerado em vez do semeado', julga_continua(s, quer)))
        s = copia((arq, 'continua')); s['texto'] = s['texto'].replace('roteiro: roteiro.txt', 'x').replace(' fim ', ' fm ')
        casos.append((f'{arq} continua sem o fim do roteiro', julga_continua(s, quer)))
        s = copia((arq, 'continua')); s['texto'] = re.sub(r'(?m)^mcflow 20 .*$', '', s['texto'])
        casos.append((f'{arq} continua sem o McFlow 20 (save não carregado)', julga_continua(s, quer)))
        s = copia((arq, 'neg0')); s['rc'] = 0
        casos.append((f'{arq} recusa com saída 0', julga_negativo(s)))
        s = copia((arq, 'neg0')); (s['saves'] / 'native-bt4-custom.bin').write_bytes(CAB + bytes(TAMANHO - 8))
        casos.append((f'{arq} recusa que trocou o complemento ruim por zeros', julga_negativo(s)))
        s = copia((arq, 'neg2')); s['texto'] = s['texto'].replace('Invalid BT4 equipment save', 'tudo bem')
        casos.append((f'{arq} recusa sem a mensagem', julga_negativo(s)))
        s = copia((arq, 'bt3')); (s['saves'] / 'native-bt4-custom.bin').write_bytes(b'x')
        casos.append((f'{arq} sessão do BT3 que mudou o complemento do BT4', julga_bt3(s)))
        s = copia((arq, 'bt3')); shutil.rmtree(s['saves'] / 'card1')
        casos.append((f'{arq} sessão do BT3 sem gravar o cartão do BT3', julga_bt3(s)))
    # a comparação entre as ordens
    x = (sessoes['x86', 'continua']['saves'] / 'native-bt4-custom.bin').read_bytes()
    p = (sessoes['ppc', 'continua']['saves'] / 'native-bt4-custom.bin').read_bytes()
    casos.append(('PPC gravando o complemento little-endian (sem trocar a ordem)', compara_complemento(x, semente('x86'))))
    q = bytearray(p); q[8 + 56 * 3 + 48:8 + 56 * 3 + 52] = q[8 + 56 * 3 + 48:8 + 56 * 3 + 52][::-1]
    casos.append(('PPC com o s32 de um slot na ordem errada', compara_complemento(x, bytes(q))))
    q = bytearray(p); q[8 + 56 * 7 + 6:8 + 56 * 7 + 8] = q[8 + 56 * 7 + 6:8 + 56 * 7 + 8][::-1]
    casos.append(('PPC com um u16 de um slot na ordem errada', compara_complemento(x, bytes(q))))
    casos.append(('PPC com o complemento truncado', compara_complemento(x, p[:-1])))
    for nome, erros in casos:
        ok = bool(erros)
        print(('ok    ' if ok else 'FALHA ') + 'mutante falhou como devia: ' + nome + (f' [{erros[0][:90]}]' if ok else ''),
              flush=True)
        resultado['mutante: ' + nome] = erros
        if not ok:
            falhas.append('mutante passou: ' + nome)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('imagem', type=Path)
    p.add_argument('referencia', type=Path)
    p.add_argument('saida', type=Path)
    p.add_argument('--teto', type=int, default=2400)
    p.add_argument('--desenvolvimento', action='store_true')
    principal(p.parse_args())
