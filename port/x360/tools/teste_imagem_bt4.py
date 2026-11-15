#!/usr/bin/env python3
"""Teste do construtor da imagem convertida do BT4 (imagem_bt4.py), sobre a ISO real do jogador.

Sem dados do jogo no git: a ISO e a pasta extraída vêm por argumento e a saída fica em
port/build/bt4-etapas34/imagem-teste/ (fora do git), apagada ao final (logs e resumo ficam).

Prova: recusas sem deixar arquivo (byte do SLUS trocado, ISO truncada, saída existente, modo normal
com pendências), imagem de diagnóstico conferida pelo índice (regiões fora dos volumes iguais à ISO,
cada entrada igual ao `decidir_entrada` sobre a pasta extraída, pendentes cruas, rodapé e cauda) e
mutantes do verificador (rodapé, arquivo da cauda e entrada com um byte trocado).
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib

AQUI = Path(__file__).resolve().parent
RAIZ = AQUI.parents[2]
sys.path.insert(0, str(AQUI))

import bt4_censo_formatos as censo  # noqa: E402
import dividir_imagem  # noqa: E402
import imagem_bt4 as im  # noqa: E402

MIN_LIVRE = 14*1024**3


class Falha(AssertionError):
    pass


def exigir(ok, msg):
    if not ok:
        raise Falha(msg)


class Partes:
    """Leitor lógico das partes pelo índice (formato de docs/x360/formatos/iso-partes.md)."""

    def __init__(self, idx):
        idx = Path(idx)
        b = idx.read_bytes()
        exigir(len(b) >= 40 and b[:16] == dividir_imagem.MAGIA, 'índice: magia')
        _, versao, n, total, nominal, crc = struct.unpack_from('<16sIIQII', b)
        exigir(versao == 1 and 1 <= n <= 16 and len(b) == 40+8*n, 'índice: versão ou tamanho')
        z = bytearray(b)
        struct.pack_into('<I', z, 36, 0)
        exigir(zlib.crc32(bytes(z)) == crc, 'índice: CRC')
        self.total, self.nominal, self.fs = total, nominal, []
        base = str(idx)[:-4]
        for i in range(n):
            tam, zero = struct.unpack_from('<II', b, 40+8*i)
            exigir(zero == 0, 'índice: reserva')
            caminho = Path(f'{base}.{i:03}')
            exigir(caminho.stat().st_size == tam, f'parte {i}: tamanho')
            self.fs.append(open(caminho, 'rb'))
        exigir(sum(os.fstat(f.fileno()).st_size for f in self.fs) == total, 'índice: total')

    def ler(self, pos, n):
        exigir(0 <= pos and pos+n <= self.total, f'leitura fora da imagem em 0x{pos:X}')
        saida = []
        while n:
            i = pos//self.nominal
            ate = min(n, (i+1)*self.nominal-pos)
            saida.append(os.pread(self.fs[i].fileno(), ate, pos-i*self.nominal))
            exigir(len(saida[-1]) == ate, 'leitura curta')
            pos += ate
            n -= ate
        return b''.join(saida)

    def fechar(self):
        for f in self.fs:
            f.close()


def conferir_cauda(p, iso_tamanho, dados, esperado_parcial, contagem=None):
    """Rodapé (CRC, campos) e arquivos da cauda (SHA-256, conteúdo contra a referência). Devolve o rodapé."""
    exigir(p.total % 2048 == 0 and p.total > iso_tamanho, 'imagem sem cauda')
    r = p.ler(p.total-2048, 2048)
    exigir(r[:16] == im.MAGIA, 'rodapé: magia')
    z = bytearray(r)
    struct.pack_into('<I', z, 60, 0)
    exigir(zlib.crc32(bytes(z)) == struct.unpack_from('<I', r, 60)[0], 'rodapé: CRC')
    versao, flags, iso, total, n, conv, cru, vazio, pend = struct.unpack_from('<IIQQIIIII', r, 16)
    exigir(versao == 1, 'rodapé: versão')
    exigir(flags == (1 if esperado_parcial else 0), f'rodapé: flags {flags}')
    exigir(iso == iso_tamanho, 'rodapé: tamanho da ISO')
    exigir(total == p.total, 'rodapé: tamanho total')
    exigir(n == 4, 'rodapé: quantidade de arquivos')
    exigir(not any(r[64+80*n:]), 'rodapé: resto não zerado')
    if contagem is not None:
        exigir((conv, cru, vazio, pend) == contagem, f'rodapé: contagens {(conv, cru, vazio, pend)} != {contagem}')
    pos = iso_tamanho
    ref_json = json.loads((dados/'native-disc.json').read_text())
    for i, nome in enumerate(im.NOMES_CAUDA):
        reg = r[64+80*i:64+80*(i+1)]
        nm, desloc, tam, zero, sha = struct.unpack('<32sQII32s', reg)
        exigir(nm == nome.encode().ljust(32, b'\0'), f'rodapé: nome {i}')
        exigir(desloc == pos and zero == 0, f'rodapé: deslocamento de {nome}')
        conteudo = p.ler(desloc, tam)
        exigir(hashlib.sha256(conteudo).digest() == sha, f'cauda: SHA-256 de {nome}')
        pad = (-tam) % 2048
        exigir(not any(p.ler(desloc+tam, pad)), f'cauda: alinhamento de {nome}')
        pos += tam+pad
        if nome == 'native-disc.json':
            texto = conteudo.decode()
            got = json.loads(texto)
            exigir(got.get('image') == {'version': 1, 'converted': True, 'partial': esperado_parcial},
                   'json: campo image')
            exigir(texto == json.dumps({**ref_json, 'image': got['image']}, indent=2)+'\n',
                   'json: difere do native-disc.json de referência')
        else:
            exigir(conteudo == (dados/nome).read_bytes(), f'cauda: {nome} difere da referência')
    exigir(pos+2048 == p.total, 'cauda: o rodapé não é o último setor')
    return r


def comparar_regioes(p, origem, volumes):
    """Tudo fora das entradas dos volumes é igual à ISO."""
    faixas = sorted(set(pos_tam for v in volumes.desloc for pos_tam in v))
    ref, comparados = 0, 0
    def comp(a, b):
        nonlocal comparados
        while a < b:
            n = min(im.BLOCO, b-a)
            exigir(p.ler(a, n) == origem.ler(a, n), f'região fora das entradas difere em 0x{a:X}')
            a += n
            comparados += n
    for pos, tam in faixas:
        exigir(pos >= ref, 'entradas sobrepostas')
        comp(ref, pos)
        ref = pos+tam
    comp(ref, origem.tamanho)
    return comparados


def comparar_entradas(p, volumes, dados, conversor, fim_modelos, limite=None):
    ler = censo._lerdir(dados)
    contagem = {}
    pendentes = []
    feitos = 0
    for v, n in enumerate(censo.CONTAGENS):
        for i in range(n):
            rel = f'pzs4us{v}/{i:05d}.bin'
            formato, estado, motivo, conv = censo.decidir_entrada(ler, v, i, fim_modelos, conversor,
                                                                       liberadas=frozenset())
            pos, tam = volumes.desloc[v][i]
            # O 00004.bin do volume 1 leva a troca dos ícones do Xbox por cima da conversão do censo.
            esperado = im.trocar_icones(conversor, rel, conv) if estado == 'convertido' else ler(rel)
            exigir(len(esperado) == tam, f'{rel}: tamanho')
            exigir(p.ler(pos, tam) == esperado, f'{rel}: bytes da imagem diferem ({estado})')
            if estado in ('recusado', 'sem_receita'):
                pendentes.append(rel)
            contagem[estado] = contagem.get(estado, 0)+1
            feitos += 1
            if limite and feitos >= limite:
                return contagem, pendentes
    return contagem, pendentes


def sem_arquivos(pasta, esperados=()):
    achados = sorted(x.name for x in pasta.iterdir()) if pasta.exists() else []
    exigir(achados == sorted(esperados), f'arquivos inesperados na saída: {achados}')


class OrigemEstragada(im.Origem):
    def __init__(self, caminho, troca=None, tamanho=None):
        super().__init__(caminho)
        self.troca = troca or {}
        if tamanho is not None:
            self.tamanho = tamanho

    def ler(self, pos, n):
        b = bytearray(super().ler(pos, n))
        for p, v in self.troca.items():
            if pos <= p < pos+n:
                b[p-pos] ^= v
        return bytes(b)


def recusa(nome, origem, pasta, trecho, **kw):
    base = pasta/'neg'/'bt4-x360'
    try:
        im.construir_imagem(origem, base, **kw, log=lambda m: None)
    except ValueError as e:
        exigir(trecho in str(e), f'{nome}: mensagem sem "{trecho}": {e}')
        print(f'  [negativo ok] {nome}: {e}', flush=True)
    else:
        raise Falha(f'{nome}: deveria ter sido recusado')
    exigir(not (pasta/'neg').exists() or not any((pasta/'neg').iterdir()), f'{nome}: deixou arquivo')


def cli_sem_liberadas(*args):
    """O imagem_bt4.py pela linha de comando, com a lista das cinco liberadas da 1.2.0 vazia: o cenário das
    cinco recusas da base, que o modo normal e o diagnóstico daqui provam. O modo normal com a lista da release
    (imagem inteira, 0 pendências) só se prova com a ISO inteira, na rodada própria."""
    codigo = ("import sys; sys.path.insert(0, %r); import bt4_censo_formatos as c; "
              "c.LIBERADAS_TESTE = frozenset(); import imagem_bt4 as m; "
              "sys.argv = ['imagem_bt4.py'] + sys.argv[1:]; raise SystemExit(m.main())" % str(AQUI))
    return subprocess.run([sys.executable, '-c', codigo, *map(str, args)], capture_output=True, text=True)


def main():
    pa = argparse.ArgumentParser(description=__doc__)
    pa.add_argument('--iso', type=Path, default=Path('/srv/bt3/dados/iso/bt4-b14rev2-eng.iso'))
    pa.add_argument('--dados', type=Path, default=Path('/home/codex/bt4-tagteam-dados'))
    pa.add_argument('--pasta', type=Path, default=RAIZ/'port/build/bt4-etapas34/imagem-teste')
    pa.add_argument('--manter', action='store_true', help='não apaga a imagem e as partes ao final')
    a = pa.parse_args()
    t0 = time.time()
    pasta = a.pasta
    pasta.mkdir(parents=True, exist_ok=True)
    livre = shutil.disk_usage(pasta).free
    exigir(livre > MIN_LIVRE, f'pouco disco livre: {livre/1024**3:.1f} GiB')
    exigir(not any(pasta.iterdir()), 'a pasta de teste deve estar vazia')
    origem = im.Origem(a.iso)
    resumo = {}
    try:
        print('== negativos rápidos (em memória, sem copiar a ISO)', flush=True)
        iso9660 = im.Iso9660(origem)
        slus_lba = iso9660.achar('/SLUS_219.78')[0]
        recusa('SLUS com um byte trocado', OrigemEstragada(a.iso, {slus_lba*2048+0x1000: 1}), pasta,
               'revisão não suportada', diagnostico=True)
        lba0, ext0, _ = iso9660.achar('/DATA/PZS4US0.AFS')
        corte = (lba0*2048+ext0//2)//2048*2048
        recusa('ISO truncada no meio do volume 0', OrigemEstragada(a.iso, tamanho=corte), pasta,
               'truncada', diagnostico=True)
        recusa('ISO com tamanho fora de setores', OrigemEstragada(a.iso, tamanho=origem.tamanho-1), pasta,
               'setores inteiros', diagnostico=True)
        (pasta/'neg').mkdir()
        (pasta/'neg/bt4-x360.idx').write_bytes(b'x')
        try:
            im.construir_imagem(origem, pasta/'neg/bt4-x360', True, log=lambda m: None)
            raise Falha('saída existente aceita')
        except ValueError as e:
            exigir('já existe' in str(e), f'mensagem: {e}')
            print(f'  [negativo ok] saída existente: {e}', flush=True)
        sem_arquivos(pasta/'neg', ['bt4-x360.idx'])
        (pasta/'neg/bt4-x360.idx').unlink()
        (pasta/'neg/bt4-x360.imagem.tmp').write_bytes(b'x')
        try:
            im.construir_imagem(origem, pasta/'neg/bt4-x360', True, log=lambda m: None)
            raise Falha('temporário existente aceito')
        except ValueError as e:
            exigir('já existe' in str(e), f'mensagem: {e}')
            print(f'  [negativo ok] temporário existente: {e}', flush=True)
        sem_arquivos(pasta/'neg', ['bt4-x360.imagem.tmp'])
        shutil.rmtree(pasta/'neg')

        print('== negativo: modo normal com pendências (CLI, conversão completa)', flush=True)
        ini = time.time()
        r = cli_sem_liberadas(a.iso, pasta/'normal'/'bt4-x360')
        exigir(r.returncode == 1, f'modo normal devia sair com 1, saiu com {r.returncode}')
        exigir('RECUSADO' in r.stderr and r.stderr.count('pzs4us') == 5, 'modo normal: lista de 5 pendências')
        exigir(not (pasta/'normal').exists() or not any((pasta/'normal').iterdir()), 'modo normal deixou arquivo')
        print(r.stderr, end='')
        print(f'  [negativo ok] modo normal recusado em {time.time()-ini:.0f} s, sem arquivo', flush=True)
        resumo['normal_segundos'] = round(time.time()-ini)

        print('== positivo: --diagnostico (CLI)', flush=True)
        base = pasta/'diag'/'bt4-x360'
        ini = time.time()
        r = cli_sem_liberadas(a.iso, base, '--diagnostico')
        resumo['construcao_segundos'] = round(time.time()-ini)
        print(r.stdout, r.stderr, sep='', end='', flush=True)
        exigir(r.returncode == 0, f'diagnóstico saiu com {r.returncode}')
        exigir(sorted(x.name for x in base.parent.iterdir()) == ['bt4-x360.000', 'bt4-x360.001', 'bt4-x360.idx'],
               'arquivos da saída: '+str(sorted(x.name for x in base.parent.iterdir())))
        resumo['saida_stdout'] = r.stdout

        print('== conferência pelo índice', flush=True)
        p = Partes(str(base)+'.idx')
        volumes = im.Volumes(iso9660, iso9660.ler_arquivo('/BIN/DBZ4.BIN'))
        ini = time.time()
        n = comparar_regioes(p, origem, volumes)
        print(f'  regiões fora das entradas iguais à ISO: {n} bytes ({time.time()-ini:.0f} s)', flush=True)
        with tempfile.TemporaryDirectory(prefix='bt4-teste-', dir=pasta) as tmp:
            lib = Path(tmp)/'conv.so'
            censo.construir(lib)
            conv = censo.Conversor(lib)
            trajes = censo.trajes_da_tabela((a.dados/'pzs4us1/00003.bin').read_bytes())
            fim = censo.fim_dos_modelos(trajes)
            ini = time.time()
            contagem, pend = comparar_entradas(p, volumes, a.dados, conv, fim)
        resumo['entradas_segundos'] = round(time.time()-ini)
        resumo['contagem'] = contagem
        print(f'  {sum(contagem.values())} entradas conferidas em {time.time()-ini:.0f} s: {contagem}', flush=True)
        exigir(sum(contagem.values()) == sum(censo.CONTAGENS), 'quantidade de entradas')
        exigir(len(pend) == 5 and contagem.get('convertido', 0) > 0, f'pendentes: {pend}')
        print('  pendentes (cruas na imagem): '+', '.join(pend), flush=True)
        esp = (contagem.get('convertido', 0), contagem.get('cru', 0), contagem.get('vazio', 0), 5)
        conferir_cauda(p, origem.tamanho, a.dados, True, esp)
        print('  rodapé e cauda conferem (CRC, SHA-256, roster, tabelas, json, partial=true)', flush=True)
        resumo.update(total=p.total, pendentes=pend, iso=origem.tamanho,
                      partes=[os.fstat(f.fileno()).st_size for f in p.fs])

        print('== mutantes do verificador (devem falhar e depois restaurar)', flush=True)
        def mutar(pos_logica, nome, verificar):
            i = pos_logica//p.nominal
            alvo = Path(f'{base}.{i:03}')
            off = pos_logica-i*p.nominal
            with open(alvo, 'r+b') as f:
                f.seek(off)
                orig_b = f.read(1)
                f.seek(off)
                f.write(bytes([orig_b[0] ^ 0xFF]))
            try:
                try:
                    verificar()
                except Falha as e:
                    print(f'  [mutante visto falhando] {nome}: {e}', flush=True)
                else:
                    raise Falha(f'mutante {nome} NÃO foi detectado')
            finally:
                with open(alvo, 'r+b') as f:
                    f.seek(off)
                    f.write(orig_b)
            verificar()
            print(f'  [restaurado e passando] {nome}', flush=True)
        total = p.total
        mutar(total-2048+24, 'rodapé (tamanho da ISO)', lambda: conferir_cauda(p, origem.tamanho, a.dados, True))
        mutar(total-2048+64+80*1+40, 'rodapé (SHA-256 do roster)',
              lambda: conferir_cauda(p, origem.tamanho, a.dados, True))
        pos_roster = struct.unpack_from('<Q', p.ler(total-2048+64+80, 40), 32)[0]
        mutar(pos_roster+3, 'arquivo da cauda (roster)', lambda: conferir_cauda(p, origem.tamanho, a.dados, True))
        pos0, tam0 = volumes.desloc[0][0]
        def uma_entrada():
            with tempfile.TemporaryDirectory(prefix='bt4-teste-', dir=pasta) as tmp:
                lib = Path(tmp)/'conv.so'
                censo.construir(lib)
                comparar_entradas(p, volumes, a.dados, censo.Conversor(lib), fim, limite=1)
        mutar(pos0+10, 'entrada pzs4us0/00000 (crua)', uma_entrada)
        p.fechar()
        resumo['ok'] = True
    finally:
        origem.fechar()
        resumo['segundos_total'] = round(time.time()-t0)
        (pasta.parent/'imagem-teste-resumo.json').write_text(json.dumps(resumo, indent=2, default=str)+'\n')
        if not a.manter:
            shutil.rmtree(pasta, ignore_errors=True)
    print(f'TESTE OK em {time.time()-t0:.0f} s')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
