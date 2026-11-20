#!/usr/bin/env python3
"""Cria um BT4 modificado sintético que MUDA o tamanho de entradas (frente D do conversor global), sem nenhum byte do
jogo no git.

Uso: sintetico_bt4_tam.py ISO_B14_REV2 SAIDA.iso --variante folga|cresce [--conversor BIBLIOTECA]

Copia a ISO do jogador (nunca a escreve) e refaz os volumes como uma ferramenta de mod: cada entrada trocada tem outro
tamanho, as seguintes do volume andam, o DBZ4 ganha as tabelas de tamanhos novas (só os u16), e o diretório ISO 9660 e
o PVD acompanham. As trocas são entradas que os roteiros `duelo`, `menu` e `equipe` do BT4 abrem:

- pzs4us1/01819 (o retrato do personagem 0) recebe outro retrato de tamanho diferente (LEGADO_BE de outra posição);
- pzs4us2/02250 (o modelo do personagem 0, traje 0) recebe o do traje seguinte, de outro tamanho (LEGADO_BE);
- pzs4us0/50252 (um banco de som do duelo) recebe outro banco de som de outro tamanho (LEGADO_BE);
- comum1, comum2 e hud (pzs4us1/00001, 00002, 00005): um byte trocado num ponto em que a receita ainda converte e
  setores de zeros no fim (CRU_LE, convertidas na carga, com o fim da estrutura antes do último setor).

`folga`: o crescimento cabe na folga do fim de cada volume; a ISO fica com o mesmo tamanho (só o DBZ4 e as posições
dentro dos volumes mudam). `cresce`: o hud ganha 150 setores, o volume 1 passa da folga e a ISO cresce; os volumes 2 e
3, os filmes e os IRX andam. Nenhuma entrada passa do maior tamanho da mesma família na B14 Rev2 (os buffers fixos do
jogo cabem o maior da família). A ponte UDF da ISO fica velha (o conversor e o 360 leem só o ISO 9660).

Escreve SAIDA.iso.json com as trocas (caminho, tipo, base, esperado, formato, tamanhos), no formato do
confere_imagem_bt4_mod.py --trocas. A escolha é feita aqui, com a mesma biblioteca do conversor; a lista fica no json.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import tempfile

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402
import imagem_bt4 as im  # noqa: E402

S = im.SETOR
FRACOES = (0.9, 0.8, 0.7, 0.6, 0.5, 0.95, 0.4, 0.3)
# (caminho, setores de zeros a mais em `folga`, em `cresce`)
ZEROS = (('pzs4us1/00001.bin', 2, 2), ('pzs4us1/00002.bin', 3, 3), ('pzs4us1/00005.bin', 4, 150))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('iso', type=Path)
    p.add_argument('saida', type=Path)
    p.add_argument('--variante', choices=('folga', 'cresce'), required=True)
    p.add_argument('--conversor', type=Path)
    a = p.parse_args()
    if a.saida.exists() or Path(str(a.saida)+'.tmp').exists():
        raise SystemExit('a saída já existe')
    origem = im.Origem(a.iso)
    iso = im.Iso9660(origem)
    blobs = im.identificar_revisao(iso)
    if not im.geometria_da_base(iso, blobs):
        raise SystemExit('a origem tem de ser a B14 Rev2 (DBZ4 e volume da base)')
    dbz4 = bytearray(blobs['BIN/DBZ4.BIN'])
    vols = im.Volumes(iso, bytes(dbz4))

    def ler(rel):
        pos, n = vols.entrada(rel)
        return origem.ler(pos, n)

    def tam(rel):
        return vols.entrada(rel)[1]

    fim = censo.fim_dos_modelos(censo.trajes_da_tabela(ler('pzs4us1/00003.bin')))
    trocas = {}

    def maior_da_familia(rel):
        v, i = int(rel[6]), int(rel[8:13])
        f = censo.receita(v, i, fim)
        return max(tam(f'pzs4us{w}/{j:05d}.bin') for w, n in enumerate(censo.CONTAGENS) for j in range(n)
                   if censo.receita(w, j, fim) == f), f

    def outra_posicao(destino, candidatas):
        teto, formato = maior_da_familia(destino)
        for fonte in candidatas:
            if fonte != destino and tam(fonte) != tam(destino) and tam(fonte) <= teto and ler(fonte) != ler(destino) \
                    and censo.receita(int(fonte[6]), int(fonte[8:13]), fim) == formato:
                trocas[destino] = dict(caminho=destino, tipo='outra_posicao', base=fonte, esperado='LEGADO_BE',
                                       formato=formato, dados=ler(fonte))
                return
        raise SystemExit(f'{destino}: nenhuma entrada de outra posição com outro tamanho')

    outra_posicao('pzs4us1/01819.bin', [f'pzs4us1/{i:05d}.bin' for i in range(1820, 2069)])
    # O traje seguinte do mesmo personagem primeiro (o mod mais comum); senão, outro modelo.
    outra_posicao('pzs4us2/02250.bin', [f'pzs4us2/{i:05d}.bin' for i in [2251] + list(range(2252, 2400))])
    # Um banco de som menor (o buffer do banco da luta tem tamanho fixo).
    menores = sorted((f'pzs4us0/{i:05d}.bin' for i in range(50002, 50502)), key=tam)
    outra_posicao('pzs4us0/50252.bin', [r for r in menores if tam(r) < tam('pzs4us0/50252.bin')][::-1])

    with tempfile.TemporaryDirectory(prefix='sintetico-bt4-tam-') as tmp:
        lib = a.conversor or Path(tmp)/'conv.so'
        if not a.conversor:
            censo.construir(lib)
        cv = censo.Conversor(Path(lib))
        for rel, z_folga, z_cresce in ZEROS:
            v, i = int(rel[6]), int(rel[8:13])
            zeros = z_folga if a.variante == 'folga' else z_cresce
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
                d = [k for k in range(len(saida)) if saida[k] != convertido[k]]
                if d and max(d)-min(d) < 8 and min(d) <= pos+7 and max(d) >= pos-7:
                    feito = (pos, novo+bytes(zeros*S))
                    break
            if feito is None:
                raise SystemExit(f'{rel}: nenhum byte trocável')
            # Com os zeros a mais, a receita tem de converter o mesmo corpo (o fim antes do último setor).
            corpo2, _ = cv.dividir(feito[1], formato)
            if len(corpo2) != len(corpo):
                raise SystemExit(f'{rel}: o corpo mudou com os setores de zeros')
            trocas[rel] = dict(caminho=rel, tipo='byte_e_zeros', deslocamento=feito[0], setores_a_mais=zeros,
                               esperado='CRU_LE', formato=formato, dados=feito[1])

    # Geometria nova: cada volume com as entradas trocadas e as seguintes deslocadas; extensão = max(antiga, usada).
    novos = []
    for v, n in enumerate(censo.CONTAGENS):
        lba, ext, _ = iso.achar(f'/DATA/PZS4US{v}.AFS')
        comp = []
        for i in range(n):
            rel = f'pzs4us{v}/{i:05d}.bin'
            t = trocas.get(rel)
            k = len(t['dados']) if t else tam(rel)
            if k % S:
                raise SystemExit(f'{rel}: tamanho fora de setores')
            comp.append(k//S)
        novos.append((lba, ext, max(ext, sum(comp)*S), comp))
    for v in range(3):
        if novos[v][0]*S+novos[v][1] != novos[v+1][0]*S:
            raise SystemExit('volumes não contíguos na origem')
    delta = [0]
    for _, ext, ext2, _ in novos:
        delta.append(delta[-1]+ext2-ext)
    if a.variante == 'folga' and delta[4]:
        raise SystemExit('a variante folga passou da folga de um volume')
    if a.variante == 'cresce' and not delta[4]:
        raise SystemExit('a variante cresce não passou da folga')
    fim_vol3 = novos[3][0]*S+novos[3][1]

    def nova_lba(lba):
        for v in range(4):
            if lba == novos[v][0]:
                return lba+delta[v]//S
        if lba*S >= fim_vol3:
            return lba+delta[4]//S
        if lba >= novos[0][0]:
            raise SystemExit(f'arquivo dentro de um volume: LBA {lba}')
        return lba

    for v, (base, n) in enumerate(im.DBZ4_TABELAS):
        if dbz4[base+16:base+27] != f'pzs4us{v}.afs'.encode():
            raise SystemExit('DBZ4 fora do formato da B14 Rev2')
        struct.pack_into(f'<{n}H', dbz4, base+282, *novos[v][3])
    lba_dbz4, _, _ = iso.achar('/BIN/DBZ4.BIN')
    temp = Path(str(a.saida)+'.tmp')
    a.saida.parent.mkdir(parents=True, exist_ok=True)
    with open(temp, 'xb') as w:
        def copia(ini, fim_):
            q = ini
            while q < fim_:
                k = min(8 << 20, fim_-q)
                w.write(origem.ler(q, k))
                q += k
        copia(0, novos[0][0]*S)
        for v, (_, _, ext2, comp) in enumerate(novos):
            escrito = 0
            for i in range(len(comp)):
                rel = f'pzs4us{v}/{i:05d}.bin'
                d = trocas[rel]['dados'] if rel in trocas else ler(rel)
                w.write(d)
                escrito += len(d)
            w.write(bytes(ext2-escrito))
        copia(fim_vol3, origem.tamanho)
        total = w.tell()
    if total != origem.tamanho+delta[4]:
        raise SystemExit('tamanho da ISO sintética inesperado')
    with open(temp, 'r+b') as w:
        w.seek(lba_dbz4*S)
        w.write(dbz4)
        pvd = bytearray(origem.ler(16*S, S))
        struct.pack_into('<I', pvd, 80, total//S)
        struct.pack_into('>I', pvd, 84, total//S)
        w.seek(16*S)
        w.write(pvd)

        def anda(lba_dir, tam_dir):
            dados = bytearray(origem.ler(lba_dir*S, (tam_dir+S-1)//S*S))
            q, filhos = 0, []
            while q < tam_dir:
                n = dados[q]
                if n == 0:
                    q = (q//S+1)*S
                    continue
                r = dados[q:q+n]
                nome = r[33:33+r[32]]
                lba, ext = im.duplo(r, 2, 4), im.duplo(r, 10, 4)
                if nome not in (b'\0', b'\1'):
                    if r[25] & 2:
                        filhos.append((lba, ext))
                    else:
                        ext2 = next((novos[v][2] for v in range(4) if lba == novos[v][0]), ext)
                        lba2 = nova_lba(lba)
                        struct.pack_into('<I', dados, q+2, lba2)
                        struct.pack_into('>I', dados, q+6, lba2)
                        struct.pack_into('<I', dados, q+10, ext2)
                        struct.pack_into('>I', dados, q+14, ext2)
                q += n
            w.seek(lba_dir*S)
            w.write(dados)
            for lba, ext in filhos:
                if lba >= novos[0][0]:
                    raise SystemExit('pasta depois dos volumes')
                anda(lba, ext)
        anda(iso.raiz[0], iso.raiz[1])
        w.flush()
        os.fsync(w.fileno())

    # Conferência pelo mesmo leitor ISO 9660 e pelo DBZ4 novo.
    o2 = im.Origem(temp)
    try:
        iso2 = im.Iso9660(o2)
        b2 = im.identificar_revisao(iso2, tamanhos_livres=True)
        vols2 = im.Volumes(iso2, b2['BIN/DBZ4.BIN'])
        if iso2.setores*S != total or im.geometria_da_base(iso2, b2):
            raise SystemExit('PVD ou DBZ4 do sintético inesperado')
        for rel, t in trocas.items():
            if o2.ler(*vols2.entrada(rel)) != t['dados']:
                raise SystemExit(f'{rel}: bytes no sintético diferentes da troca')
        for v, n in enumerate(censo.CONTAGENS):
            for i in (0, n//2, n-1):
                rel = f'pzs4us{v}/{i:05d}.bin'
                if rel not in trocas and o2.ler(*vols2.entrada(rel)) != ler(rel):
                    raise SystemExit(f'{rel}: entrada sem troca diferente da origem')
        for nome in ('/SLUS_219.78', '/BIN/DBZP.BIN', '/SYSTEM.CNF', '/DATA/ZS4USOP.PSS', '/IRX/SOUNDS.IRX'):
            if iso2.ler_arquivo(nome) != iso.ler_arquivo(nome):
                raise SystemExit(f'{nome}: diferente da origem')
    finally:
        o2.fechar()
    origem.fechar()
    temp.rename(a.saida)
    lista = []
    for rel, t in sorted(trocas.items()):
        lista.append(dict({k: v for k, v in t.items() if k != 'dados'}, tam_antes=tam(rel), tam_depois=len(t['dados']),
                          sha256=hashlib.sha256(t['dados']).hexdigest()))
    Path(str(a.saida)+'.json').write_text(json.dumps(lista, indent=2)+'\n')
    print(json.dumps(lista, indent=2))
    print(f'sintético ({a.variante}): {a.saida}, {len(lista)} entradas trocadas, ISO {origem.tamanho} -> {total} bytes '
          f'(PVD {total//S} setores), crescimento por volume {[novos[v][2]-novos[v][1] for v in range(4)]}, '
          f"DBZ4 {hashlib.sha256(b2['BIN/DBZ4.BIN']).hexdigest()}")


if __name__ == '__main__':
    main()
