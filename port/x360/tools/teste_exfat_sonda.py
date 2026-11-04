#!/usr/bin/env python3
"""Exercita a sonda real com volume sintético e cópias estragadas, sem dados do jogo."""
from pathlib import Path
import struct
import subprocess
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
with tempfile.TemporaryDirectory() as tmp:
    d = Path(tmp)
    (d / 'teste.c').write_text(r'''
#include <stdio.h>
#include <stdarg.h>
#include "exfat_exame.h"
static FILE *f;
static int ler(void *ctx, ExU64 p, void *b, unsigned n) {
    (void)ctx; return !fseek(f,(long)p,SEEK_SET) && fread(b,1,n,f)==n;
}
static void logar(const char *s, ...) {
    va_list ap; va_start(ap,s); vprintf(s,ap); va_end(ap); puts("");
}
int main(int argc, char **argv) {
    ExExame e; (void)argc; memset(&e,0,sizeof(e));
    f=fopen(argv[1],"rb"); if (!f) return 2;
    e.ler=ler; e.log=logar; return Exfat_Examinar(&e)?0:1;
}
''')
    exe = d / 'teste'
    subprocess.run(['gcc', '-std=c89', '-Wall', '-Wextra', '-Werror', '-I'+str(RAIZ/'port/x360/src'),
                    str(d/'teste.c'), '-o', str(exe)], check=True)
    b=bytearray(16384)
    b[3:11]=b'EXFAT   '; b[510:512]=b'\x55\xaa'
    struct.pack_into('<Q',b,72,32)
    for pos,n in ((80,8),(84,1),(88,9),(92,20),(96,2)):
        struct.pack_into('<I',b,pos,n)
    b[108:111]=bytes((9,0,1))
    p=9*512; b[p]=0x85; b[p+1]=2; b[p+32]=0xc0; b[p+35]=9
    struct.pack_into('<Q',b,p+56,5914853376)
    b[p+64]=0xc1; b[p+66:p+84]='teste.iso'.encode('utf-16le')
    for nome,dados,rc,trecho in [('válida',b,0,"'teste.iso'"),
        ('assinatura',b[:3]+b'ERRADO  '+b[11:],1,'nenhuma partição'),
        ('setor',b[:108]+bytes((13,))+b[109:],1,'boot'),
        ('raiz',b[:96]+struct.pack('<I',500)+b[100:],1,'boot')]:
        arq=d/(nome+'.img'); arq.write_bytes(dados)
        r=subprocess.run([str(exe),str(arq)],capture_output=True,text=True)
        assert r.returncode==rc and trecho in r.stdout,(nome,r.stdout,r.returncode)
        print(f'{nome}: saída {r.returncode}; '+r.stdout.strip().splitlines()[-1])
print('sonda exFAT: tudo certo; três imagens estragadas recusadas')
