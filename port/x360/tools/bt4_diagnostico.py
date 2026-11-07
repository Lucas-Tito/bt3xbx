#!/usr/bin/env python3
"""Coleta dirigida no GDB, sem alterar executáveis ou conferir o jogo.

O GDB carrega este arquivo por source, com BT4_DIAG_TIPO=rnd|carga,
BT4_DIAG_INICIO, BT4_DIAG_FIM e BT4_DIAG_ESPELHA=0|1 no ambiente.
BT4_DIAG_POEIRA=1 registra também as vagas livres da lista de poeira.
A intervenção opcional copia somente gamePressed das portas 0 e 1 de
gNativePad para gPad antes de Load_ReadInput. Serve para testar a hipótese
da referência antiga na carga; nunca constitui uma build corrigida.

Fora do GDB: bt4_diagnostico.py confere TIPO ESPELHA LOG RC
Confere apenas a integridade da coleta e o corte explícito do diagnóstico.
"""
import json
import os
from pathlib import Path
import sys


PREFIXO = 'DIAG_BT4 '


def confere(tipo, espelha, texto, rc):
    if tipo not in ('rnd', 'carga') or espelha not in (0, 1) or (tipo == 'rnd' and espelha):
        raise ValueError('configuração inválida')
    if rc != 0:
        raise ValueError('processo saiu com erro: '+str(rc))
    if any(t in texto for t in ('Traceback', 'Python Exception', 'Error in sourced command',
                               'Program received signal', 'DIAG_ERRO', 'roteiro: FALHA')):
        raise ValueError('erro na coleta')
    eventos = [json.loads(l[len(PREFIXO):]) for l in texto.splitlines() if l.startswith(PREFIXO)]
    if len(eventos) < 4 or eventos[0].get('evento') != 'inicio' or eventos[-1].get('evento') != 'fim':
        raise ValueError('coleta sem início, amostras e corte final')
    ini, fim = eventos[0], eventos[-1]
    if (ini['tipo'] != tipo or ini['espelha'] != espelha or not 0 <= ini['de'] < ini['ate'] or
            not ini['de'] <= ini['vblank'] < ini['ate']):
        raise ValueError('coleta de outro caso')
    if [e['evento'] for e in eventos].count('inicio') != 1 or [e['evento'] for e in eventos].count('fim') != 1:
        raise ValueError('início ou fim repetido')
    if fim['vblank'] < ini['ate'] or fim['vblank'] > ini['ate']+2:
        raise ValueError('corte fora da janela')
    if fim['tipo'] != tipo or fim['espelha'] != espelha:
        raise ValueError('corte de outro caso')
    anteriores = ini['de']
    contagens = {'rnd': 0, 'leitura': 0, 'desenho': 0}
    for e in eventos[1:-1]:
        evento = e['evento']
        if evento not in contagens or not anteriores <= e['vblank'] <= fim['vblank']:
            raise ValueError('amostra fora de ordem ou desconhecida')
        anteriores = e['vblank']
        contagens[evento] += 1
        if evento == 'rnd':
            if tipo != 'rnd' or e['depois'] != (e['antes']*6364136223846793005+1) & ((1 << 64)-1):
                raise ValueError('amostra inválida do gerador')
            if not e['pilha'].startswith('#0') or 'Port_Rand' not in e['pilha'] or '#1' not in e['pilha']:
                raise ValueError('pilha do gerador ausente')
            if ini.get('poeira', 0) and (type(e.get('poeira_vagas')) is not int or
                                        not 0 <= e['poeira_vagas'] <= 128):
                raise ValueError('vagas da poeira ausentes ou inválidas')
        elif tipo != 'carga':
            raise ValueError('evento de outro caso')
        elif evento == 'desenho':
            estado = e.get('estado', {})
            if set(estado) != {'type', 'frame', 'timer', 'presses', 'count', 'flags'} or any(
                    type(v) is not int for v in estado.values()):
                raise ValueError('estado da carga ausente ou inválido')
        elif evento == 'leitura':
            if len(e['antigo']) != 2 or len(e['nativo']) != 2 or len(e['lido']) != 2:
                raise ValueError('portas incompletas')
            if e['lido'] != (e['nativo'] if espelha else e['antigo']):
                raise ValueError('intervenção não corresponde ao caso')
    if fim['contagens'] != contagens:
        raise ValueError('contagem final não corresponde às amostras')
    if tipo == 'rnd' and contagens['rnd'] == 0:
        raise ValueError('nenhum sorteio coletado')
    if tipo == 'carga' and (not contagens['leitura'] or not contagens['desenho']):
        raise ValueError('nenhuma leitura ou desenho da carga')
    return contagens


def coleta(gdb):
    tipo = os.environ['BT4_DIAG_TIPO']
    espelha = int(os.environ.get('BT4_DIAG_ESPELHA', '0'))
    poeira = int(os.environ.get('BT4_DIAG_POEIRA', '0'))
    inicio, fim = (int(os.environ[k]) for k in ('BT4_DIAG_INICIO', 'BT4_DIAG_FIM'))
    if (tipo not in ('rnd', 'carga') or espelha not in (0, 1) or not 0 <= inicio < fim or
            (tipo == 'rnd' and espelha) or poeira not in (0, 1) or (tipo != 'rnd' and poeira)):
        raise ValueError('configuração inválida')
    contagens = {'rnd': 0, 'leitura': 0, 'desenho': 0}
    terminou = False

    def numero(expr):
        return int(gdb.parse_and_eval(expr))

    def registra(evento, **campos):
        print(PREFIXO+json.dumps(dict(evento=evento, vblank=numero('gPortVBlanks'), **campos), sort_keys=True))

    class Sorteio(gdb.Breakpoint):
        def stop(self):
            antes = numero('gPortRandNext')
            campos = {}
            if poeira:
                lista = gdb.parse_and_eval('*(struct BtlTaskList **)&gEftGndDustList')
                if not int(lista):
                    raise ValueError('lista da poeira ausente')
                livre = lista['free']
                vistos = set()
                while int(livre):
                    if int(livre) in vistos or len(vistos) >= 128:
                        raise ValueError('lista livre da poeira cíclica ou fora do limite')
                    vistos.add(int(livre))
                    livre = livre['nextFree']
                campos['poeira_vagas'] = len(vistos)
            registra('rnd', antes=antes, depois=(antes*6364136223846793005+1) & ((1 << 64)-1),
                     pilha=gdb.execute('bt 10', to_string=True), **campos)
            contagens['rnd'] += 1
            return False

    class Leitura(gdb.Breakpoint):
        def stop(self):
            antigo = [numero(f'((struct LoadPad *)&gPad)[{i}].gamePressed') for i in range(2)]
            nativo = [numero(f'gNativePad[{i}].gamePressed') for i in range(2)]
            if espelha:
                for i, valor in enumerate(nativo):
                    gdb.execute(f'set var ((struct LoadPad *)&gPad)[{i}].gamePressed = {valor}')
            registra('leitura', antigo=antigo, nativo=nativo,
                     lido=[numero(f'((struct LoadPad *)&gPad)[{i}].gamePressed') for i in range(2)])
            contagens['leitura'] += 1
            return False

    class Desenho(gdb.Breakpoint):
        def stop(self):
            registra('desenho', estado={k: numero('((union LoadScreen *)&gLoadScreen)->'+k) for k in
                                      ('type', 'frame', 'timer', 'presses', 'count', 'flags')})
            contagens['desenho'] += 1
            return False

    amostras = [Sorteio('Port_Rand')] if tipo == 'rnd' else [Leitura('Load_ReadInput'), Desenho('Load_DrawScreen')]
    for ponto in amostras:
        ponto.enabled = False

    class Janela(gdb.Breakpoint):
        aberta = False

        def stop(self):
            nonlocal terminou
            if numero('gPortVBlanks') < inicio:
                return False
            if not self.aberta:
                campos = {}
                if tipo == 'carga':
                    campos = {'pad_antigo': numero('&gPad'), 'pad_nativo': numero('&gNativePad[0]')}
                    if campos['pad_antigo'] == campos['pad_nativo']:
                        raise ValueError('os dois símbolos já apontam ao mesmo controle')
                registra('inicio', tipo=tipo, espelha=espelha, poeira=poeira, de=inicio, ate=fim, **campos)
                self.aberta = True
                for ponto in amostras:
                    ponto.enabled = True
            if numero('gPortVBlanks') >= fim:
                registra('fim', tipo=tipo, espelha=espelha, contagens=contagens)
                terminou = True
                return True
            return False

    janela = Janela('Port_Trace')
    gdb.execute('set pagination off')
    gdb.execute('set confirm off')
    gdb.execute('run')
    if not terminou:
        raise ValueError('programa terminou antes do corte do diagnóstico')
    gdb.execute('quit 0')


if __name__ == '__main__' and 'gdb' not in sys.modules:
    try:
        if len(sys.argv) != 6 or sys.argv[1] != 'confere':
            raise ValueError('Uso: bt4_diagnostico.py confere TIPO ESPELHA LOG RC')
        resultado = confere(sys.argv[2], int(sys.argv[3]), Path(sys.argv[4]).read_text(errors='replace'), int(sys.argv[5]))
        print('COLETA COMPLETA:', resultado, '; corte do diagnóstico, sem aceite do jogo')
    except (ValueError, KeyError, OSError, TypeError) as erro:
        sys.exit('FALHA: '+str(erro))
elif 'gdb' in sys.modules:
    import gdb
    try:
        coleta(gdb)
    except Exception as erro:
        print('DIAG_ERRO:', erro)
        gdb.execute('quit 1')
