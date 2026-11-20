#!/usr/bin/env python3
"""Prova a referência x86 lendo a imagem B14 inteira, com recusas restauradas.

Uso: teste_referencia_imagem_bt4.py ISO IMAGEM.idx REFERENCIA SAIDA
Os negativos alteram uma cópia privada do mapa; a imagem fica só para leitura.
Não roda o jogo nem substitui banco, combate ou comparação independente.
Exige a referência V2 (largura 1 de substituição): um mapa V1 de rodada
anterior é recusado no cabeçalho e o teste não passa, é preciso gerar o V2.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess

import bt4_censo_formatos as censo
import imagem_bt4 as im
from referencia_imagem_bt4 import CAB, REG, TRECHO, projetar
from teste_imagem_bt4 import Partes
from teste_leitor_bt4 import apoio

RAIZ = Path(__file__).resolve().parents[3]
RECURSOS = ('pzs4us1/00003.bin', 'pzs4us2/00750.bin', 'pzs4us0/50002.bin',
            'pzs4us0/50252.bin', 'pzs4us1/00738.bin', 'pzs4us1/01533.bin',
            'pzs4us1/01568.bin', 'pzs4us1/01632.bin', 'pzs4us1/01667.bin',
            'pzs4us2/02209.bin', 'pzs4us2/01896.bin', 'pzs4us3/00000.bin',
            'pzs4us1/00473.bin')
# Sem reparo nem recompressão LE: a referência tem de devolver o original da ISO.
ORIGINAIS = RECURSOS[:4]+('pzs4us1/00473.bin',)


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


def ensaiar(a):
    a.saida.mkdir(parents=True, exist_ok=False)
    copia = a.saida/'referencia-privada.bin'
    shutil.copyfile(a.referencia, copia)
    a.referencia = copia
    # Exemplo fechado, independente da biblioteca de conversão, e marcas inválidas.
    le = bytes(range(24))
    be = le[:2][::-1]+le[2:6][::-1]+le[6:14][::-1]+le[14:]
    marcas = b'\x02\x80\x04'+b'\x80'*3+b'\x08'+b'\x80'*7+b'\x01'*10
    exigir(projetar(be, marcas)[0] == le, 'exemplo de larguras 2/4/8')
    for ruim in (b'\0', b'\x80', b'\x04\x80', b'\x03', b'\x02\x80\x80'):
        try:
            projetar(bytes(len(ruim)), ruim)
        except ValueError:
            pass
        else:
            raise ValueError('projetor aceitou marca inválida')
    fonte = a.saida/'prova.c'
    fonte.write_text(r'''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat_game.h"
/* o iso360.c e o plat_game.c pedem, de fora, o gancho do 360 para o complemento corrompido e as receitas do
   conversor (as mesmas que o teste_leitor_bt4.py liga); aqui o gancho nunca é chamado */
void Port_X360ComplementoBT4Corrompido(void) { abort(); }
void Port_HbCarga(const char *nome, void *b, unsigned n, unsigned e) { (void)nome; (void)b; (void)n; (void)e; abort(); }
const char *Port_FileRoot(void) { return getenv("BT3_DATA"); }
void *Port_LowAlloc(size_t n) { return malloc(n); }
int MenuLabels_MusicIds(const char *p, int *ids, int n) { (void)p; (void)ids; (void)n; return 0; }
int main(int argc, char **argv) {
    char rel[128], ref[1800], caminho[2048], x[7919], y[7919];
    FILE *f, *r;
    size_t n, m;
    long tam, pos;
    void *meta;
    if (argc != 3 || !PortGame_IsBT4() || PortGame_CharacterCount() != 250 ||
        PortGame_Costumes(0) != atoi(argv[2]) || PortGame_Voice(0,0) != 0x1D012 ||
        PortGame_Voice(0,1) != 0x1D10C) return 3;
    while (scanf("%127s %1799s", rel, ref) == 2) {
        snprintf(caminho,sizeof(caminho),"%s/%s",Port_FileRoot(),rel);
        f = fopen(caminho,"rb"); r = fopen(ref,"rb");
        if (!f || !r || fseek(r,0,SEEK_END) || (tam = ftell(r)) < 0 ||
            fseek(f,0,SEEK_END) || ftell(f) != tam || fseek(f,0,SEEK_SET)) return 4;
        rewind(r);
        do {
            n = fread(x,1,sizeof(x),f); m = fread(y,1,sizeof(y),r);
            if (n != m || memcmp(x,y,n)) return 5;
        } while (n);
        /* (o fread da imagem vai direto ao leitor, como no 360, sem passar pelo FILE: o fim se confere por outra
           leitura vazia, não pelo feof) */
        if (fread(x,1,1,f) != 0) return 6;
        for (pos = 0; pos < tam; pos += 4093) {
            if (fseek(f,pos,SEEK_SET) || fseek(r,pos,SEEK_SET)) return 7;
            n = fread(x,1,23,f); m = fread(y,1,23,r);
            if (n != m || memcmp(x,y,n)) return 8;
        }
        fclose(f); fclose(r);
    }
    meta = PortGame_Metadata(0,0);
    r = fopen(argv[1],"rb");
    if (!meta || meta != PortGame_Metadata(0,0) || !r) return 9;
    pos = 0;
    while ((n = fread(x,1,sizeof(x),r))) {
        if (memcmp((char *)meta+pos,x,n)) return 10;
        pos += n;
    }
    fclose(r);
    puts("Referência stdio: tudo certo; perfil, metadados, leitura inteira e seek sem raiz extraída");
    return 0;
}
''')
    exe = a.saida/'prova'
    # (o iso_stdio.c já inclui o iso_sha.c: ligá-lo de novo dá definição repetida)
    subprocess.run(['gcc','-m32','-std=gnu99','-O2','-DPORT_TEST_X360','-D_FILE_OFFSET_BITS=64',
                    '-Wall','-Wextra','-Werror','-Wno-stringop-truncation',
                    '-I/usr/include/x86_64-linux-gnu','-Iport/x360/src/som/teste/xtl',
                    '-Iport/x360/conv','-Iport/include',str(fonte),
                    'port/x360/headless/iso_stdio.c','port/src/plat_game.c']+
                   [f for f in apoio(RAIZ) if not f.endswith(('mods_ausentes.c', 'iso_sha.c'))]+
                   ['-Wl,--wrap=fopen','-Wl,--wrap=fopen64','-Wl,--wrap=fread','-Wl,--wrap=fseek',
                    '-Wl,--wrap=ftell','-Wl,--wrap=fclose','-lpthread','-o',str(exe)], cwd=RAIZ, check=True)
    p = Partes(a.imagem)
    o = im.Origem(a.iso)
    negativos = []
    try:
        iso = im.Iso9660(o)
        volumes = im.Volumes(iso, im.identificar_revisao(iso)['BIN/DBZ4.BIN'])
        env = dict(os.environ, BT3_ISO=str(a.imagem.resolve()), BT3_ISO_REFERENCIA=str(a.referencia.resolve()),
                   BT3_DATA=str(a.saida.resolve()/'raiz-inexistente'), BT3_IMAGEM_TESTE='1')
        exigir(not Path(env['BT3_DATA']).exists(), 'raiz não pode existir')
        stdin = []
        with a.referencia.open('rb') as f:
            cab = f.read(CAB.size)
            for rel in RECURSOS:
                v, i = int(rel[6]), int(rel[8:13])
                id_ = sum(censo.CONTAGENS[:v])+i
                f.seek(CAB.size+REG.size*id_)
                off, tam, n, sha_be, sha_le = REG.unpack(f.read(REG.size))
                pos, real = volumes.entrada(rel)
                be = p.ler(pos, real)
                exigir(tam == real and hashlib.sha256(be).digest() == sha_be, rel+': registro BE')
                saida = bytearray(be)
                f.seek(off)
                for _ in range(n):
                    ini, count, w = TRECHO.unpack(f.read(TRECHO.size))
                    if w == 1:
                        saida[ini:ini+count] = f.read(count)
                        continue
                    for k in range(ini, ini+count*w, w):
                        saida[k:k+w] = saida[k:k+w][::-1]
                exigir(hashlib.sha256(saida).digest() == sha_le, rel+': referência independente por trecho')
                if rel in ORIGINAIS:
                    exigir(saida == o.ler(pos, real), rel+': LE difere do original sem reparo')
                ref = a.saida/(rel.replace('/','_'))
                ref.write_bytes(saida)
                stdin.append(f'{rel} {ref.resolve()}\n')
        trajes = censo.trajes_da_tabela((a.saida/'pzs4us1_00003.bin').read_bytes())
        meta = (a.saida/'pzs4us2_00750.bin').resolve()

        def rodar():
            return subprocess.run([str(exe.resolve()),str(meta),str(trajes[0])], env=env,
                                  input=''.join(stdin), capture_output=True, text=True, timeout=120)

        def positivo():
            r = rodar()
            exigir(r.returncode == 0 and 'Referência stdio: tudo certo' in r.stdout,
                   f'positivo rc={r.returncode}: {r.stdout}\n{r.stderr}')

        positivo()
        print('Positivo: treze recursos da imagem (com 00473, de menu), perfil, trajes, vozes e metadados; tudo certo',flush=True)

        def negar(nome, arquivo, pos, ruim, mensagem=None):
            with arquivo.open('r+b') as f:
                f.seek(pos); bom = f.read(len(ruim)); f.seek(pos); f.write(ruim)
            try:
                r = rodar()
                exigir(r.returncode != 0 and (mensagem is None or mensagem in r.stderr),
                       f'negativo {nome} não acusado: rc={r.returncode}, {r.stdout} {r.stderr}')
            finally:
                with arquivo.open('r+b') as f:
                    f.seek(pos); f.write(bom)
            positivo()
            negativos.append(nome)
            print('RECUSOU e restaurou: '+nome,flush=True)

        # PortGame_Costumes abre comum3 antes das demais entradas.
        id_ = censo.CONTAGENS[0]+3
        regpos = CAB.size+REG.size*id_
        with a.referencia.open('rb') as f:
            f.seek(regpos); registro = f.read(REG.size)
        off, tam, n, _, _ = REG.unpack(registro)
        exigir(n > 0 and tam > 0, 'comum3 sem números')
        negar('magia do mapa', a.referencia, 0, b'X', 'cabeçalho')
        negar('contagem do mapa', a.referencia, 20, struct.pack('<I',116677), 'cabeçalho')
        negar('mapa de outra imagem', a.referencia, 24, bytes([cab[24]^1]), 'outra imagem')
        negar('tamanho da entrada', a.referencia, regpos+8, struct.pack('<I',tam+1), 'registro fora')
        negar('offset fora', a.referencia, regpos, struct.pack('<Q',2**40), 'registro fora')
        negar('SHA BE', a.referencia, regpos+16, bytes([registro[16]^1]), 'SHA BE')
        negar('SHA LE', a.referencia, regpos+48, bytes([registro[48]^1]), 'SHA LE')
        negar('largura inválida', a.referencia, off+8, struct.pack('<I',3), 'largura')
        negar('trecho além do fim', a.referencia, off, struct.pack('<I',tam), 'intervalo')
        with a.referencia.open('rb') as f:
            f.seek(off+8); largura = struct.unpack('<I',f.read(4))[0]
        negar('largura válida mas errada', a.referencia, off+8,
              struct.pack('<I',2 if largura != 2 else 4))
        # Menu recomprimido em BE: o 00473 só vira o original pelos trechos de largura 1.
        id_ = censo.CONTAGENS[0]+473
        with a.referencia.open('rb') as f:
            f.seek(CAB.size+REG.size*id_)
            off473, tam473, n473, _, _ = REG.unpack(f.read(REG.size))
            f.seek(off473)
            cabeca = None
            for _ in range(n473):
                aqui = f.tell()
                ini, count, w = TRECHO.unpack(f.read(TRECHO.size))
                if w == 1:
                    cabeca = (aqui, count)
                    break
            exigir(cabeca is not None, '00473 sem trecho de substituição')
        negar('verificador: byte de dentro do bloco de substituição', a.referencia, cabeca[0]+TRECHO.size,
              bytes([0xff ^ a.referencia.read_bytes()[cabeca[0]+TRECHO.size]]), 'SHA LE')
        negar('trecho de largura 1 além do fim da entrada', a.referencia, cabeca[0]+4,
              struct.pack('<I',tam473+1), 'intervalo')
        negar('mapa V1', a.referencia, 12, b'1', 'cabeçalho')
        ref = a.saida/'pzs4us2_00750.bin'
        negar('verificador: referência adulterada', ref, 0, bytes([ref.read_bytes()[0]^1]))
        env['BT3_ISO_REFERENCIA'] += '.ausente'
        r = rodar()
        exigir(r.returncode == 2 and 'cabeçalho' in r.stderr, 'mapa ausente não recusado')
        env['BT3_ISO_REFERENCIA'] = str(a.referencia.resolve())
        positivo()
        negativos.append('mapa ausente')
        resumo = dict(recursos=list(RECURSOS), recusas=negativos, imagem=str(a.imagem.resolve()),
                      referencia=str(a.referencia.resolve()), banco=False, jogo=False)
        (a.saida/'resumo.json').write_text(json.dumps(resumo,indent=2)+'\n')
        print(f'Referência imagem B14: tudo certo; {len(negativos)} recusas restauradas',flush=True)
    finally:
        p.fechar()
        o.fechar()


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso',type=Path); p.add_argument('imagem',type=Path)
    p.add_argument('referencia',type=Path); p.add_argument('saida',type=Path)
    ensaiar(p.parse_args())
