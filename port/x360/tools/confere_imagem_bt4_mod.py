#!/usr/bin/env python3
"""Confere uma imagem do BT4 modificado (etapa 2b do conversor global) contra a imagem normal da B14 Rev2, sem
conversor e sem emulador. Nenhum byte do jogo no git: as imagens e as ISOs ficam fora dele.

Uso: confere_imagem_bt4_mod.py ISO_MODIFICADA NORMAL.idx MODIFICADA.idx [--forcada] [--trocas SAIDA.iso.json]
     confere_imagem_bt4_mod.py ... --mutantes TRABALHO   (o mesmo conferidor contra cópias estragadas: tem de falhar)

Confere, byte a byte, por um caminho independente do imagem_bt4.py (só o índice, o rodapé e o manifesto):
- o rodapé com o bit 2 (modificada), cinco arquivos na cauda, os quatro primeiros iguais aos da imagem normal e o
  manifesto pelas regras do leitor (imagem_bt4.ler_manifesto), com as posições contra o índice do DBZ4 desta ISO;
- cada entrada LEGADO_BE igual à entrada da base na imagem normal (a mesma posição, ou a da outra posição); cada
  CRU_LE e OPACO igual à ISO modificada; os SHA256 do manifesto iguais aos bytes;
- tudo fora das entradas LEGADO_BE igual à ISO modificada (diretórios, programas, filmes);
- com --forcada (a modificada forçada sobre a própria B14 Rev2): todas as tipadas LEGADO_BE na mesma posição e o
  volume inteiro igual ao da imagem normal;
- com --trocas: o estado de cada entrada trocada pelo sintetico_bt4.py (ou sintetico_bt4_tam.py) é o esperado.
A ISO modificada pode mudar o tamanho das entradas (frente D): as posições da modificada vêm do DBZ4 dela, e as da base
(para comparar cada LEGADO_BE com a imagem normal) do DBZ4 e do diretório que a própria imagem normal leva.
Sai com 0 e "tudo certo", ou com 1 e a primeira FALHA.
"""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys

AQUI = Path(__file__).resolve().parent
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402
import imagem_bt4 as im  # noqa: E402
from teste_imagem_bt4 import Partes  # noqa: E402

BLOCO = 8*1024*1024
NOMES_ESTADO = {im.LEGADO_BE: 'LEGADO_BE', im.CRU_LE: 'CRU_LE', im.OPACO: 'OPACO'}


class _NaImagem:
    """A ISO de dentro de uma imagem (os primeiros `tamanho` bytes), para o Iso9660 ler o DBZ4 e o diretório dela."""

    def __init__(self, partes, tamanho):
        self.partes, self.tamanho = partes, tamanho

    def ler(self, pos, n):
        if pos+n > self.tamanho:
            raise ValueError('leitura além da ISO da imagem')
        return self.partes.ler(pos, n)


class Falha(Exception):
    pass


def exigir(ok, msg):
    if not ok:
        raise Falha(msg)


def cauda(imagem):
    r = imagem.ler(imagem.total-2048, 2048)
    exigir(r[:16] == im.MAGIA, 'rodapé: magia')
    versao, flags, iso_tam, total, n = struct.unpack_from('<IIQQI', r, 16)
    arquivos = []
    for i in range(n):
        nome, desloc, tam = struct.unpack_from('<32sQI', r, 64+80*i)
        arquivos.append((nome.rstrip(b'\0').decode('ascii'), desloc, tam))
    return r, flags, iso_tam, total, arquivos


def conferir(iso_mod, normal_idx, mod_idx, forcada=False, trocas=None):
    origem = im.Origem(iso_mod)
    normal, mod = Partes(normal_idx), Partes(mod_idx)
    try:
        disco = im.Iso9660(origem)
        blobs = im.identificar_revisao(disco, tamanhos_livres=True)
        volumes = im.Volumes(disco, blobs['BIN/DBZ4.BIN'])
        rn, fn, isn, _, an = cauda(normal)
        rm, fm, ism, totm, am = cauda(mod)
        exigir(fn == 0 and len(an) == 4, 'a imagem normal não é a normal (flags ou cauda)')
        exigir(fm == im.FLAG_MODIFICADA and len(am) == 5 and am[4][0] == im.NOME_MANIFESTO, 'rodapé da modificada')
        exigir(ism == origem.tamanho == disco.setores*2048 and totm == mod.total, 'tamanho da ISO ou total')
        # A geometria da base: o DBZ4 exato da Rev2 que a imagem normal leva.
        disco_base = im.Iso9660(_NaImagem(normal, isn))
        dbz4_base = disco_base.ler_arquivo('/BIN/DBZ4.BIN')
        exigir(hashlib.sha256(dbz4_base).hexdigest() == censo.IDENTIDADE['disc/BIN/DBZ4.BIN'] and
               disco_base.setores == im.SETORES_B14, 'a imagem normal não tem a geometria da B14 Rev2')
        volumes_base = im.Volumes(disco_base, dbz4_base)
        for (nn, dn, tn), (nm, dm, tm) in zip(an, am[:4]):
            exigir(nn == nm and tn == tm and normal.ler(dn, tn) == mod.ler(dm, tm), f'cauda: {nm} difere da normal')
        manifesto = mod.ler(am[4][1], am[4][2])
        exigir(hashlib.sha256(manifesto).digest() == rm[64+80*4+48:64+80*4+80], 'manifesto: SHA256 do rodapé')
        cab, _, regs = im.ler_manifesto(manifesto)
        exigir(cab['origem_tam'] == origem.tamanho, 'manifesto: tamanho da origem')
        contas = collections.Counter()
        legado = []
        for r in regs:
            rel = f"pzs4us{r['volume']}/{r['indice']:05d}.bin"
            pos, tam = volumes.entrada(rel)
            exigir((r['pos'], r['tam']) == (pos, tam), f'{rel}: posição ou tamanho diferente do DBZ4')
            dados = mod.ler(pos, tam)
            exigir(hashlib.sha256(dados).digest() == r['sha'], f'{rel}: SHA256 da imagem')
            exigir(hashlib.sha256(origem.ler(pos, tam)).digest() == r['sha_origem'], f'{rel}: SHA256 da origem')
            contas[r['estado']] += 1
            if r['estado'] == im.LEGADO_BE:
                bv, bi = r['base']
                bpos, btam = volumes_base.entrada(f'pzs4us{bv}/{bi:05d}.bin')
                exigir(btam == tam and normal.ler(bpos, btam) == dados,
                       f'{rel}: LEGADO_BE diferente da entrada {bv}/{bi} da imagem normal')
                contas['outra_posicao'] += (bv, bi) != (r['volume'], r['indice'])
                legado.append((pos, tam))
            else:
                exigir(origem.ler(pos, tam) == dados, f'{rel}: {NOMES_ESTADO[r["estado"]]} diferente da ISO')
            if forcada:
                exigir(r['estado'] == im.OPACO and rel in censo.SEM_LEITOR or
                       r['estado'] == im.LEGADO_BE and r['base'] == (r['volume'], r['indice']),
                       f'{rel}: na forçada sobre a base, estado {r["estado"]} base {r["base"]}')
        # Fora das LEGADO_BE, a imagem é a ISO modificada byte a byte (em blocos, pulando as convertidas).
        legado.sort()
        pos = 0
        for a, t in legado + [(origem.tamanho, 0)]:
            while pos < a:
                n = min(BLOCO, a-pos)
                exigir(mod.ler(pos, n) == origem.ler(pos, n), f'fora das convertidas: diferença em 0x{pos:X}')
                pos += n
            pos = max(pos, a+t)
        if forcada:
            pos = 0
            while pos < origem.tamanho:
                n = min(BLOCO, origem.tamanho-pos)
                exigir(mod.ler(pos, n) == normal.ler(pos, n), f'forçada: volume diferente da normal em 0x{pos:X}')
                pos += n
        if trocas:
            por_rel = {f"pzs4us{r['volume']}/{r['indice']:05d}.bin": r for r in regs}
            for t in json.loads(Path(trocas).read_text()):
                r = por_rel[t['caminho']]
                exigir(NOMES_ESTADO[r['estado']] == t['esperado'], f"{t['caminho']}: estado "
                       f"{NOMES_ESTADO[r['estado']]}, esperado {t['esperado']}")
                if t['tipo'] == 'outra_posicao':
                    bv, bi = r['base']
                    exigir(f'pzs4us{bv}/{bi:05d}.bin' == t['base'], f"{t['caminho']}: base {r['base']}")
                if t['esperado'] == 'CRU_LE':
                    exigir(r['receita'] == t['formato'] and r['corpo'], f"{t['caminho']}: receita {r['receita']}")
        resumo = dict(legado_be=contas[im.LEGADO_BE], cru_le=contas[im.CRU_LE], opaco=contas[im.OPACO],
                      outra_posicao=contas['outra_posicao'], sem_receita=cab['sem_receita'],
                      manifesto_sha256=hashlib.sha256(manifesto).hexdigest())
        return resumo
    finally:
        normal.fechar() if hasattr(normal, 'fechar') else None
        mod.fechar() if hasattr(mod, 'fechar') else None
        origem.fechar()


def mutantes(a, trabalho):
    """Cópias estragadas da imagem modificada (só as partes tocadas são copiadas; o resto por link): o conferidor
    tem de sair com 1 em cada uma."""
    trabalho = Path(trabalho)
    trabalho.mkdir(parents=True, exist_ok=False)
    _, _, regs = im.ler_manifesto(_manifesto(a.modificada))
    legado = next(r for r in regs if r['estado'] == im.LEGADO_BE and r['tam'])
    cru = next((r for r in regs if r['estado'] == im.CRU_LE), None) or \
        next(r for r in regs if r['estado'] == im.OPACO and r['tam'])
    o = im.Origem(a.iso)
    try:
        lba_dbz4 = im.Iso9660(o).achar('/BIN/DBZ4.BIN')[0]
    finally:
        o.fechar()
    casos = [('um byte numa LEGADO_BE', legado['pos']), ('um byte numa crua', cru['pos']),
             ('um byte fora das entradas', 16*2048+100),
             ('um tamanho da tabela do DBZ4', lba_dbz4*2048+0x18BB0+282+2*5)]
    falhou = 0
    for nome, pos in casos:
        d = trabalho/nome.replace(' ', '_')
        d.mkdir()
        base = str(a.modificada)[:-4]
        idx = Path(base+'.idx')
        _, _, parte, tamanhos, _ = __import__('dividir_imagem').abrir_indice(idx.read_bytes())
        for i in range(len(tamanhos)):
            src = Path(f'{base}.{i:03}')
            dst = d/f'bt4-x360.{i:03}'
            if pos // parte == i:
                shutil.copyfile(src, dst)
                with dst.open('r+b') as f:
                    f.seek(pos % parte)
                    b = f.read(1)
                    f.seek(pos % parte)
                    f.write(bytes([b[0] ^ 1]))
            else:
                dst.symlink_to(src.resolve())
        shutil.copyfile(idx, d/'bt4-x360.idx')
        r = subprocess.run([sys.executable, __file__, str(a.iso), str(a.normal), str(d/'bt4-x360.idx')] +
                           (['--forcada'] if a.forcada else []), capture_output=True, text=True)
        print(f'mutante {nome}: saída {r.returncode}; {(r.stdout+r.stderr).strip().splitlines()[-1]}', flush=True)
        falhou += r.returncode == 1 and 'FALHA' in r.stdout+r.stderr
        shutil.rmtree(d)
    return falhou == len(casos)


def _manifesto(idx):
    p = Partes(idx)
    try:
        _, _, _, _, arq = cauda(p)
        return p.ler(arq[4][1], arq[4][2])
    finally:
        p.fechar() if hasattr(p, 'fechar') else None


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('iso', type=Path)
    p.add_argument('normal', type=Path)
    p.add_argument('modificada', type=Path)
    p.add_argument('--forcada', action='store_true')
    p.add_argument('--trocas', type=Path)
    p.add_argument('--mutantes', type=Path, metavar='TRABALHO')
    a = p.parse_args()
    if a.mutantes:
        ok = mutantes(a, a.mutantes)
        print('mutantes: tudo certo, todos recusados' if ok else 'mutantes: FALHA, um mutante passou')
        return 0 if ok else 1
    try:
        r = conferir(a.iso, a.normal, a.modificada, a.forcada, a.trocas)
    except (Falha, ValueError, AssertionError) as e:
        print(f'FALHA: {e}')
        return 1
    print('tudo certo: ' + json.dumps(r))
    return 0


if __name__ == '__main__':
    sys.exit(main())
