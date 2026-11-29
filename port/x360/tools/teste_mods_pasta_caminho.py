#!/usr/bin/env python3
"""Prova a função pura Mod_CaminhoBusca (mods_pasta.c): um separador só entre raiz e subpasta, curinga opcional,
recusa por tamanho. Compila com gcc -std=c89 -Wall -Werror. Um mutante (a função sempre acrescentando o
separador, o defeito do console em 11/11) é compilado e tem de reprovar."""
from pathlib import Path
import subprocess
import sys
import tempfile

RAIZ = Path(__file__).resolve().parents[3]
FONTE = RAIZ/'port/x360/conv/mods_pasta.c'

# (raiz, rel, curinga, esperado); None = recusa
CASOS = [
    ('game:\\gamedata-X\\mods', '', 0, 'game:\\gamedata-X\\mods/'),
    ('game:\\gamedata-X\\mods', '', 1, 'game:\\gamedata-X\\mods/*'),
    ('game:\\gamedata-X\\mods', 'pzs3us2/', 1, 'game:\\gamedata-X\\mods/pzs3us2/*'),
    ('game:\\gamedata-X\\mods\\', '', 1, 'game:\\gamedata-X\\mods\\*'),
    ('game:\\gamedata-X\\mods\\', 'pzs3us2/', 1, 'game:\\gamedata-X\\mods\\pzs3us2/*'),
    ('game:\\gamedata-X\\mods\\', 'pzs3us2/', 0, 'game:\\gamedata-X\\mods\\pzs3us2/'),
    ('/tmp/mods/', 'a/b/', 0, '/tmp/mods/a/b/'),
    ('/tmp/mods', 'a/b/', 0, '/tmp/mods/a/b/'),
    ('/tmp/mods/', '', 1, '/tmp/mods/*'),
    ('', 'x/', 0, '/x/'),
    # limite: raiz de 4 + separador + rel de 3 + curinga + NUL = 10
    ('abcd', 'efg', 1, 'abcd/efg*'),
    ('abcd', 'efgh', 1, None),
]


def gerar(cap=10):
    linhas = []
    for r, rel, cur, esp in CASOS:
        c = lambda s: '"'+s.replace('\\', '\\\\')+'"'
        capn = cap if r == 'abcd' else 256
        linhas.append(f'    prova({c(r)},{c(rel)},{cur},{capn},{"NULL" if esp is None else c(esp)});')
    return '''#include <stdio.h>
#include <string.h>
#include "mods_pasta.h"
static int falhas;
static int duplo(const char *s) {
    for(;*s;s++)if((s[0]=='/' || s[0]=='\\\\') && (s[1]=='/' || s[1]=='\\\\'))return 1;
    return 0;
}
static void prova(const char *raiz,const char *rel,int cur,unsigned cap,const char *esp) {
    char out[256];
    int ok;
    memset(out,'#',sizeof(out));
    ok=Mod_CaminhoBusca(out,cap,raiz,rel,cur);
    if(!esp) {
        if(ok) {printf("FALHA: [%s][%s] cabia em %u: %s\\n",raiz,rel,cap,out);falhas++;}
        return;
    }
    if(!ok) {printf("FALHA: [%s][%s] recusado\\n",raiz,rel);falhas++;return;}
    if(strcmp(out,esp)) {printf("FALHA: [%s][%s] deu [%s], esperado [%s]\\n",raiz,rel,out,esp);falhas++;}
    if(duplo(out)) {printf("FALHA: separador duplo em [%s]\\n",out);falhas++;}
}
int main(void) {
'''+'\n'.join(linhas)+'''
    if(falhas)return 1;
    puts("caminho de busca: tudo certo");
    return 0;
}
'''


def compilar_rodar(fonte, pasta):
    (pasta/'t.c').write_text(gerar())
    exe = pasta/'t'
    subprocess.run(['gcc', '-std=c89', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-I', str(RAIZ/'port/x360/conv'),
                    str(pasta/'t.c'), str(fonte), '-o', str(exe)], check=True, cwd=RAIZ)
    return subprocess.run([str(exe)], capture_output=True, text=True)


def main():
    with tempfile.TemporaryDirectory(prefix='mods-caminho-') as tmp:
        d = Path(tmp)
        r = compilar_rodar(FONTE, d)
        sys.stdout.write(r.stdout)
        if r.returncode != 0:
            raise ValueError('função real reprovou: '+r.stdout+r.stderr)
        # mutante: sempre acrescenta o separador
        alvo = "int sep=!(a && (raiz[a-1]=='/' || raiz[a-1]=='\\\\'));"
        txt = FONTE.read_text()
        if alvo not in txt:
            raise ValueError('mutante não encontrou alvo')
        m = d/'m'
        m.mkdir()
        (m/'mods_pasta.c').write_text(txt.replace(alvo, 'int sep=1;'))
        r = compilar_rodar(m/'mods_pasta.c', m)
        if r.returncode != 1 or 'separador duplo' not in r.stdout:
            raise ValueError('mutante do separador não reprovou: '+r.stdout+r.stderr)
        print('mutante visto falhando: '+[l for l in r.stdout.splitlines() if 'separador duplo' in l][0])
    print('caminho de busca dos mods: tudo certo')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, subprocess.SubprocessError) as e:
        raise SystemExit(f'FALHA: {e}')
