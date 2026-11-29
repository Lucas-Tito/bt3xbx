#!/usr/bin/env python3
"""Cria um BT4 modificado sintético para as provas da etapa 2b do conversor global, sem nenhum byte do jogo no git.

Uso: sintetico_bt4.py ISO_B14_REV2 SAIDA.iso [--conversor BIBLIOTECA]

Copia a ISO do jogador (nunca a escreve) e troca, na cópia, só bytes dentro das entradas dos volumes, sem mudar o
tamanho de nenhuma (o índice do DBZ4 e os três programas continuam os da B14 Rev2):

- uma entrada de outra posição: um retrato da seleção (bt4_menu_imagem) recebe os bytes de outro retrato do mesmo
  tamanho (LEGADO_BE pela receita da outra posição);
- um byte mudado em entradas de formato conhecido que os roteiros do BT4 carregam (o hud, o menu do duelo, a seleção,
  um retrato, o comum 1): cada uma fica com um byte trocado num ponto em que a receita ainda converte e só aquele
  byte (ou a palavra dele) muda na saída, o que a deixa crua para a conversão na carga (CRU_LE);
- um byte mudado numa entrada sem leitor (o roteiro do modo online): OPACO e diferente da base.

Escreve SAIDA.iso.json com cada troca (caminho, deslocamento, o que se espera), para o conferidor. A escolha do byte
é feita aqui, por tentativa, com a mesma biblioteca do conversor; a lista fica no json, não no repositório.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402
import imagem_bt4 as im  # noqa: E402

# Entradas que os roteiros do BT4 da 1.2.0 (menu, duelo, equipe) abrem; a seleção e o retrato do Goku (personagem 0,
# 0x71C) aparecem no duelo. O comum 1 e o hud abrem no boot e na luta.
# Os menus com BPE (o 00448 do duelo) não servem: um byte no fluxo comprimido muda o conteúdo inteiro; ficam de fora
# as que não têm um byte trocável (só aviso), mas pelo menos três têm de ter.
BYTE_MUDADO = ('pzs4us1/00005.bin', 'pzs4us1/00001.bin', 'pzs4us1/00002.bin', 'pzs4us1/01820.bin',
               'pzs4us1/00448.bin')
SEM_LEITOR = 'pzs4us1/00478.bin'
FRACOES = (0.9, 0.8, 0.7, 0.6, 0.5, 0.95, 0.4, 0.3)


def diferencas(a, b):
    return [i for i in range(len(a)) if a[i] != b[i]]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso', type=Path)
    p.add_argument('saida', type=Path)
    p.add_argument('--conversor', type=Path)
    a = p.parse_args()
    if a.saida.exists():
        raise SystemExit('a saída já existe')
    origem = im.Origem(a.iso)
    iso = im.Iso9660(origem)
    blobs = im.identificar_revisao(iso)
    volumes = im.Volumes(iso, blobs['BIN/DBZ4.BIN'])

    def ler(rel):
        pos, n = volumes.entrada(rel)
        return origem.ler(pos, n)

    fim = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
    trocas = []
    with tempfile.TemporaryDirectory(prefix='sintetico-bt4-') as tmp:
        lib = a.conversor or Path(tmp)/'conv.so'
        if not a.conversor:
            censo.construir(lib)
        cv = censo.Conversor(Path(lib))
        # Outra posição: dois retratos do mesmo tamanho e bytes diferentes (0x71C + personagem; o primeiro par).
        retratos = [f'pzs4us1/{i:05d}.bin' for i in range(1819, 2069) if f'pzs4us1/{i:05d}.bin' not in BYTE_MUDADO]
        tamanhos = {}
        alvo = None
        for rel in retratos[1:]:
            tam = volumes.entrada(rel)[1]
            if tam in tamanhos and ler(tamanhos[tam]) != ler(rel):
                alvo = (tamanhos[tam], rel)
                break
            tamanhos.setdefault(tam, rel)
        if alvo is None:
            raise SystemExit('nenhum par de retratos do mesmo tamanho')
        fonte, destino = alvo
        trocas.append(dict(caminho=destino, tipo='outra_posicao', base=fonte, esperado='LEGADO_BE',
                           bytes=None))
        # Um byte: o ponto em que a receita ainda converte e a saída muda só ali.
        for rel in BYTE_MUDADO:
            v, i = int(rel[6]), int(rel[8:13])
            bruto = ler(rel)
            formato, estado, _, convertido = censo.decidir_entrada(ler, v, i, fim, cv)
            if estado != 'convertido':
                raise SystemExit(f'{rel}: a base não converte ({estado})')
            corpo, _ = cv.dividir(bruto, formato)
            feito = None
            for f in FRACOES:
                pos = int(len(corpo)*f)
                novo = bytearray(bruto)
                novo[pos] ^= 0x5A
                novo = bytes(novo)
                try:
                    saida, _ = cv.converter(novo, formato, rel)
                except ValueError:
                    continue
                d = diferencas(convertido, saida)
                if d and max(d)-min(d) < 8 and min(d) <= pos+7 and max(d) >= pos-7:
                    feito = pos
                    break
            if feito is None:
                print(f'{rel}: nenhum byte trocável achado; fica como na base', flush=True)
                continue
            trocas.append(dict(caminho=rel, tipo='byte', deslocamento=feito, formato=formato, esperado='CRU_LE'))
        if sum(t['tipo'] == 'byte' for t in trocas) < 3:
            raise SystemExit('menos de três entradas com um byte trocável')
        trocas.append(dict(caminho=SEM_LEITOR, tipo='byte', deslocamento=0, formato=None, esperado='OPACO'))
    a.saida.parent.mkdir(parents=True, exist_ok=True)
    temp = Path(str(a.saida)+'.tmp')
    with open(a.iso, 'rb') as src, open(temp, 'xb') as dst:
        shutil.copyfileobj(src, dst, 8*1024*1024)
    with open(temp, 'r+b') as f:
        for t in trocas:
            pos, tam = volumes.entrada(t['caminho'])
            if t['tipo'] == 'outra_posicao':
                f.seek(pos)
                f.write(ler(t['base']))
            else:
                b = bytearray(ler(t['caminho']))
                b[t['deslocamento']] ^= 0x5A
                f.seek(pos)
                f.write(b)
            f.seek(pos)
            t['sha256'] = hashlib.sha256(f.read(tam)).hexdigest()
        f.flush()
        os.fsync(f.fileno())
    origem.fechar()
    temp.rename(a.saida)
    Path(str(a.saida)+'.json').write_text(json.dumps(trocas, indent=2)+'\n')
    print(json.dumps(trocas, indent=2))
    print(f'sintético: {a.saida}, {len(trocas)} entradas trocadas')


if __name__ == '__main__':
    main()
