#!/usr/bin/env python3
"""Banco B14 pela imagem real, dividido em grupos e lotes pequenos.

Os dados extraídos servem somente às marcas, nunca ao jogo. A x86 consome
BT3_ISO_REFERENCIA V2 sobre a mesma imagem BE da PPC. Retratos aprovados são
apagados após a comparação, conservando hashes, logs e o último lote.
"""
import argparse
import contextlib
import ctypes
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

import banco
import bt4_censo_formatos as censo
import headless

RAIZ = Path(__file__).resolve().parents[3]
ARENAS = tuple(range(35)) + tuple(range(39, 43)) + tuple(range(44, 49)) + tuple(range(50, 54)) + tuple(range(56, 62)) + tuple(range(65, 69)) + (70,) + tuple(range(72, 81))


class Captura(censo.Conversor):
    def converter(self, bruto, formato, rel):
        saida, marcas = super().converter(bruto, formato, rel)
        self.ultima = rel, saida, marcas
        return saida, marcas


def manifesto(dados):
    trajes = censo.identificar(dados)
    # PortGame_IsCharacter exclui os quatro marcadores da grade.
    trajes = [n if not 161 <= c <= 164 else 0 for c, n in enumerate(trajes)]
    linhas = []
    for c, n in enumerate(trajes):
        for t in range(n):
            for v in (0, 1):
                linhas.append(f'personagem {c} {t} {v} 0 0')
        if n:
            # As duas línguas e os dois lados, além de todo traje/variante.
            linhas.append(f'personagem {c} 0 0 1 1')
    assert len(ARENAS) == 68 and len(set(ARENAS)) == 68
    for c in ARENAS:
        linhas.extend((f'estagio {c}', f'estagio_dividido {c}'))
    return linhas, dict(posicoes=250, lutadores=sum(n > 0 for n in trajes),
                        reservas=[c for c, n in enumerate(trajes) if not n],
                        trajes=sum(trajes), arenas=list(ARENAS),
                        modelos_divididos='o carregador atual usa o modelo normal BT4 nas duas vistas')


def marcas_regioes(dumps, pasta, conv, dados, fim):
    """Grava as marcas de cada arquivo dos retratos e devolve as entradas que só a receita de teste converte."""
    teste = set()
    for dump in dumps:
        for nome, _, conteudo in banco.ler(dump):
            tipo, _, rel = nome.partition('=')
            if tipo == 'obj':
                continue
            destino = pasta/(rel.replace('/', '_')+'.marcas')
            if destino.exists():
                if destino.with_suffix('.teste').exists():
                    teste.add(rel)
                continue
            if tipo in ('anim', 'camada'):
                # bt4_pose usa o leitor B14 da animação descomprimida, incluindo vãos.
                buf = ctypes.create_string_buffer(conteudo)
                m = ctypes.create_string_buffer(len(conteudo))
                msg = ctypes.create_string_buffer(512)
                rc = conv.fn(b'bt4_pose', rel.encode(), buf, len(conteudo), m, msg, 512)
                if rc != 1 or b'\0' in m.raw[:len(conteudo)]:
                    raise ValueError('marcas da animação '+rel+': '+msg.value.decode(errors='replace'))
                marcas = m.raw[:len(conteudo)]
            else:
                v, i = map(int, re.fullmatch(r'pzs4us(\d)/(\d+)\.bin', rel).groups())
                conv.ultima = None
                formato, estado, motivo, convertido = censo.decidir_entrada(
                    lambda n: (dados/n).read_bytes(), v, i, fim, conv, teste=True)
                if estado not in ('convertido', 'teste') or conv.ultima is None:
                    raise ValueError(f'sem marcas provadas: {rel}, {estado}, {motivo}')
                if estado == 'teste':
                    # receita de teste, sem equivalência (uma das cinco recusas): julgada à parte, nunca escondida
                    teste.add(rel); destino.with_suffix('.teste').write_text(formato+'\n')
                ultimo_rel, ultimo_convertido, marcas = conv.ultima
                if ultimo_rel != rel or ultimo_convertido != convertido or len(marcas) != len(conteudo):
                    raise ValueError('marcas não correspondem à entrada inteira: '+rel)
            destino.write_bytes(marcas)
    return teste


def classificar_teste(texto, teste):
    """As entradas de teste de um caso recusado, se TODA diferença listada estiver numa delas; senão None.
    Só diferença de número pela marca ("+0x... : fora") conta: objeto, região só de zeros, região desconhecida, marcação
    de outro tamanho ou regiões diferentes reprovam o caso como antes."""
    linhas = [l.strip() for l in texto.splitlines() if l.startswith('  ')]
    if not linhas or 'regiões diferentes' in texto:
        return None
    achadas = set()
    for l in linhas:
        nome = l.split()[0]
        tipo, _, rel = nome.partition('=')
        if tipo == 'obj' or not rel or not re.fullmatch(r'\S+ \+0x[0-9A-F]+ \(\d bytes, marca 0x[0-9a-f]+\): fora', l) \
                or rel not in teste:
            return None
        achadas.add(rel)
    return sorted(achadas)


def autoteste_classificar():
    """A regra vista falhando: só diferença em entrada de teste passa como teste."""
    t = {'pzs4us1/01533.bin'}
    ok = 'banco: 2 regiões, fora 2\n  estagio=pzs4us1/01533.bin +0x2796A0 (2 bytes, marca 0x2): fora\nDIFERENÇA: 2\n'
    assert classificar_teste(ok, t) == ['pzs4us1/01533.bin']
    for ruim in (ok.replace('01533', '01580'),
                 ok + '  obj +0xB40 (4 bytes, ptr): fora\n',
                 ok + '  anim=pzs4us2/01750.bin@0x6F0#bpe: só zeros nas duas builds\n',
                 'DIFERENÇA: regiões diferentes (1 na x86, 2 na PPC)\n'):
        assert classificar_teste(ruim, t) is None, ruim
    return 5


def julgar(x, p, saida, marcas, tipos):
    a = argparse.Namespace(x86_dump=str(x), ppc_dump=str(p), marcas=str(marcas),
                           x86=str(RAIZ/'port/build/banco/x86/banco_x86'),
                           ppc=str(RAIZ/'port/build/banco/ppc/banco_ppc'), tipos=str(tipos), max=12)
    with saida.open('w') as f, contextlib.redirect_stdout(f):
        return banco.compara(a)


def julgar_tudo(x, p, saida, marcas, tipos):
    a = argparse.Namespace(x86_dump=str(x), ppc_dump=str(p), marcas=str(marcas),
                           x86=str(RAIZ/'port/build/banco/x86/banco_x86'),
                           ppc=str(RAIZ/'port/build/banco/ppc/banco_ppc'), tipos=str(tipos), max=10**9)
    with saida.open('w') as f, contextlib.redirect_stdout(f):
        return banco.compara(a)


def negativos(x, p, pasta, marcas, tipos):
    """Vê o julgador real falhar em cópias; exige restauração do positivo."""
    original = p.read_bytes()
    assert julgar(x, p, pasta/'positivo.txt', marcas, tipos) == 0
    testes = []
    def recusar(nome, esperado, restaurar=lambda: None):
        try:
            rc = julgar(x, p, pasta/(nome+'.txt'), marcas, tipos)
        except (ValueError, IndexError):
            rc = 2
        if rc != esperado:
            raise ValueError(f'negativo {nome}: saída {rc}, esperada {esperado}')
        testes.append(nome)
        p.write_bytes(original)
        restaurar()
        assert julgar(x, p, pasta/('restaura-'+nome+'.txt'), marcas, tipos) == 0
    # Um byte de conteúdo, sem depender de endereço nem de queda do jogo.
    d = bytearray(original); e = d.index(b'\n'); d[e+1] ^= 0x5a
    p.write_bytes(d); recusar('byte', 1)
    p.write_bytes(original[:-1]); recusar('truncado', 2)
    p.write_bytes(b''); recusar('vazio', 2)
    p.write_bytes(original+original); recusar('regioes-repetidas', 1)
    rel = next(n.partition('=')[2] for n, _, _ in banco.ler(x) if not n.startswith('obj='))
    marca = marcas/(rel.replace('/', '_')+'.marcas'); antes = marca.read_bytes()
    try:
        marca.unlink(); recusar('marca-ausente', 2, lambda: marca.write_bytes(antes))
    finally:
        marca.write_bytes(antes)
    try:
        marca.write_bytes(antes[:-1]); recusar('marca-curta', 1, lambda: marca.write_bytes(antes))
    finally:
        marca.write_bytes(antes)
    # Um ponteiro para buffer do host deslocado em 4 bytes: a regra da mesma região e do mesmo deslocamento recusa.
    regs = banco.ler(p); hp = banco.Hospedeiros(regs); d = bytearray(original); pos = None; o = 0
    for n, a, c in regs:
        o = original.index(b'\n', o)+1
        if pos is None and n.startswith(banco.HOST):
            for w in range(0, len(c)-3, 4):
                if hp.onde(int.from_bytes(c[w:w+4], 'big')):
                    pos = o+w; break
        o += len(c)
    if pos is None:
        raise ValueError('negativo ponteiro-host: nenhum ponteiro para buffer do host no retrato')
    d[pos:pos+4] = (int.from_bytes(d[pos:pos+4], 'big')+4).to_bytes(4, 'big')
    p.write_bytes(d); recusar('ponteiro-host', 1)
    assert julgar(x, p, pasta/'restaurado-final.txt', marcas, tipos) == 0
    return testes


def conferir_grupos(dados, pasta, grupos):
    linhas, _ = manifesto(dados)
    totais = []
    for g in range(grupos):
        raiz = pasta/f'grupo{g}'
        resumo = json.loads((raiz/'resumo.json').read_text())
        casos = json.loads((raiz/'casos.json').read_text())
        esperadas = linhas[g::grupos]
        if resumo['desenvolvimento'] or resumo['carimbo'] != headless.carimbo().strip():
            raise ValueError('grupo de outra origem ou desenvolvimento: '+str(g))
        if resumo['grupo'] != g or resumo['grupos'] != grupos or resumo['casos'] != len(esperadas):
            raise ValueError('denominador divergente: '+str(g))
        if resumo.get('recusados'):
            raise ValueError(f'grupo {g} com casos recusados: {len(resumo["recusados"])}')
        if len(resumo['negativos']) != 7 or len(set(resumo['negativos'])) != 7:
            raise ValueError('negativos incompletos: '+str(g))
        if [c['pedido'] for c in casos] != esperadas or [c['caso'] for c in casos] != list(range(len(esperadas))):
            raise ValueError('casos faltantes, repetidos ou fora de ordem: '+str(g))
        if any(c['resultado'] not in (0, 'teste') or not all(re.fullmatch('[0-9a-f]{64}', c[n]) for n in ('x86', 'ppc'))
               for c in casos):
            raise ValueError('caso sem aprovação ou hash: '+str(g))
        for c in casos:
            if c['resultado'] == 'teste' and not c.get('teste'):
                raise ValueError('caso de teste sem entradas: '+str(g))
            if c['resultado'] == 0 and c.get('teste'):
                raise ValueError('caso aprovado com entradas de teste: '+str(g))
        totais.extend(casos)
    teste = sorted({r for c in totais for r in c.get('teste', [])})
    confirmar_teste(dados, teste)
    n_teste = sum(1 for c in totais if c['resultado'] == 'teste')
    print(f'Banco B14: tudo certo; {len(totais)} casos, {grupos} grupos, todos os pedidos conferidos; '
          f'{n_teste} casos só com receita de teste (sem equivalência): {", ".join(teste) or "nenhum"}')
    return len(totais)


def confirmar_teste(dados, rels):
    """Cada entrada declarada de teste: a receita normal recusa e a de teste converte (censo, independente do retrato)."""
    if not rels:
        return
    import tempfile
    with tempfile.TemporaryDirectory(prefix='bt4-banco-teste-', dir=Path.home()) as t:
        lib = Path(t)/'conv.so'; censo.construir(lib); cv = censo.Conversor(lib)
        ler = lambda n: (dados/n).read_bytes()
        fim = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
        for rel in rels:
            v, i = map(int, re.fullmatch(r'pzs4us(\d)/(\d+)\.bin', rel).groups())
            normal = censo.decidir_entrada(ler, v, i, fim, cv, liberadas=frozenset())[1]  # a base, sem a lista da 1.2.0
            teste = censo.decidir_entrada(ler, v, i, fim, cv, teste=True)[1]
            if normal != 'recusado' or teste != 'teste':
                raise ValueError(f'entrada declarada de teste sem ser: {rel} (normal {normal}, teste {teste})')


def negativos_grupos(dados, pasta, grupos):
    # Só altera JSON de uma cópia pequena, nunca os retratos nem a coleta oficial.
    import tempfile
    with tempfile.TemporaryDirectory(prefix='bt4-banco-julgador-', dir=Path.home()) as tmp:
        raiz = Path(tmp)
        for g in range(grupos):
            p = raiz/f'grupo{g}'; p.mkdir()
            for nome in ('resumo.json', 'casos.json'):
                (p/nome).write_bytes((pasta/f'grupo{g}'/nome).read_bytes())
        conferir_grupos(dados, raiz, grupos)
        p = raiz/'grupo0/casos.json'; original = p.read_bytes()
        casos = json.loads(original)
        for nome, ruim in [('falta', casos[1:]), ('repete', casos+casos[:1]),
                           ('falha', [dict(casos[0], resultado=1)]+casos[1:]),
                           ('teste-falso', [dict(casos[0], resultado='teste', teste=['pzs4us2/03805.bin'])]+casos[1:])]:
            p.write_text(json.dumps(ruim))
            try: conferir_grupos(dados, raiz, grupos)
            except ValueError: print('RECUSOU consolidação: '+nome)
            else: raise ValueError('consolidação adulterada aceita: '+nome)
            p.write_bytes(original)
            conferir_grupos(dados, raiz, grupos)


def executar(a):
    a.saida.mkdir(parents=True, exist_ok=False)
    carimbo = headless.carimbo()
    if not a.desenvolvimento:
        if subprocess.check_output(['git', 'status', '--porcelain'], cwd=RAIZ).strip():
            raise ValueError('o banco oficial exige árvore limpa')
        for alvo in ('x86', 'ppc'):
            if (RAIZ/f'port/build/banco/{alvo}/CARIMBO').read_text() != carimbo:
                raise ValueError('banco de outra origem: '+alvo)
    linhas, cobertura = manifesto(a.dados)
    selecionadas = linhas[a.grupo::a.grupos]
    if a.piloto:
        selecionadas = ['personagem 0 0 0 0 0', 'personagem 212 0 0 1 1', 'estagio 0', 'estagio_dividido 24']
    (a.saida/'lista.txt').write_text('\n'.join(selecionadas)+'\n')
    (a.saida/'cobertura.json').write_text(json.dumps(cobertura, indent=2)+'\n')
    tipos = a.saida/'tipos.json'
    banco.tipos(argparse.Namespace(prog=str(RAIZ/'port/build/banco/x86/banco_x86'), saida=str(tipos)))
    lib = a.saida/'conv.so'; censo.construir(lib); conv = Captura(lib)
    fim = censo.fim_dos_modelos(censo.trajes_da_tabela((a.dados/'pzs4us1/00003.bin').read_bytes()))
    marcas = a.saida/'marcas'; marcas.mkdir()
    resultados = []; vistos_falhando = []; recusados = []
    for inicio in range(0, len(selecionadas), a.lote):
        lote = selecionadas[inicio:inicio+a.lote]
        pasta = a.saida/f'lote-{inicio:04d}'; pasta.mkdir()
        lista = pasta/'lista.txt'; lista.write_text('\n'.join(lote)+'\n')
        for alvo in ('x86', 'ppc'):
            p = pasta/alvo; p.mkdir(); (p/'saves').mkdir()
            env = {k:v for k,v in os.environ.items() if not k.startswith('BT3_')}
            env.update(BT3_ISO=str(a.imagem.resolve()), BT3_IMAGEM_TESTE='1',
                       BT3_DATA=str(a.saida.resolve()/'raiz-inexistente'), BT3_GS='none',
                       BT3_SETTINGS='', BT3_SOUND_TICKS='1', BT3_NOMOVIE='1',
                       BT3_MENU_ITEM4='0', BT3_DESBLOQUEIO='1', BT3_DEMO='1',
                       BT3_SAVES=str((p/'saves').resolve()), BT3_BANCO=str(lista.resolve()),
                       BT3_BANCO_SAIDA=str(p.resolve()), BT3_BANCO_TETO='180', SEMMAPA='1')
            if alvo == 'x86': env['BT3_ISO_REFERENCIA'] = str(a.referencia.resolve())
            cmd = (['qemu-ppc'] if alvo == 'ppc' else [])+[str(RAIZ/f'port/build/banco/{alvo}/banco_{alvo}')]
            with (p/'output.txt').open('w') as f:
                rc = subprocess.run(cmd, cwd=RAIZ, env=env, stdout=f, stderr=subprocess.STDOUT, timeout=a.teto).returncode
            texto = (p/'output.txt').read_text(errors='replace')
            casos = [int(m) for m in re.findall(r'^banco: caso (\d+) ', texto, re.M)]
            if rc or casos != list(range(len(lote))) or not re.search(r'^banco: fim '+str(len(lote))+r' casos,', texto, re.M):
                raise ValueError(f'{alvo} sem todos os casos/fim: rc={rc}, {p}/output.txt')
            if sorted(q.name for q in p.glob('*.dump')) != [f'caso_{i:03d}.dump' for i in range(len(lote))]:
                raise ValueError('retratos faltantes ou excedentes: '+str(p))
        teste = marcas_regioes(sorted((pasta/'x86').glob('*.dump')), marcas, conv, a.dados, fim)
        for i, linha in enumerate(lote):
            x, p = [pasta/n/f'caso_{i:03d}.dump' for n in ('x86', 'ppc')]
            rc = julgar(x, p, pasta/f'compara-{i:03d}.txt', marcas, tipos)
            caso = dict(caso=inicio+i, pedido=linha, resultado=rc,
                        x86=hashlib.sha256(x.read_bytes()).hexdigest(), ppc=hashlib.sha256(p.read_bytes()).hexdigest())
            if rc == 1 and teste:
                # a lista inteira, não as 12 primeiras, para classificar
                completo = pasta/f'compara-{i:03d}-completo.txt'
                julgar_tudo(x, p, completo, marcas, tipos)
                achadas = classificar_teste(completo.read_text(), teste)
                if achadas:
                    caso.update(resultado='teste', teste=achadas)
            resultados.append(caso)
            (a.saida/'casos.json').write_text(json.dumps(resultados, indent=2)+'\n')
            if caso['resultado'] not in (0, 'teste'):
                # segue até o fim do grupo: uma recusa não esconde as seguintes (11/11: 110 casos ficaram sem rodar)
                recusados.append(f'{pasta}/compara-{i:03d}.txt')
                print(f'banco imagem: caso {inicio+i} recusado ({linha}): {pasta}/compara-{i:03d}.txt', flush=True)
                continue
            if not vistos_falhando:
                vistos_falhando = negativos(x, p, pasta, marcas, tipos)
        # Limite de disco: conserva os retratos só do último lote e dos lotes com recusa.
        if inicio+a.lote < len(selecionadas) and not any(r.startswith(str(pasta)+'/') for r in recusados):
            for n in ('x86', 'ppc'):
                for d in (pasta/n).glob('*.dump'): d.unlink()
        print(f'banco imagem: grupo {a.grupo}, {len(resultados)}/{len(selecionadas)} casos conformes', flush=True)
    (a.saida/'resumo.json').write_text(json.dumps(dict(carimbo=carimbo.strip(), grupo=a.grupo,
        grupos=a.grupos, casos=len(resultados), cobertura=cobertura, negativos=vistos_falhando,
        imagem=str(a.imagem.resolve()), referencia=str(a.referencia.resolve()), desenvolvimento=a.desenvolvimento,
        recusados=recusados), indent=2)+'\n')
    if recusados:
        raise SystemExit(f'banco.sh: {len(recusados)} casos recusados no grupo {a.grupo}: ' + ', '.join(recusados))
    if not vistos_falhando:
        raise SystemExit('banco.sh: nenhum caso conforme para ver os negativos falhando')
    print('banco.sh: tudo certo; mesma imagem no leitor x86/PPC, negativos e restaurações')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for n in ('dados', 'imagem', 'referencia', 'saida'): p.add_argument(n, type=Path)
    p.add_argument('--grupo', type=int, default=0); p.add_argument('--grupos', type=int, default=1)
    p.add_argument('--lote', type=int, default=12); p.add_argument('--teto', type=int, default=1800)
    p.add_argument('--conferir', action='store_true'); p.add_argument('--piloto', action='store_true'); p.add_argument('--desenvolvimento', action='store_true')
    a = p.parse_args()
    if not 0 <= a.grupo < a.grupos or a.lote < 1: p.error('grupo ou tamanho do lote inválido')
    autoteste_classificar()
    if a.conferir:
        conferir_grupos(a.dados, a.saida, a.grupos)
        negativos_grupos(a.dados, a.saida, a.grupos)
    else:
        executar(a)
