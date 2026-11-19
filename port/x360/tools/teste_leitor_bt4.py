#!/usr/bin/env python3
"""Prova o iso360.c real com diretórios/programas B14 e volumes esparsos.

Os bytes da ISO do jogador ficam só na pasta de build. Este ensaio prova
identidade, transporte, índices e stdio; não prova carga nem conversão do jogo.
Na PPC, chamar dentro de ~/vez.sh. Cada estrago é restaurado antes de continuar.
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import zlib

import hashlib
import shutil

import imagem_bt4 as im
from imagem_bt4 import (Origem, Iso9660, Volumes, importar_upstream, cauda_arquivos,
                        montar_cauda, NOMES_CAUDA, SETOR)
from dividir_imagem import indice, MAX_PARTE
import bt4_censo_formatos as censo

RAIZ = Path(__file__).resolve().parents[3]


def apoio(raiz):
    """Os fontes que o iso360.c pede desde o piloto híbrido (a mesma lista do teste_iso_partes.py), só os que existem
    na árvore (a 1.2.0 só tinha o iso_sha.c)."""
    conv = [raiz/'port/x360/conv'/f for f in ('iso_sha.c', 'iso_imagem.c', 'catalogo.c', 'hibrido.c', 'hibrido_ler.c',
                                              'mods.c', 'iso_partes.c', 'iso_conjunto.c')]
    extras = conv + [raiz/'port/x360/src/teste_iso/mods_ausentes.c']
    return [str(f) for f in extras if f.exists() and (f.name == 'iso_sha.c' or (raiz/'port/x360/conv/hibrido.c').exists())]


def compilar(saida, ppc, fonte=None, raiz=RAIZ):
    saida.mkdir(parents=True, exist_ok=True)
    src = saida/'prova.c'
    src.write_text('''#define main prova_boot
#include "teste_iso/teste_iso.c"
#undef main
#include "''' + str((fonte or RAIZ/'port/x360/src/iso360.c').resolve()) + '''"
int main(int argc, char **argv) {
    unsigned v, i, n = 0;
    char rel[128], ref[1600], a[4096], b[4096];
    void *f;
    FILE *origem;
    size_t x, y;
    if (argc != 2) return 2;
    Iso_Iniciar(); Iso_Iniciar();
    if (Iso_Recusada() != atoi(argv[1])) return 3;
    if (Iso_Recusada()) {
        if (Iso_BT4Convertida() || Iso_Abrir("native-disc.json") || Iso_Abrir("pzs4us1/00003.bin")) return 4;
        puts("RECUSOU: imagem inteira fechada"); return 0;
    }
    if (!Iso_BT4Convertida() || Iso_Abrir("mods/native-disc.json") || Iso_Abrir("pzs3us0/00000.bin")) return 5;
    for (v = 0; v < 4; v++) {
        for (i = 0; i < sBT4Contagens[v]; i++) {
            sprintf(rel, "pzs4us%u/%05u.bin", v, i);
            f = Iso_Abrir(rel);
            if (!f || f == (void *)-1 || Iso_Posicionar(f, 0, SEEK_END) ||
                Iso_Posicao(f) != (long)sAfs[v].tab[i * 2 + 1] || Iso_Fechar(f)) return 6;
            n++;
        }
        sprintf(rel, "pzs4us%u/%05u.bin", v, sBT4Contagens[v]);
        if (Iso_Abrir(rel)) return 7;
    }
    while (scanf("%127s %1599s", rel, ref) == 2) {
        f = Iso_Abrir(rel); origem = fopen(ref, "rb");
        if (!f || f == (void *)-1 || !origem) return 8;
        do {
            x = fread(a, 1, sizeof(a), origem); y = Iso_Ler(b, 1, sizeof(b), f);
            if (x != y || memcmp(a, b, x)) return 9;
        } while (x);
        rewind(origem);
        if (Iso_Posicionar(f, 0, SEEK_SET) || Iso_Caractere(f) != fgetc(origem)) return 10;
        Iso_Fechar(f); fclose(origem);
    }
    if (sNPartes && !partes_leitora(getenv("BT3_ISO"))) return 11;
    if (sNPartes) {
        __int64 pos = (__int64)sParteTam - 4;
        for (v = 0; v < 2; v++)
            if (!partes_ler(v, pos, b, 9) || memcmp(b, "FRONTEIRA", 9)) return 12;
    }
    printf("CONFORME: %u entradas, cauda, leitura, seek, EOF e duas vias\\n", n);
    return 0;
}
''')
    cc = ['powerpc-linux-gnu-gcc', '-static'] if ppc else ['gcc', '-m32', '-I/usr/include/x86_64-linux-gnu']
    exe = saida/'prova'
    subprocess.run(cc+['-D_FILE_OFFSET_BITS=64', '-std=gnu89', '-O2', '-Wall', '-Wextra', '-Werror',
                      '-Wdeclaration-after-statement', '-Wno-stringop-truncation',
                      '-I'+str(raiz/'port/x360/src/som/teste/xtl'), '-I'+str(raiz/'port/x360/src'),
                      '-I'+str(raiz/'port/x360/conv'), str(src), *apoio(raiz),
                      '-lpthread', '-o', str(exe)], check=True)
    return exe


class Ensaio:
    def __init__(self, iso, pasta, ppc):
        self.pasta, self.ppc = pasta, ppc
        pasta.mkdir(parents=True, exist_ok=True)
        self.o = Origem(iso)
        self.iso = Iso9660(self.o)
        blobs = {n:self.iso.ler_arquivo('/'+n) for n in ['SLUS_219.78', 'BIN/DBZ4.BIN', 'BIN/DBZP.BIN']}
        self.volumes = Volumes(self.iso, blobs['BIN/DBZ4.BIN'])
        self.arquivos = cauda_arquivos(blobs, self.ler, False, *importar_upstream(), str(pasta))
        self.perfil = json.loads(self.arquivos[0][1])
        self.partes = [pasta/f'ensaio.{i:03}' for i in range(2)]
        self.idx = pasta/'ensaio.idx'
        self.cauda, self.total = montar_cauda(self.o.tamanho, self.arquivos, 0, {'convertido':116678,'cru':0,'vazio':0}, 0)
        self.idx.write_bytes(indice(self.total, MAX_PARTE))
        for i, p in enumerate(self.partes):
            with p.open('wb') as f:
                f.truncate(min(MAX_PARTE, self.total-i*MAX_PARTE))
        # Até o primeiro volume: diretórios, CNF e os três programas reais.
        self.gravar(0, self.o.ler(0, min(self.volumes.inicio)))
        self.gravar(self.o.tamanho, self.cauda)
        self.gravar(MAX_PARTE-4, b'FRONTEIRA')
        self.refs = []
        for nome, b in self.arquivos:
            p = pasta/nome
            p.write_bytes(b)
            self.refs.append((nome, p))
        # Conteúdo inventado de uma entrada física em cada volume, inclusive vazio.
        for v in range(4):
            i = next(i for i, (_, n) in enumerate(self.volumes.desloc[v]) if n)
            pos, n = self.volumes.desloc[v][i]
            b = (f'VOLUME{v}'.encode()+bytes(1)).ljust(n, b'\0')
            self.gravar(pos, b)
            p = pasta/f'entrada{v}.bin'; p.write_bytes(b)
            self.refs.append((f'pzs4us{v}/{i:05d}.bin', p))
        self.exe = compilar(pasta/'pcppc', ppc)
        self.negativos = []

    def ler(self, rel):
        p, n = self.volumes.entrada(rel)
        return self.o.ler(p, n)

    def gravar(self, pos, b):
        while b:
            v, off = divmod(pos, MAX_PARTE)
            trecho = b[:MAX_PARTE-off]
            with self.partes[v].open('r+b') as f:
                f.seek(off); f.write(trecho)
            pos += len(trecho); b = b[len(trecho):]

    def rodar(self, motivo=0, mensagem=None, teste=False, exe=None):
        env = {k:v for k,v in os.environ.items() if k not in ('BT3_ISO', 'BT3_IMAGEM_TESTE')}
        env['BT3_ISO'] = str(self.idx)
        if teste: env['BT3_IMAGEM_TESTE'] = '1'
        r = subprocess.run((['qemu-ppc'] if self.ppc else [])+[str(exe or self.exe), str(motivo)],
                           env=env, input=''.join(f'{a} {b}\n' for a,b in self.refs),
                           capture_output=True, text=True, timeout=120)
        if r.returncode or (mensagem and mensagem not in r.stdout):
            raise ValueError(f'rc={r.returncode}, esperado {motivo}, {mensagem}:\n{r.stdout}\n{r.stderr}')
        return r.stdout

    def rodape(self, b):
        b = bytearray(b); struct.pack_into('<I', b, 60, 0)
        struct.pack_into('<I', b, 60, zlib.crc32(b))
        return b

    def negar(self, nome, pos, bom, ruim, mensagem, motivo=4, crc=False, teste=False):
        self.gravar(pos, self.rodape(ruim) if crc else ruim)
        self.rodar(motivo, mensagem, teste)
        self.gravar(pos, bom)
        self.rodar()
        self.negativos.append(nome)
        print('RECUSOU e restaurou:', nome, flush=True)

    def provas(self):
        print(self.rodar().splitlines()[-1], flush=True)
        fim, bom = self.total-SETOR, self.cauda[-SETOR:]
        for nome, off, fmt, valor, msg in [
            ('versão', 16, '<I', 2, 'versão'), ('flags desconhecidas',20,'<I',8,'flags'),
            ('modificada sem o manifesto',20,'<I',4,'flags'),
            ('parcial',20,'<I',1,'parcial'), ('teste sem chave',20,'<I',2,'exige BT3_IMAGEM_TESTE=1'),
            ('tamanho ISO',24,'<Q',self.o.tamanho-SETOR,'tamanho da ISO'),
            ('tamanho lógico',32,'<Q',self.total-SETOR,'total lógico'),
            ('contagem cauda',40,'<I',3,'contagem'), ('contagem entradas',44,'<I',116677,'116678'),
            ('pendência',56,'<I',1,'pendentes'), ('offset cauda',96,'<Q',self.o.tamanho+SETOR,'deslocamento'),
            ('tamanho cauda',104,'<I',0xffffffff,'tamanho de arquivo'), ('reserva registro',108,'<I',1,'cauda'),
            ('reserva rodapé',384,'<I',1,'reserva')]:
            b = bytearray(bom); struct.pack_into(fmt,b,off,valor)
            self.negar(nome,fim,bom,b,msg,crc=True)
        b = bytearray(bom); b[60] ^= 1
        self.negar('CRC',fim,bom,b,'CRC32')
        b = bytearray(bom); b[64] ^= 1
        self.negar('nome cauda',fim,bom,b,'nome',crc=True)
        for i, (nome, conteudo) in enumerate(self.arquivos):
            pos, = struct.unpack_from('<Q', bom, 96+80*i)
            b = bytearray(conteudo); b[-1] ^= 1
            self.negar('SHA '+nome,pos,conteudo,b,'SHA-256 da cauda')
        for nome in ['SLUS_219.78', 'BIN/DBZ4.BIN', 'BIN/DBZP.BIN']:
            lba, _, _ = self.iso.achar(nome)
            original = self.o.ler(lba*SETOR,1)
            self.negar('revisão '+nome,lba*SETOR,original,bytes([original[0]^1]),'revisão B14 não suportada',3)
        # Perfil com SHA correto, mas flags incoerentes, identidade escondida ou duplicada.
        for nome, perfil in [('parcial JSON', dict(self.perfil, image={'version':1,'converted':True,'partial':True})),
                             ('idioma',dict(self.perfil,language='es')),
                             ('chave extra',dict(self.perfil, falso='bt4'))]:
            self.perfil_cauda(perfil,0)
            self.rodar(4,'perfil incoerente')
            self.gravar(self.o.tamanho,self.cauda); (self.pasta/'native-disc.json').write_bytes(self.arquivos[0][1]); self.rodar()
            self.negativos.append(nome); print('RECUSOU e restaurou:', nome,flush=True)
        self.perfil_cauda(dict(self.perfil,image={'version':1,'converted':True,'partial':False,
                                                'test':True,'test_entries':['pzs4us2/02209.bin']}),2)
        self.rodar(4,'exige BT3_IMAGEM_TESTE=1')
        print(self.rodar(teste=True).splitlines()[-1],flush=True)
        # Bit parcial vence a autorização de teste.
        r = bytearray(self.cauda_teste[-SETOR:]); struct.pack_into('<I',r,20,3)
        self.gravar(fim,self.rodape(r)); self.rodar(4,'parcial',teste=True)
        self.gravar(self.o.tamanho,self.cauda); (self.pasta/'native-disc.json').write_bytes(self.arquivos[0][1]); self.rodar()
        self.negativos += ['teste sem chave com perfil coerente','parcial mesmo com chave']
        # Extensão de volume menor que a tabela original, nas duas ordens ISO.
        lba, n, _ = self.iso.achar('DATA/PZS4US3.AFS')
        # Encontra o registro real no diretório DATA já copiado.
        bloco = self.o.ler(0,min(self.volumes.inicio))
        at = bloco.index(b'PZS4US3.AFS;1')-33+10
        original = bloco[at:at+8]
        exigido = self.volumes.desloc[3][-1][0]+self.volumes.desloc[3][-1][1]-lba*SETOR
        ruim = struct.pack('<I',exigido-SETOR)+struct.pack('>I',exigido-SETOR)
        self.negar('volume truncado',at,original,ruim,'volume truncado')
        for v, parte in enumerate(self.partes):
            guardada = parte.with_suffix('.guardada'); parte.rename(guardada)
            self.rodar(4,'faltando'); guardada.rename(parte); self.rodar()
            self.negativos.append(f'parte faltante {v}')
        indice_bom = self.idx.read_bytes(); b = bytearray(indice_bom); b[36] ^= 1
        self.idx.write_bytes(b); self.rodar(4,'adulterado'); self.idx.write_bytes(indice_bom); self.rodar()
        self.negativos.append('índice adulterado')
        n = self.partes[1].stat().st_size
        with self.partes[1].open('r+b') as f:f.truncate(n-1)
        self.rodar(4,'truncada')
        with self.partes[1].open('r+b') as f:f.truncate(n)
        self.gravar(self.o.tamanho,self.cauda); (self.pasta/'native-disc.json').write_bytes(self.arquivos[0][1]); self.rodar()
        self.negativos.append('parte truncada')
        # O verificador tem de acusar leitores que aceitam bytes estragados.
        fonte = (RAIZ/'port/x360/src/iso360.c').read_text()
        cab = (RAIZ/'port/x360/src/iso_bt4.h').read_text()
        mutantes = 0
        for i, (antes,depois,off,msg) in enumerate([
            ('~crc != le32(b + 60)','~crc != le32(b + 60) && flags == 0xffffffffu',60,'CRC32'),
            ('memcmp(hash, r + 48, 32)','(memcmp(hash, r + 48, 32) && flags == 0xffffffffu)',112,'SHA-256')]):
            # Preserva o uso da variável para o mutante também passar -Werror.
            m = self.pasta/f'mutante{i}'; m.mkdir(exist_ok=True)
            (m/'iso360.c').write_text(fonte)
            mutado = cab.replace(antes,depois)
            if i == 0: mutado = mutado.replace('~crc != le32(b + 60) && flags == 0xffffffffu',
                                              '~crc != le32(b + 60) && le32(b + 20) == 0xffffffffu')
            if mutado == cab: raise ValueError('mutante sem alteração')
            (m/'iso_bt4.h').write_text(mutado)
            exe = compilar(m,self.ppc,m/'iso360.c')
            b = bytearray(bom); b[off] ^= 1
            self.gravar(fim,b if off==60 else self.rodape(b))
            try:self.rodar(4,msg,exe=exe)
            except ValueError:mutantes += 1
            else:raise ValueError('verificador aceitou leitor mutante')
            self.gravar(fim,bom); self.rodar()
            print('ACUSOU leitor mutante:',msg,flush=True)
        mutantes += self.modificada()
        mutantes += self.geometria()
        resumo = dict(entradas=116678,recusas=self.negativos,mutantes=mutantes,ppc=self.ppc)
        self.stdio()
        resumo['stdio'] = 'conforme, negativo e restauração'
        (self.pasta/'resumo.json').write_text(json.dumps(resumo,indent=2)+'\n')
        print(f'leitor B14: tudo certo; {len(self.negativos)} recusas, {mutantes} mutantes',flush=True)

    def stdio(self):
        # O perfil recebe o comum3 na ordem do host; os outros recursos
        # continuam sendo bytes da imagem. Não se executa combate x86/BE.
        lib = self.pasta/'conv.so'
        censo.construir(lib)
        conversor = censo.Conversor(lib)
        comum = self.ler('pzs4us1/00003.bin')
        trajes = censo.trajes_da_tabela(comum)
        meta = self.ler('pzs4us2/00750.bin')
        if self.ppc:
            comum, _ = conversor.converter(comum,'comum3','pzs4us1/00003.bin')
            meta, _ = conversor.converter(meta,'bt4_metadados','pzs4us2/00750.bin')
        # As sondas por fopen do perfil também consultam o cabeçalho das vozes.
        for i in (50002,50252):
            rel = f'pzs4us0/{i:05d}.bin'
            voz = self.ler(rel)
            if self.ppc:voz, _ = conversor.converter(voz,'bt4_som',rel)
            self.gravar(self.volumes.entrada(rel)[0],voz)
        self.gravar(self.volumes.entrada('pzs4us1/00003.bin')[0],comum)
        self.gravar(self.volumes.entrada('pzs4us2/00750.bin')[0],meta)
        ref = self.pasta/'metadados.bin'; ref.write_bytes(meta)
        src = self.pasta/'stdio.c'
        src.write_text(r'''#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plat_game.h"
const char *Port_FileRoot(void) { const char *r = getenv("BT3_DATA"); return r ? r : "gamedata"; }
void *Port_LowAlloc(size_t n) { return malloc(n); }
int MenuLabels_MusicIds(const char *p, int *ids, int n) { (void)p; (void)ids; (void)n; return 0; }
/* O BT4 não passa pelo manifesto híbrido do BT3 nem pela caixa do complemento corrompido (main360.cpp). */
void Port_HbCarga(const char *nome, void *b, unsigned n, unsigned e) { (void)nome; (void)b; (void)n; (void)e; abort(); }
void Port_X360ComplementoBT4Corrompido(void) { abort(); }
#ifdef PORT_BIG_ENDIAN
#include "conv.h"
const char *Conv_FormatoDe(const char *p) { (void)p; return NULL; }
int Conv_Arquivo(const char *p, conv_u8 *b, conv_ofs n, conv_u8 *f, char *m, int c) {
    (void)p; (void)b; (void)n; (void)f; (void)m; (void)c; return -1;
}
/* A imagem desta prova é a normal: nenhuma entrada crua do BT4 modificado chega à conversão. */
int Conv_Formato(const char *a, const char *b, conv_u8 *c, conv_ofs d, conv_u8 *e, char *f, int g) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; abort();
}
int Conv_Icones360Padrao(conv_u8 *a, conv_ofs b, char *c) { (void)a; (void)b; (void)c; abort(); }
/* O save extra do BT4 (BT4CUST1) no 360 passa pelo cartão (save360); esta prova não salva nada. */
int PortMc_GravaArquivo(const char *p, const void *d, long n) { (void)p; (void)d; (void)n; abort(); }
void PortMc_RecuperaArquivo(const char *p) { (void)p; }
#endif
int main(int argc, char **argv) {
    char rel[128], ref[1600], caminho[1800], a[4096], b[4096];
    FILE *f, *r;
    size_t n, m;
    unsigned i;
    void *meta;
    long tamanho;
    if (argc != 3 || !PortGame_IsBT4() || PortGame_CharacterCount() != 250 ||
        PortGame_VolumeCount(3) != 30000 || PortGame_Costumes(0) != atoi(argv[2]) ||
        PortGame_Voice(0,0) != 0x1D012 || PortGame_Voice(0,1) != 0x1D10C) return 1;
    while (scanf("%127s %1599s", rel, ref) == 2) {
        snprintf(caminho,sizeof(caminho),"%s/%s",Port_FileRoot(),rel);
        f = fopen(caminho,"rb"); r = fopen(ref,"rb");
        if (!f || !r) return 2;
        do {
            n = fread(a,1,sizeof(a),f); m = fread(b,1,sizeof(b),r);
            if (n != m || memcmp(a,b,n)) return 3;
        } while (n);
        /* (o fread da imagem vai direto ao leitor, como no 360, sem passar pelo FILE: o fim se confere por outra
           leitura vazia, não pelo feof) */
        if (fread(a,1,1,f) != 0 || fseek(f,0,SEEK_SET) || !fgets(a,sizeof(a),f)) return 4;
        fclose(f); fclose(r);
    }
    meta = PortGame_Metadata(0,0); if (!meta || meta != PortGame_Metadata(0,0)) return 5;
    f = fopen(argv[1],"rb"); if (!f || fseek(f,0,SEEK_END)) return 6;
    tamanho = ftell(f); rewind(f);
    for (i = 0; i < (unsigned)tamanho; i++) if (((unsigned char *)meta)[i] != fgetc(f)) return 7;
    fclose(f);
    puts("CONFORME: fopen/fread/fseek/ftell/fgets/EOF, perfil, trajes, vozes, metadados e cache");
    return 0;
}
''')
        exe = self.pasta/'stdio'
        cc = ['powerpc-linux-gnu-gcc','-static','-DPORT_BIG_ENDIAN'] if self.ppc else ['gcc', '-m32', '-I/usr/include/x86_64-linux-gnu']
        subprocess.run(cc+['-DPORT_TEST_X360','-D_FILE_OFFSET_BITS=64','-std=gnu99','-O2',
                          '-I'+str(RAIZ/'port/x360/src/som/teste/xtl'),'-I'+str(RAIZ/'port/x360/conv'),
                          '-I'+str(RAIZ/'port/include'),str(src),str(RAIZ/'port/x360/headless/iso_stdio.c'),
                          str(RAIZ/'port/src/plat_game.c')]+
                       [f for f in apoio(RAIZ) if not f.endswith(('mods_ausentes.c',)) and
                        (self.ppc or not f.endswith('iso_sha.c'))]+
                       # (os mesmos embrulhos da build sem janela: o iso_stdio.c lê fread, fseek, ftell e fclose da
                       # imagem direto do leitor desde o 89934b1d)
                       ['-Wl,--wrap=fopen','-Wl,--wrap=fopen64','-Wl,--wrap=fread','-Wl,--wrap=fseek',
                        '-Wl,--wrap=ftell','-Wl,--wrap=fclose','-lpthread','-o',str(exe)],check=True)
        def executar(padrao=False):
            env = dict(os.environ,BT3_ISO=str(self.idx),BT3_DATA=str(self.pasta/'raiz-inexistente'))
            env.pop('BT3_IMAGEM_TESTE',None)
            if padrao:env.pop('BT3_DATA',None)
            return subprocess.run((['qemu-ppc'] if self.ppc else [])+[str(exe),str(ref),str(trajes[0])],
                                  env=env,input=''.join(f'{a} {b}\n' for a,b in self.refs[:4]),
                                  capture_output=True,text=True,timeout=120)
        r = executar()
        if r.returncode:raise ValueError(f'stdio rc={r.returncode}: {r.stdout} {r.stderr}')
        if executar(padrao=True).returncode:raise ValueError('raiz padrão do stdio falhou')
        print(r.stdout.strip(),flush=True)
        ref.write_bytes(bytes([meta[0]^1])+meta[1:])
        r = executar()
        if r.returncode != 7:raise ValueError('verificador stdio não acusou os metadados adulterados')
        ref.write_bytes(meta)
        if executar().returncode:raise ValueError('restauração stdio falhou')
        print('ACUSOU e restaurou: referência dos metadados stdio',flush=True)

    def modificada(self):
        """A imagem modificada (bit 2, conversor global etapa 2b) com um manifesto inventado sobre os mesmos volumes
        esparsos: todas LEGADO_BE na mesma posição, menos uma CRU_LE por volume (a entrada inventada, lida crua na
        x86 e sem conversão nesta prova, que não liga o conversor) e as vazias OPACO. Recusas do manifesto com o
        hash da cauda e o CRC refeitos (só a conferência do manifesto pode acusar), o leitor da 1.2.0 recusando a
        modificada e um leitor mutante que não confere a posição dos registros. Devolve os mutantes acusados."""
        cruas = {(v, int(rel[8:13])) for v, (rel, _) in enumerate(self.refs[4:8])}
        regs = []
        for v, n in enumerate(censo.CONTAGENS):
            for i in range(n):
                pos, tam = self.volumes.desloc[v][i]
                r = dict(volume=v, indice=i, pos=pos, tam=tam, estado=im.LEGADO_BE, receita='bt4_vazio', corpo=0,
                         base=(v, i), extras=0, sha=bytes(32), sha_origem=bytes(32))
                if not tam or (v, i) in cruas:
                    sha = hashlib.sha256(self.ler_imagem(pos, tam)).digest()
                    r.update(estado=im.CRU_LE if tam else im.OPACO, receita='bt4_vazio' if tam else None,
                             corpo=tam, base=None, sha=sha, sha_origem=sha)
                regs.append(r)
        manifesto = im.montar_manifesto(self.o.tamanho, bytes(32), bytes.fromhex(im.CATALOGO_HASH), regs)
        legado = sum(r['estado'] == im.LEGADO_BE for r in regs)
        vazias = sum(not r['tam'] for r in regs)
        contas = {'convertido': legado, 'cru': len(regs)-legado-vazias, 'vazio': vazias}

        def publicar(m):
            cauda, total = montar_cauda(self.o.tamanho, self.arquivos+[(im.NOME_MANIFESTO, m)], im.FLAG_MODIFICADA,
                                        contas, 0)
            self.idx.write_bytes(indice(total, MAX_PARTE))
            with self.partes[1].open('r+b') as f:
                f.truncate(total-MAX_PARTE)
            self.gravar(self.o.tamanho, cauda)
            return cauda

        cauda = publicar(manifesto)
        print(self.rodar().splitlines()[-1], '(imagem modificada)', flush=True)
        cab = 128+32*1  # uma receita só (bt4_vazio)
        k = next(j for j, r in enumerate(regs) if r['estado'] == im.CRU_LE)
        estragos = [('catálogo de outra base', 72, 'catálogo'), ('versão do manifesto', 16, 'cabeçalho'),
                    ('contagem do cabeçalho', 104, 'contagens'),
                    ('posição de um registro', cab+112*k+8, 'registro'),
                    ('estado de um registro', cab+112*k+20, 'registro'),
                    ('CRU_LE com base', cab+112*k+32, 'registro'),
                    ('enchimento do nome de receita', 128+20, 'receitas')]
        for nome, off, msg in estragos:
            m = bytearray(manifesto)
            m[off] ^= 1
            publicar(bytes(m))
            self.rodar(4, msg)
            self.negativos.append('modificada: '+nome)
            print('RECUSOU (modificada):', nome, flush=True)
        # Rodapé com as contagens trocadas (o manifesto bom): só o cruzamento com o rodapé acusa.
        contas_boas = dict(contas)
        contas.update(convertido=legado-1, cru=contas['cru']+1)
        publicar(manifesto)
        self.rodar(4, 'contagens')
        contas.update(contas_boas)
        self.negativos.append('modificada: contagens do rodapé')
        print('RECUSOU (modificada): contagens do rodapé', flush=True)
        # Modificada com o bit de teste: recusada mesmo com a chave.
        c2, _ = montar_cauda(self.o.tamanho, self.arquivos+[(im.NOME_MANIFESTO, manifesto)],
                             im.FLAG_MODIFICADA | 2, contas, 0)
        publicar(manifesto)
        self.gravar(self.o.tamanho, c2)
        self.rodar(4, 'teste', teste=True)
        self.negativos.append('modificada com teste')
        # Entrada crua com um byte trocado: o hash na abertura derruba (Port_Abortar).
        publicar(manifesto)
        pos, tam = regs[k]['pos'], regs[k]['tam']
        bom = self.ler_imagem(pos, 1)
        self.gravar(pos, bytes([bom[0] ^ 1]))
        try:
            self.rodar()
        except ValueError as e:
            if 'hash da entrada crua mudou' not in str(e):
                raise
        else:
            raise ValueError('entrada crua estragada aceita')
        self.gravar(pos, bom)
        self.negativos.append('modificada: entrada crua estragada')
        print('RECUSOU (modificada): entrada crua com um byte trocado', flush=True)
        # O leitor da 1.2.0 recusa a modificada (flag desconhecida).
        acusados = 0
        velho = self.pasta/'rel120'
        velho.mkdir(exist_ok=True)
        arq = subprocess.run(['git', 'archive', 'rel-1.2.0', 'port/x360/src', 'port/x360/conv'], cwd=RAIZ,
                             check=True, capture_output=True).stdout
        subprocess.run(['tar', '-x', '-C', str(velho)], input=arq, check=True)
        exe_velho = compilar(velho/'build', self.ppc, velho/'port/x360/src/iso360.c', raiz=velho)
        self.rodar(4, 'flags', exe=exe_velho)
        print('RECUSOU: o leitor da 1.2.0 recusa a imagem modificada', flush=True)
        self.negativos.append('modificada no leitor da 1.2.0')
        shutil.rmtree(velho)
        # Leitor mutante: não confere a posição dos registros contra o DBZ4.
        fonte = (RAIZ/'port/x360/src/iso360.c').read_text()
        cab_h = (RAIZ/'port/x360/src/iso_bt4.h').read_text()
        antes = 'pos != sAfs[v].ini + sAfs[v].tab[i * 2] ||'
        if antes not in cab_h:
            raise ValueError('mutante sem alteração')
        m = self.pasta/'mutante-manifesto'; m.mkdir(exist_ok=True)
        (m/'iso360.c').write_text(fonte)
        (m/'iso_bt4.h').write_text(cab_h.replace(antes, '(pos != sAfs[v].ini + sAfs[v].tab[i * 2] && !pos) ||'))
        exe = compilar(m, self.ppc, m/'iso360.c')
        ruim = bytearray(manifesto); ruim[cab+112*k+8] ^= 8
        publicar(bytes(ruim))
        try:
            self.rodar(4, 'registro', exe=exe)
        except ValueError:
            acusados += 1
            print('ACUSOU leitor mutante: posição do registro do manifesto', flush=True)
        else:
            raise ValueError('verificador aceitou leitor mutante do manifesto')
        # A normal de volta, como estava.
        self.idx.write_bytes(indice(self.total, MAX_PARTE))
        with self.partes[1].open('r+b') as f:
            f.truncate(self.total-MAX_PARTE)
        self.gravar(self.o.tamanho, self.cauda)
        self.rodar()
        return acusados

    def geometria(self):
        """(frente D) A modificada de um mod que muda tamanhos: no volume 3, uma entrada perde um setor e a seguinte o
        ganha (o DBZ4 da imagem muda só na tabela), e a ISO ganha 16 setores no fim (o PVD diz outro tamanho). Aceita
        com o bit 2 e o manifesto na geometria nova; recusa a normal com outro volume, o DBZ4 com um byte fora das
        tabelas e o manifesto na geometria antiga; acusa um leitor sem a máscara do DBZ4 e outro que aceita outro
        volume sem o bit 2. Devolve os mutantes acusados."""
        refs = {rel for rel, _ in self.refs}
        v = 3
        desloc = self.volumes.desloc[v]
        a = next(i for i in range(len(desloc)-2, 0, -1) if desloc[i][1] >= 2*SETOR and
                 f'pzs4us{v}/{i:05d}.bin' not in refs and f'pzs4us{v}/{i+1:05d}.bin' not in refs)
        lba_dbz4, tam_dbz4, _ = self.iso.achar('BIN/DBZ4.BIN')
        dbz4 = self.o.ler(lba_dbz4*SETOR, tam_dbz4)
        novo = bytearray(dbz4)
        base, n = im.DBZ4_TABELAS[v]
        x, y = struct.unpack_from('<HH', novo, base+282+2*a)
        struct.pack_into('<HH', novo, base+282+2*a, x-1, y+1)
        if im.dbz4_mascarado(bytes(novo)) != im.DBZ4_MASCARADO_SHA256:
            raise ValueError('DBZ4 de prova fora da identidade mascarada')
        pvd = self.o.ler(16*SETOR, SETOR)
        iso_tam = self.o.tamanho+16*SETOR
        pvd_novo = bytearray(pvd)
        struct.pack_into('<I', pvd_novo, 80, iso_tam//SETOR)
        struct.pack_into('>I', pvd_novo, 84, iso_tam//SETOR)
        geo = [list(d) for d in self.volumes.desloc]
        geo[v][a+1] = (desloc[a+1][0]-SETOR, desloc[a+1][1]+SETOR)
        geo[v][a] = (desloc[a][0], desloc[a][1]-SETOR)
        cruas = {(w, int(rel[8:13])) for w, (rel, _) in enumerate(self.refs[4:8])}

        def registros(d):
            regs = []
            for w, k in enumerate(censo.CONTAGENS):
                for i in range(k):
                    pos, tam = d[w][i]
                    r = dict(volume=w, indice=i, pos=pos, tam=tam, estado=im.LEGADO_BE, receita='bt4_vazio', corpo=0,
                             base=(w, i), extras=0, sha=bytes(32), sha_origem=bytes(32))
                    if not tam or (w, i) in cruas:
                        sha = hashlib.sha256(self.ler_imagem(pos, tam)).digest()
                        r.update(estado=im.CRU_LE if tam else im.OPACO, receita='bt4_vazio' if tam else None,
                                 corpo=tam, base=None, sha=sha, sha_origem=sha)
                    regs.append(r)
            return regs
        regs_novos, regs_velhos = registros(geo), registros(self.volumes.desloc)
        legado = sum(r['estado'] == im.LEGADO_BE for r in regs_novos)
        vazias = sum(not r['tam'] for r in regs_novos)
        contas = {'convertido': legado, 'cru': len(regs_novos)-legado-vazias, 'vazio': vazias}
        cauda_velha_tam = len(self.cauda)

        def publicar(regs, modificada=True, dbz4_img=bytes(novo)):
            arquivos = list(self.arquivos)
            if modificada:
                arquivos.append((im.NOME_MANIFESTO, im.montar_manifesto(iso_tam, bytes(32),
                                                                       bytes.fromhex(im.CATALOGO_HASH), regs)))
            cauda, total = montar_cauda(iso_tam, arquivos, im.FLAG_MODIFICADA if modificada else 0,
                                        contas if modificada else {'convertido': 116678, 'cru': 0, 'vazio': 0}, 0)
            self.gravar(lba_dbz4*SETOR, dbz4_img)
            self.gravar(16*SETOR, bytes(pvd_novo))
            self.gravar(self.o.tamanho, bytes(cauda_velha_tam))
            self.idx.write_bytes(indice(total, MAX_PARTE))
            with self.partes[1].open('r+b') as f:
                f.truncate(total-MAX_PARTE)
            self.gravar(iso_tam, cauda)

        publicar(regs_novos)
        print(self.rodar().splitlines()[-1], '(modificada com outros tamanhos e outro volume)', flush=True)
        # A normal (flags 0) com o DBZ4 da Rev2 e o volume maior: recusada pelo tamanho do volume.
        publicar(None, modificada=False, dbz4_img=dbz4)
        self.rodar(3, 'não é a modificada')
        self.negativos.append('geometria: normal com outro volume')
        print('RECUSOU (geometria): imagem normal com o volume de outro tamanho', flush=True)
        # DBZ4 com um byte fora das tabelas (o primeiro byte do cabeçalho do volume 0).
        ruim = bytearray(novo); ruim[0] ^= 1
        publicar(regs_novos, dbz4_img=bytes(ruim))
        self.rodar(3, 'revisão B14 não suportada')
        self.negativos.append('geometria: DBZ4 com um byte fora das tabelas')
        print('RECUSOU (geometria): DBZ4 com um byte fora das tabelas', flush=True)
        # O manifesto da geometria antiga sobre o DBZ4 novo.
        publicar(regs_velhos)
        self.rodar(4, 'registro')
        self.negativos.append('geometria: manifesto com as posições antigas')
        print('RECUSOU (geometria): manifesto com as posições antigas', flush=True)
        # Leitores mutantes: sem a máscara do DBZ4; aceitando outro volume sem o bit 2.
        fonte = (RAIZ/'port/x360/src/iso360.c').read_text()
        cab_h = (RAIZ/'port/x360/src/iso_bt4.h').read_text()
        acusados = 0
        for i, (antes, depois, caso, motivo, msg) in enumerate([
                ('return !memcmp(hash, sBT4Dbz4Mascarado, 32);',
                 'return !memcmp(hash, sBT4Dbz4Mascarado, 32) || tam == BT4_DBZ4_TAM;',
                 lambda: publicar(regs_novos, dbz4_img=bytes(ruim)), 3, 'revisão B14 não suportada'),
                ('if (outra && !(sBT4Flags & BT4_FLAG_MODIFICADA)) {',
                 'if (outra && !(sBT4Flags & BT4_FLAG_MODIFICADA) && sBT4Flags == 0xffffffffu) {',
                 lambda: publicar(None, modificada=False, dbz4_img=dbz4), 3, 'não é a modificada')]):
            if antes not in cab_h:
                raise ValueError('mutante sem alteração')
            m = self.pasta/f'mutante-geometria{i}'; m.mkdir(exist_ok=True)
            (m/'iso360.c').write_text(fonte)
            (m/'iso_bt4.h').write_text(cab_h.replace(antes, depois))
            exe = compilar(m, self.ppc, m/'iso360.c')
            caso()
            self.rodar(motivo, msg)  # o leitor de verdade recusa o mesmo caso
            try:
                self.rodar(motivo, msg, exe=exe)
            except ValueError:
                acusados += 1
                print('ACUSOU leitor mutante (geometria):', msg, flush=True)
            else:
                raise ValueError('verificador aceitou leitor mutante da geometria')
        # A normal de volta, como estava.
        self.gravar(lba_dbz4*SETOR, dbz4)
        self.gravar(16*SETOR, pvd)
        self.idx.write_bytes(indice(self.total, MAX_PARTE))
        with self.partes[1].open('r+b') as f:
            f.truncate(self.total-MAX_PARTE)
        self.gravar(self.o.tamanho, self.cauda)
        self.rodar()
        return acusados

    def ler_imagem(self, pos, n):
        saida = b''
        while n:
            v, off = divmod(pos, MAX_PARTE)
            with self.partes[v].open('rb') as f:
                f.seek(off)
                b = f.read(min(n, MAX_PARTE-off))
            saida += b
            pos += len(b)
            n -= len(b)
        return saida

    def perfil_cauda(self, perfil, flags):
        conteudo = (json.dumps(perfil,indent=2)+'\n').encode()
        arquivos = [(self.arquivos[0][0],conteudo)]+self.arquivos[1:]
        cauda, total = montar_cauda(self.o.tamanho,arquivos,flags,{'convertido':116678,'cru':0,'vazio':0},0)
        if total != self.total:raise ValueError('perfil de prova mudou o alinhamento')
        self.cauda_teste = cauda
        self.gravar(self.o.tamanho,cauda)
        (self.pasta/'native-disc.json').write_bytes(conteudo)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso',type=Path); p.add_argument('saida',type=Path)
    p.add_argument('--ppc',action='store_true'); a = p.parse_args()
    if a.saida.exists():p.error('a pasta de saída já existe')
    e = Ensaio(a.iso,a.saida,a.ppc)
    try:e.provas()
    finally:e.o.fechar()


if __name__ == '__main__':main()
