#!/usr/bin/env python3
"""Exercita o coletor no GDB nativo e recusa cópias adulteradas dos logs."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

FERRAMENTA = Path(__file__).with_name('bt4_diagnostico.py').resolve()
MINIMO = r'''
#include <stdio.h>
unsigned gPortVBlanks;
unsigned long long gPortRandNext=1;
struct LoadPad {unsigned gamePressed;} gPad[2],gNativePad[2];
struct Load {int type,frame,timer,presses,count,flags;} gLoadScreen;
int Port_Rand(void) {gPortRandNext=gPortRandNext*6364136223846793005ull+1;return gPortRandNext>>32;}
void Load_ReadInput(void) {gLoadScreen.count+=gPad[0].gamePressed;}
void Load_DrawScreen(void) {gLoadScreen.timer++;}
void Port_Trace(unsigned vblanks) {printf("teste %u\n",vblanks);}
int main(void) {
    for(gPortVBlanks=0;gPortVBlanks<12;gPortVBlanks++) {
        gNativePad[0].gamePressed=gPortVBlanks&1;
        Load_ReadInput();Load_DrawScreen();Port_Rand();Port_Trace(gPortVBlanks);
    }
    return 0;
}
'''


def main():
    with tempfile.TemporaryDirectory(prefix='bt4-diag-teste-', dir=Path.home()) as temp:
        pasta = Path(temp)
        fonte = pasta/'minimo.c'
        fonte.write_text(MINIMO)
        subprocess.run(['gcc', '-O0', '-g', str(fonte), '-o', str(pasta/'minimo')], check=True)

        def coleta(tipo, espelha, fim=8):
            ambiente = dict(os.environ, DEBUGINFOD_URLS='', BT4_DIAG_TIPO=tipo,
                            BT4_DIAG_INICIO='3', BT4_DIAG_FIM=str(fim), BT4_DIAG_ESPELHA=str(espelha))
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
            ('ordem dos eventos', muda(rnd, 'rnd', 'vblank', 2), 'rnd', 0, 0),
            ('outro tipo', rnd, 'carga', 0, 0),
            ('outra intervenção', carga, 'carga', 0, 0),
            ('cópia alterada', muda(carga, 'leitura', 'lido', [999, 999]), 'carga', 1, 0),
            ('portas incompletas', muda(carga, 'leitura', 'nativo', [1]), 'carga', 1, 0),
            ('exceção do GDB', rnd+'Python Exception: erro de teste\n', 'rnd', 0, 0),
            ('queda do programa', rnd+'Program received signal SIGSEGV\n', 'rnd', 0, 0),
        ]
        for nome, texto, tipo, espelha, rc in negativos:
            confere(texto, tipo, espelha, rc, False, nome)
        r = coleta('rnd', 0, fim=30)
        if r.returncode == 0:
            raise AssertionError('o GDB aceitou programa que terminou antes do corte')
        confere(r.stdout, 'rnd', 0, r.returncode, False, 'fim prematuro real')
        for (tipo, espelha), texto in originais.items():
            confere(texto, tipo, espelha, 0, True, f'restaurado {tipo}/{espelha}')
        print('TUDO CERTO: três coletas nativas, 17 negativos e restaurações; sem execução do jogo')


if __name__ == '__main__':
    main()
