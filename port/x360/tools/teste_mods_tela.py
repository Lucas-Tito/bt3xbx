#!/usr/bin/env python3
"""Executa a tela C++ real; cada mutante precisa compilar e falhar na execução."""
from pathlib import Path
import subprocess
import tempfile
import re
import sys
import argparse

RAIZ=Path(__file__).resolve().parents[3]
FONTE=RAIZ/'port/x360/src/f2/mods_tela.cpp'
ISO_TELA=RAIZ/'port/x360/src/f2/iso_tela.cpp'
CAIXA=RAIZ/'port/x360/src/f2/caixa_sistema.cpp'
DESENHO=RAIZ/'port/x360/src/f2/iso_tela_desenho.h'


def compilar(pasta,fonte,arquitetura,iso_tela=ISO_TELA,caixa=CAIXA):
    exe=pasta/'tela'
    cc,flags=('powerpc-linux-gnu-g++',['-static','-fsigned-char']) if arquitetura=='ppc' else ('g++',[])
    subprocess.run([cc,*flags,'-std=c++03','-O2','-Wall','-Wextra','-Werror','-Wno-unused-function',
                    '-Iport/x360/src/teste_instalar/ui','-Iport/x360/src','-Iport/x360/src/f2',
                    '-Iport/x360/conv',str(fonte),str(iso_tela),str(caixa),'port/x360/src/teste_instalar/ui/teste_mods_tela.cpp',
                    '-o',str(exe)],cwd=RAIZ,check=True)
    return exe


def rodar(exe,caso,rc=0,prefixo=()):
    r=subprocess.run([*prefixo,str(exe),caso],capture_output=True,text=True)
    if r.returncode!=rc or (rc and 'FALHA:' not in r.stderr):
        raise ValueError(f'{caso}: {r.returncode}: {r.stdout}{r.stderr}')
    print(f'{caso}: saída {rc}',flush=True)


def textos(fonte=None):
    fonte=fonte if fonte is not None else (RAIZ/'port/x360/src/iso_avisos.h').read_text()
    aprovado={'MODS_SOLTOS_DESTAQUE':'WARNING: unconverted mod files detected.',
              'MODS_SOLTOS_MENSAGEM':('This game is loading files that were not converted or verified for Xbox 360. '
                                      'Crashes, freezes and broken saves are likely. Do not report problems from this setup on the official bt3xbx repo.')}
    for nome,texto in aprovado.items():
        m=re.search(r'wchar_t \*const '+nome+r' = L"([^"]*)";',fonte)
        if not m or m[1]!=texto:
            raise ValueError('texto aprovado alterado')
    return aprovado


CASOS=('nenhum','visto','soltos','soltos-cancel','soltos-cancel-b','pacote','pacote-ja-apertado','pacote-cancel','pacote-cancel-b',
       'ambos','ambos-cancel','outra-porta','pacote-outra-porta','outra-base','recusado','sem-thread')


def main(arquitetura):
    textos()
    prefixo=['qemu-ppc'] if arquitetura=='ppc' else []
    with tempfile.TemporaryDirectory(prefix='mods-tela-') as tmp:
        d=Path(tmp);exe=compilar(d,FONTE,arquitetura)
        ruim=d/'texto.h';ruim.write_text((RAIZ/'port/x360/src/iso_avisos.h').read_text().replace('Crashes, freezes','Falhas, freezes'))
        r=subprocess.run([sys.executable,__file__,'--texto',str(ruim)],capture_output=True,text=True)
        if r.returncode!=1 or 'texto aprovado alterado' not in r.stderr:raise ValueError('verificador aceitou texto errado')
        print('verificador do texto visto falhando: texto aprovado alterado',flush=True)
        for c in CASOS:
            rodar(exe,c,prefixo=prefixo)
        # (arquivo, trecho, troca, caso): cada mutante compila e tem de falhar na execução do caso
        mutantes=[
            (FONTE,'if(!Mods360_Ativo())return 1;','if(0)return 1;','nenhum'),
            (FONTE,'Mods360_Confirmar();','(void)0;','soltos'),
            (FONTE,'dev->Present(NULL,NULL,NULL,NULL);','(void)0;','visto'),
            # tela dos soltos: sem a pergunta, Cancel confirmando ou sem sair, sem o Cancel registrado
            (FONTE,'if(avisos&2)','if(0)','soltos'),
            (FONTE,'MODS_SOLTOS_MENSAGEM)!=0','MODS_SOLTOS_MENSAGEM)==0','soltos-cancel'),
            (FONTE,'Diario_Escrever("mods: aviso cancelado");\n            return 0;\n        }\n    }\n    if(avisos)','Diario_Escrever("mods: aviso cancelado");\n            Mods360_Confirmar();return 0;\n        }\n    }\n    if(avisos)','soltos-cancel'),
            (FONTE,'MODS_SOLTOS_MENSAGEM)!=0) {\n            Diario_Escrever("mods: aviso cancelado");\n            return 0;','MODS_SOLTOS_MENSAGEM)!=0) {\n            Diario_Escrever("mods: aviso cancelado");','soltos-cancel'),
            (FONTE,'MODS_SOLTOS_MENSAGEM)!=0) {\n            Diario_Escrever("mods: aviso cancelado");','MODS_SOLTOS_MENSAGEM)!=0) {\n            (void)0;','soltos-cancel-b'),
            (FONTE,'if(avisos&2) {','if(avisos&2 && !(avisos&1)) {','ambos'),
            # cores: o destaque deixa de ser vermelho; a mensagem passa a ser vermelha
            (DESENHO,'TELA_ESCALA, TELA_FALHA);\n    }\n    telaAscii(m','TELA_ESCALA, TELA_TEXTO);\n    }\n    telaAscii(m','soltos'),
            (DESENHO,'linhas[nd + i], TELA_X, TELA_Y + (l++) * TELA_PASSO, TELA_ESCALA, TELA_TEXTO','linhas[nd + i], TELA_X, TELA_Y + (l++) * TELA_PASSO, TELA_ESCALA, TELA_FALHA','soltos'),
            # pergunta do pacote: o Cancel deixa de sair, ou sai confirmando, ou não registra
            (FONTE,'ISO_CONV_HIBRIDO)!=0','ISO_CONV_HIBRIDO)==0','pacote-cancel'),
            (FONTE,'            return 0;\n        }\n    }','        }\n    }','pacote-cancel'),
            (FONTE,'            Diario_Escrever("mods: aviso cancelado");\n            return 0;','            Diario_Escrever("mods: aviso cancelado");\n            Mods360_Confirmar();return 0;','pacote-cancel'),
            (FONTE,'Diario_Escrever("mods: aviso cancelado");','(void)0;','pacote-cancel'),
            (FONTE,'IsoTela_Pergunta(dev,"mods-pacote",MODS_T_TITULO,ISO_CONV_HIBRIDO)','0','pacote'),
            # recusas: voltam a desenhar a tela própria, trocam o texto, ou não usam a janela do sistema
            (FONTE,'MODS_RECUSA_BASE:MODS_RECUSA_VERIFICACAO','MODS_RECUSA_VERIFICACAO:MODS_RECUSA_BASE','outra-base'),
            (FONTE,'CaixaSistema_Recusa(dev,MODS_RECUSA_TITULO,','IsoTela_Pergunta(dev,"x",MODS_T_TITULO,L"x");if(0)CaixaSistema_Recusa(dev,MODS_RECUSA_TITULO,','recusado'),
            (CAIXA,'static LPCWSTR kBotoes[1]','LPCWSTR kBotoes[1]','recusado'),
            (CAIXA,'static XOVERLAPPED sOv;','XOVERLAPPED sOv;','recusado'),
            (CAIXA,'XMB_ERRORICON','0','recusado'),
            (ISO_TELA,'seleção %s (esquerda','seleção Convert (esquerda','pacote'),
        ]
        for i,(arq,de,para,caso) in enumerate(mutantes):
            p=d/str(i);p.mkdir();f=p/arq.name
            if de not in arq.read_text():raise ValueError(f'mutação {i} não encontrou alvo')
            f.write_text(arq.read_text().replace(de,para))
            if arq==DESENHO:
                # o header é incluído por aspas: as cópias dos dois .cpp ao lado do header mutado o enxergam primeiro
                (p/FONTE.name).write_text(FONTE.read_text());(p/ISO_TELA.name).write_text(ISO_TELA.read_text())
                exe=compilar(p,p/FONTE.name,arquitetura,iso_tela=p/ISO_TELA.name)
                rodar(exe,caso,1,prefixo)
                continue
            argumentos={FONTE:{},ISO_TELA:{'iso_tela':f},CAIXA:{'caixa':f}}[arq]
            # a mutação do FONTE vai como fonte principal; as outras trocam a cópia correspondente
            exe=compilar(p,f if arq==FONTE else FONTE,arquitetura,**argumentos)
            rodar(exe,caso,1,prefixo)
    print('telas de mods: tudo certo',flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__+' Na PPC, chamar pelo ~/vez.sh.')
    p.add_argument('--arquitetura',choices=['x86','ppc'],default='x86')
    p.add_argument('--texto',type=Path);a=p.parse_args()
    try:
        if a.texto:textos(a.texto.read_text())
        else:main(a.arquitetura)
    except (ValueError,subprocess.SubprocessError) as e:raise SystemExit(f'FALHA: {e}')
