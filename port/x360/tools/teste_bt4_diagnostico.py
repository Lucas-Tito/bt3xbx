#!/usr/bin/env python3
"""Exercita o coletor no GDB nativo e recusa cópias adulteradas dos logs."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

FERRAMENTA = Path(__file__).with_name('bt4_diagnostico.py').resolve()
RAIZ = FERRAMENTA.parents[3]
MINIMO = r'''
#include <stdio.h>
#include <stdlib.h>
#define gLoadScreen tela
#define gPad pads
#define gEftGndDustList listaPoeira
#include "sys/loading.h"
#include "battle/eft_ae.h"
unsigned gPortVBlanks;
unsigned long long gPortRandNext=1;
struct LoadPad {unsigned char antes[0x18c]; unsigned gamePressed; unsigned char depois[0x30];};
extern struct LoadPad gPad[2];
struct LoadPad gNativePad[2];
BtlTask tarefas[2];
BtlTaskList poeira;
void *gEftGndDustList = &poeira;
int Port_Rand(void) {gPortRandNext=gPortRandNext*6364136223846793005ull+1;return gPortRandNext>>32;}
void Load_ReadInput(void) {gLoadScreen.count+=gPad[0].gamePressed;}
void Load_DrawScreen(void) {gLoadScreen.timer++;}
void Port_Trace(unsigned vblanks) {printf("teste %u\n",vblanks);}
int main(void) {
    poeira.free=&tarefas[0];
    tarefas[0].nextFree=&tarefas[1];
    if(getenv("BT4_TEST_CICLO")) tarefas[1].nextFree=&tarefas[0];
    for(gPortVBlanks=0;gPortVBlanks<12;gPortVBlanks++) {
        gNativePad[0].gamePressed=gPortVBlanks&1;
        Load_ReadInput();Load_DrawScreen();Port_Rand();Port_Trace(gPortVBlanks);
    }
    return 0;
}
'''
GLOBAIS = r'''
#include "sys/loading.h"
LoadScreen gLoadScreen;
unsigned char gPad[2*0x1c0];
'''


def main():
    with tempfile.TemporaryDirectory(prefix='bt4-diag-teste-', dir=Path.home()) as temp:
        pasta = Path(temp)
        fonte = pasta/'minimo.c'
        fonte.write_text(MINIMO)
        # O esqueleto do jogo define estes símbolos sem DWARF. O leitor tem
        # os tipos reais, mas o GDB não os associa aos símbolos da definição.
        globais = pasta/'globais.c'
        globais.write_text(GLOBAIS)
        includes = ['-I', str(RAIZ/'include')]
        subprocess.run(['gcc', *includes, '-O0', '-c', str(globais), '-o', str(pasta/'globais.o')], check=True)
        leitor = pasta/'minimo.o'
        subprocess.run(['gcc', *includes, '-O0', '-g', '-c', str(fonte), '-o', str(leitor)], check=True)
        # Conserva os tipos e seus usos no DWARF, sem lhes dar o nome dos
        # símbolos exportados, como acontece com o esqueleto ligado do jogo.
        subprocess.run(['objcopy', '--redefine-sym', 'tela=gLoadScreen',
                        '--redefine-sym', 'pads=gPad', '--redefine-sym',
                        'listaPoeira=gEftGndDustList', str(leitor)], check=True)
        subprocess.run(['gcc', str(leitor), str(pasta/'globais.o'), '-o', str(pasta/'minimo')], check=True)
        tipos = subprocess.run(['gdb', '-batch', '-nx', '-ex', 'p gLoadScreen',
                                '-ex', 'p gPad', '-ex', 'p gEftGndDustList', str(pasta/'minimo')], text=True,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if tipos.stdout.count('unknown type') != 3:
            raise AssertionError('o ensaio precisa dos três globais sem tipo: '+tipos.stdout)
        print('Esqueleto nativo: gLoadScreen, gPad e gEftGndDustList sem tipo, conforme')

        def coleta(tipo, espelha, fim=8, vagas=0, ciclo=False):
            ambiente = dict(os.environ, DEBUGINFOD_URLS='', BT4_DIAG_TIPO=tipo,
                            BT4_DIAG_INICIO='3', BT4_DIAG_FIM=str(fim), BT4_DIAG_ESPELHA=str(espelha),
                            BT4_DIAG_POEIRA=str(vagas))
            ambiente.pop('BT4_TEST_CICLO', None)
            if ciclo:
                ambiente['BT4_TEST_CICLO'] = '1'
            return subprocess.run(['gdb', '--return-child-result', '-batch', '-nx', '-ex',
                                   'source '+str(FERRAMENTA), '--args', str(pasta/'minimo')],
                                  env=ambiente, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

        def confere(texto, tipo, espelha, rc, aceita, nome):
            log = pasta/'copia.log'
            log.write_text(texto)
            r = subprocess.run([sys.executable, str(FERRAMENTA), 'confere', tipo, str(espelha), str(log), str(rc)],
                               text=True, capture_output=True)
            if (r.returncode == 0) != aceita:
                raise AssertionError((nome, r.returncode, r.stdout, r.stderr))
            print(nome+(': conforme' if aceita else ': recusado'))

        originais = {}
        for tipo, espelha in (('rnd', 0), ('carga', 0), ('carga', 1)):
            r = coleta(tipo, espelha)
            confere(r.stdout, tipo, espelha, r.returncode, True, f'GDB real {tipo}/{espelha}')
            originais[tipo, espelha] = r.stdout
        rnd = originais['rnd', 0]
        carga = originais['carga', 1]
        r = coleta('rnd', 0, vagas=1)
        confere(r.stdout, 'rnd', 0, r.returncode, True, 'GDB real lista da poeira')
        rnd_poeira = r.stdout
        sorteios = [json.loads(l[9:]) for l in rnd_poeira.splitlines()
                    if l.startswith('DIAG_BT4 ') and '"evento": "rnd"' in l]
        if not sorteios or any(e['poeira_vagas'] != 2 for e in sorteios):
            raise AssertionError('contagem das duas vagas da poeira incorreta')

        def muda(texto, evento, campo, valor):
            linhas = texto.splitlines()
            for i, linha in enumerate(linhas):
                if linha.startswith('DIAG_BT4 '):
                    e = json.loads(linha[9:])
                    if e['evento'] == evento:
                        e[campo] = valor
                        linhas[i] = 'DIAG_BT4 '+json.dumps(e)
                        return '\n'.join(linhas)+'\n'
            raise AssertionError('evento ausente no positivo: '+evento)

        negativos = [
            ('vazio', '', 'rnd', 0, 0),
            ('processo com erro', rnd, 'rnd', 0, 2),
            ('fim ausente', '\n'.join(l for l in rnd.splitlines() if '"evento": "fim"' not in l), 'rnd', 0, 0),
            ('fim repetido', rnd+next(l for l in rnd.splitlines() if '"evento": "fim"' in l)+'\n', 'rnd', 0, 0),
            ('início antes da janela', muda(rnd, 'inicio', 'vblank', 0), 'rnd', 0, 0),
            ('corte adiantado', muda(rnd, 'fim', 'vblank', 4), 'rnd', 0, 0),
            ('contagem errada', muda(rnd, 'fim', 'contagens', {}), 'rnd', 0, 0),
            ('estado do gerador', muda(rnd, 'rnd', 'depois', 0), 'rnd', 0, 0),
            ('pilha ausente', muda(rnd, 'rnd', 'pilha', ''), 'rnd', 0, 0),
            ('vagas da poeira ausentes', muda(rnd_poeira, 'rnd', 'poeira_vagas', None), 'rnd', 0, 0),
            ('vagas da poeira fora do limite', muda(rnd_poeira, 'rnd', 'poeira_vagas', 129), 'rnd', 0, 0),
            ('ordem dos eventos', muda(rnd, 'rnd', 'vblank', 2), 'rnd', 0, 0),
            ('outro tipo', rnd, 'carga', 0, 0),
            ('outra intervenção', carga, 'carga', 0, 0),
            ('cópia alterada', muda(carga, 'leitura', 'lido', [999, 999]), 'carga', 1, 0),
            ('portas incompletas', muda(carga, 'leitura', 'nativo', [1]), 'carga', 1, 0),
            ('pose ausente', muda(carga, 'desenho', 'estado', {}), 'carga', 1, 0),
            ('pose sem números', muda(carga, 'desenho', 'estado',
                                     dict(type=0, frame=0, timer='0', presses=0, count=0, flags=0)), 'carga', 1, 0),
            ('exceção do GDB', rnd+'Python Exception: erro de teste\n', 'rnd', 0, 0),
            ('queda do programa', rnd+'Program received signal SIGSEGV\n', 'rnd', 0, 0),
        ]
        for nome, texto, tipo, espelha, rc in negativos:
            confere(texto, tipo, espelha, rc, False, nome)
        r = coleta('rnd', 0, fim=30)
        if r.returncode == 0:
            raise AssertionError('o GDB aceitou programa que terminou antes do corte')
        confere(r.stdout, 'rnd', 0, r.returncode, False, 'fim prematuro real')
        r = coleta('rnd', 0, vagas=1, ciclo=True)
        if r.returncode == 0:
            raise AssertionError('o GDB aceitou uma lista livre cíclica')
        confere(r.stdout, 'rnd', 0, r.returncode, False, 'lista livre cíclica real')
        for (tipo, espelha), texto in originais.items():
            confere(texto, tipo, espelha, 0, True, f'restaurado {tipo}/{espelha}')
        confere(rnd_poeira, 'rnd', 0, 0, True, 'restaurado com poeira')
        print('TUDO CERTO: quatro coletas nativas, 22 negativos e restaurações; sem execução do jogo')


if __name__ == '__main__':
    main()
