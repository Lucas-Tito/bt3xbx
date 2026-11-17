#!/usr/bin/env python3
"""Compila a enumeração C89 sem a constante ausente do xtl.h real. Não substitui o XDK."""
from pathlib import Path
import subprocess
import tempfile

RAIZ=Path(__file__).resolve().parents[3]
FONTE=RAIZ/'port/x360/conv/mods_pasta.c'


def main():
    with tempfile.TemporaryDirectory(prefix='mods-xtl-') as t:
        d=Path(t)
        # Só declarações necessárias; não oferece FILE_ATTRIBUTE_REPARSE_POINT.
        (d/'xtl.h').write_text('''
typedef unsigned long DWORD;
typedef void *HANDLE;
typedef struct { DWORD dwFileAttributes,nFileSizeHigh,nFileSizeLow; char cFileName[260]; } WIN32_FIND_DATA;
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_NO_MORE_FILES 18
#define FILE_ATTRIBUTE_DIRECTORY 0x10
HANDLE FindFirstFile(const char *,WIN32_FIND_DATA *);
int FindNextFile(HANDLE,WIN32_FIND_DATA *);
int FindClose(HANDLE);
DWORD GetLastError(void);
''')
        guarda='#ifndef FILE_ATTRIBUTE_REPARSE_POINT\n#define FILE_ATTRIBUTE_REPARSE_POINT 0x400\n#endif\n'
        fonte=FONTE.read_text()
        if fonte.count(guarda)!=1:raise ValueError('guarda local ausente ou duplicada')
        for nome,texto,ok in [('atual',fonte,True),('sem-guarda',fonte.replace(guarda,''),False)]:
            f=d/f'{nome}.c';f.write_text(texto)
            r=subprocess.run(['gcc','-std=c89','-pedantic-errors','-Wno-long-long','-Wall','-Wextra','-Werror',
                              '-D_XBOX','-I'+str(d),'-Iport/x360/conv','-c',str(f),'-o',str(d/'pasta.o')],
                             cwd=RAIZ,capture_output=True,text=True)
            if (r.returncode==0)!=ok or (not ok and 'FILE_ATTRIBUTE_REPARSE_POINT' not in r.stderr):
                raise ValueError(f'{nome}: resultado inesperado: {r.stderr}')
            print(f'{nome}: compilação '+('aprovada' if ok else 'recusada pela constante ausente'),flush=True)
    print('enumeração sem constante no xtl.h: tudo certo')


if __name__=='__main__':
    try:main()
    except (ValueError,subprocess.SubprocessError) as e:raise SystemExit(f'FALHA: {e}')
