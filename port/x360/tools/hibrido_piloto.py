#!/usr/bin/env python3
"""Conferência independente e extração privada do conjunto híbrido do piloto.

Confere cada estado contra o catálogo, cada arquivo contra a receita anterior
ou contra a origem crua, e todas as lacunas byte a byte. Não usa emulador.
"""
import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import subprocess
import tempfile
from types import SimpleNamespace

import convert_iso as iso
import dividir_imagem

RAIZ = iso.RAIZ
CAB, REG, RODAPE = 160, 112, 512
VERSAO = 2  # a decisão por hash (hibrido.h, HB_VERSAO)
AVISO = ('Unsupported ISO detected. This ISO contains modified files that are not part of a verified profile. '
         'They will be loaded through the experimental compatibility path.')


def exigir(ok, msg):
    if not ok:
        raise ValueError(msg)


class Conjunto:
    def __init__(self, caminho):
        self.caminho = Path(caminho)
        self.pos = 0
        self.arqs = []
        if self.caminho.suffix == '.idx':
            # O conjunto do conversor C grava o índice v2 (com o SHA256 lógico); a v1 não serve aqui.
            try:
                versao, self.total, self.limite, tamanhos, self.digest = dividir_imagem.abrir_indice(
                    self.caminho.read_bytes())
            except ValueError as e:
                raise ValueError(f'índice físico inválido: {e}') from None
            exigir(versao == 2, 'índice físico sem o SHA256 lógico (v1)')
            # As partes têm o nome do índice (latino.idx -> latino.000, latino.001), como o partes_nome do iso360.c.
            caminhos = [self.caminho.with_name(f'{self.caminho.stem}.{i:03}') for i in range(len(tamanhos))]
        else:
            self.total = self.caminho.stat().st_size
            self.limite = self.total
            self.digest = None
            caminhos = [self.caminho]
        try:
            for i, p in enumerate(caminhos):
                exigir(p.stat().st_size == min(self.limite, self.total-i*self.limite), 'parte truncada')
                self.arqs.append(p.open('rb'))
        except BaseException:
            self.close()
            raise

    def close(self):
        for f in self.arqs:
            f.close()

    def ler(self, p, n):
        exigir(0 <= p <= self.total and 0 <= n <= self.total-p, 'leitura fora do conjunto')
        saida = bytearray()
        while n:
            i, ofs = divmod(p, self.limite)
            z = min(n, self.limite-ofs)
            self.arqs[i].seek(ofs)
            b = self.arqs[i].read(z)
            exigir(len(b) == z, 'leitura curta da parte')
            saida.extend(b)
            n -= z
            p += z
        return bytes(saida)


def catalogo():
    s = (iso.RAIZ/'port/x360/conv/iso_originais.h').read_text()
    return {int(i): (int(n), bytes(int(x, 16) for x in re.findall(r'0x([0-9a-f]+)', h)))
            for i, n, h in re.findall(r'\{(\d+),(\d+),\{([^}]+)\}\}', s)}


def biblioteca(pasta):
    pasta.mkdir(parents=True, exist_ok=True)
    lib = pasta/'formatos.so'
    fontes = [p for p in sorted((iso.RAIZ/'port/x360/conv').glob('*.c'))
              if p.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run(['gcc', '-std=c89', '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                    *map(str, fontes), '-o', str(lib)], check=True)
    c = C.CDLL(str(lib))
    c.Conv_FormatoDe.argtypes = [C.c_char_p]
    c.Conv_FormatoDe.restype = C.c_char_p
    c.IsoConv_Entrada.argtypes = [C.c_void_p]*4
    c.Hb_Abrir.argtypes = [C.c_void_p, C.c_void_p, C.c_uint, C.c_void_p, C.c_ulonglong]
    return c


CONVERSOR_PRONTO = RAIZ/'port/build'/('conversor.exe' if os.name == 'nt' else 'conversor')


def conversor_c(pasta):
    """O programa C do conversor (pc/conversor.c): o já compilado ao lado do conv_tool (o pacote do conversor de PC
    leva o do zig, conv_linux.sh e conv_windows.sh), ou compilado agora com gcc na árvore."""
    if CONVERSOR_PRONTO.is_file():
        return CONVERSOR_PRONTO
    from preparar_iso_console import preparar
    preparar(pasta/'selo')
    exe = pasta/('conversor.exe' if os.name == 'nt' else 'conversor')
    fontes = [p for p in sorted((RAIZ/'port/x360/conv').glob('*.c'))
              if p.name not in ('conv_tool.c', 'conv_jogo.c')]
    subprocess.run([os.environ.get('CC', 'gcc'), '-std=gnu89', '-O2', '-I'+str(RAIZ/'port/x360/conv'),
                    '-I'+str(pasta/'selo'), str(RAIZ/'port/x360/pc/conversor.c'), *map(str, fontes),
                    '-o', str(exe)], check=True)
    return exe


def converter_iso_hibrida(args):
    """A interface Python reutiliza o núcleo C, inclusive publicação e releitura.
       Seu contrato histórico é uma ISO única; o programa C entrega partes FATX. Se o conjunto cabe numa parte, sai a
       ISO única (args.saida) e a função devolve None; se não cabe (o limite FATX de uma parte, a Latino de 4,38 GB),
       as partes e o índice v2 vão para a pasta de args.saida, que exige o nome público bt3-x360.iso (as partes têm
       nome fixo, bt3-x360.000... e bt3-x360.idx, o que o leitor do 360 procura), e a função devolve os nomes.
    """
    with tempfile.TemporaryDirectory(prefix='bt3-hibrido-', dir=args.saida.absolute().parent) as tmp:
        d = Path(tmp)
        if args.conferir:
            conferir(SimpleNamespace(origem=args.origem, conjunto=args.saida, trabalho=d, extrair=None))
            return None
        exe = conversor_c(d)
        saida = d/'partes'
        saida.mkdir()
        subprocess.run([str(exe), str(args.origem.resolve()), str(saida)], check=True)
        indice = saida/'bt3-x360.idx'
        _, _, _, tamanhos, _ = dividir_imagem.abrir_indice(indice.read_bytes())
        if len(tamanhos) > 1:
            exigir(args.saida.name == 'bt3-x360.iso', 'imagem em partes: a saída tem de se chamar bt3-x360.iso')
            nomes = [f'bt3-x360.{i:03}' for i in range(len(tamanhos))] + ['bt3-x360.idx']
            destino = args.saida.absolute().parent
            exigir(not any(os.path.lexists(destino/n) for n in nomes), 'as partes já existem no destino')
            # O índice por último: sem ele o leitor não vê um conjunto pela metade.
            for n in nomes:
                iso.publicar(saida/n, destino/n)
            return nomes
        c = Conjunto(indice)
        try:
            h = hashlib.sha256()
            destino = d/'bt3-x360.iso'
            with destino.open('xb') as f:
                for pos in range(0, c.total, iso.BLOCO):
                    b = c.ler(pos, min(iso.BLOCO, c.total-pos))
                    f.write(b)
                    h.update(b)
                f.flush()
                os.fsync(f.fileno())
            exigir(h.digest() == c.digest, 'união das partes diverge do núcleo C')
            # A união também é reaberta, antes da publicação do arquivo único.
            with destino.open('rb') as relido:
                exigir(iso.hashes(relido)[1] == h.hexdigest(), 'releitura da ISO única diverge')
        finally:
            c.close()
        iso.publicar(destino, args.saida.absolute())


def decidir(cat, por_hash, formato, p, i, tipo, tam, h):
    """A regra da etapa 2a, escrita à parte do C: (estado, nome da receita, hash em outra posição)."""
    if not tipo:
        return 3, None, False
    if p == 1 and cat.get(i) == (tam, h):
        return 1, f'pzs3us1/{i:05d}.bin', False
    outros = por_hash.get((tam, h), [])
    for j in outros:
        if formato(f'pzs3us1/{j:05d}.bin') == tipo:
            return 1, f'pzs3us1/{j:05d}.bin', True
    return 2, None, bool(outros)


def manifesto(c, formato):
    r = c.ler(c.total-RODAPE, RODAPE)
    magia, v, tamanho, total, origem, n = struct.unpack_from('<16sIIQQI', r)
    exigir(magia == b'BT3HIB-PILOTO'.ljust(16,b'\0') and v == VERSAO and tamanho == RODAPE and total == c.total,
           'rodapé semântico inválido')
    exigir(CAB <= n <= CAB+70000*REG and origem >= 18*2048 and origem % 2048 == 0 and
           c.total == (origem+n+RODAPE+2047)//2048*2048, 'extensão do manifesto inválida')
    b = c.ler(origem, n)
    exigir(hashlib.sha256(b).digest() == r[48:80], 'hash do manifesto inválido')
    exigir(b[:16] == b'BT3HIB-SEMANTICO'.ljust(16,b'\0') and struct.unpack_from('<4I', b, 16)[:2] == (VERSAO, REG),
           'esquema semântico inválido')
    quantos, perfil = struct.unpack_from('<II', b, 24)
    exigir(perfil == 1 and n == CAB+quantos*REG, 'perfil ou contagem inválida')
    cat = catalogo()
    can = b''.join(struct.pack('<II', i, n)+h for i, (n, h) in sorted(cat.items()))
    exigir(hashlib.sha256(can).digest() == b[104:136], 'catálogo diferente')
    exigir(not any(c.ler(origem+n, c.total-RODAPE-origem-n)), 'padding alterado')
    por_hash = {}
    for j, chave in sorted(cat.items()):
        por_hash.setdefault(chave, []).append(j)
    entradas = []
    for k in range(quantos):
        e = b[CAB+k*REG:CAB+(k+1)*REG]
        p, i, pos, tam, estado = struct.unpack_from('<IIQII', e)
        tipo = e[24:48].split(b'\0')[0].decode('ascii')
        nome = f'pzs3us{p}/{i:05d}.bin'
        esperado, receita, outra = decidir(cat, por_hash, formato, p, i, tipo, tam, e[80:112])
        exigir(estado == esperado, f'{nome}: estado incoerente com o catálogo')
        exigir(estado == 1 or e[48:80] == e[80:112], f'{nome}: arquivo cru alterado')
        entradas.append(dict(nome=nome, pos=pos, tam=tam, estado=estado, tipo=tipo, receita=receita, outra=outra,
                             hash=e[48:80].hex(), origem=e[80:112].hex()))
    return b, r, entradas


class Entrada(C.Structure):
    _fields_ = [('pos', C.c_ulonglong), ('tam', C.c_uint), ('nome', C.c_char*32), ('semantica', C.c_uint)]


def conferir(args):
    c = Conjunto(args.conjunto)
    try:
        lib = biblioteca(args.trabalho)
        b, r, entradas = manifesto(c, lambda nome: (lib.Conv_FormatoDe(nome.encode()) or b'').decode())
        descritor = C.create_string_buffer(64)
        exigir(lib.Hb_Abrir(descritor, b, len(b), r, c.total) == 1, 'leitor C recusou manifesto')
        if args.extrair:
            args.extrair.mkdir(parents=True, exist_ok=False)
            (args.extrair/'manifesto.bin').write_bytes(b+r)
        with args.origem.open('rb') as f:
            origem_hash = iso.hashes(f)[1]
            exigir(bytes.fromhex(origem_hash) == b[40:72], 'hash da origem diferente')
            indice = iso.inventario(f)
            nomes = [n for n in indice if n.startswith('pzs3us')]
            exigir([e['nome'] for e in entradas] == nomes, 'enumeração lógica diferente da origem')
            if args.extrair:
                for nome, (pos, n) in indice.items():
                    if nome.startswith('disc/'):
                        p = args.extrair/nome
                        p.parent.mkdir(parents=True, exist_ok=True)
                        p.write_bytes(iso.ler(f, pos, n))
            cursor = 0
            for e in sorted(entradas, key=lambda e: (e['pos'], e['tam'])):
                nome, pos, n = e['nome'], e['pos'], e['tam']
                exigir(indice[nome] == (pos, n), f'{nome}: índice físico diferente')
                tipo = (lib.Conv_FormatoDe(nome.encode()) or b'').decode()
                exigir(tipo == e['tipo'], f'{nome}: tipo diferente do consumidor')
                if not n:
                    continue
                exigir(pos >= cursor, 'sobreposição lógica')
                while cursor < pos:
                    z = min(iso.BLOCO, pos-cursor)
                    exigir(c.ler(cursor, z) == iso.ler(f, cursor, z), 'lacuna ou índice alterado')
                    cursor += z
                original = iso.ler(f, pos, n)
                atual = c.ler(pos, n)
                exigir(hashlib.sha256(original).hexdigest() == e['origem'] and
                       hashlib.sha256(atual).hexdigest() == e['hash'], f'{nome}: hash do arquivo diferente')
                if e['estado'] == 1:
                    entrada = Entrada(pos, n, e['receita'].encode(), 0)
                    saida = C.create_string_buffer(original, n)
                    marcas = C.create_string_buffer(n+1)
                    erro = C.create_string_buffer(240)
                    exigir(lib.IsoConv_Entrada(C.byref(entrada), saida, marcas, erro) == 1,
                           f'{nome}: receita legada recusou o arquivo do catálogo')
                    exigir(atual == saida.raw, f'{nome}: receita legada diferente')
                if e['estado'] != 1:
                    exigir(atual == original, f'{nome}: arquivo cru ou opaco alterado')
                if args.extrair:
                    p = args.extrair/nome
                    p.parent.mkdir(parents=True, exist_ok=True)
                    p.write_bytes(atual)
                cursor = pos+n
            origem_n = struct.unpack_from('<Q', b, 32)[0]
            while cursor < origem_n:
                z = min(iso.BLOCO, origem_n-cursor)
                exigir(c.ler(cursor, z) == iso.ler(f, cursor, z), 'cauda da ISO alterada')
                cursor += z
        sha = hashlib.sha256()
        for p in range(0, c.total, iso.BLOCO):
            sha.update(c.ler(p, min(iso.BLOCO, c.total-p)))
        exigir(c.digest is None or sha.digest() == c.digest, 'hash do conjunto físico diferente')
        resumo = dict(total=c.total, sha256=sha.hexdigest(), arquivos=len(entradas),
                      estados={str(k): sum(e['estado'] == k for e in entradas) for k in (1, 2, 3)},
                      outra_posicao_mesmo_formato=sum(e['estado'] == 1 and e['receita'] != e['nome'] for e in entradas),
                      outra_posicao_outro_formato=sum(e['estado'] == 2 and e['outra'] for e in entradas))
        (args.trabalho/'resumo.json').write_text(json.dumps(resumo, indent=2)+'\n')
        print(json.dumps(resumo), flush=True)
        print('tudo certo', flush=True)
    finally:
        c.close()


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('origem', type=Path)
    p.add_argument('conjunto', type=Path)
    p.add_argument('--trabalho', type=Path, required=True)
    p.add_argument('--extrair', type=Path)
    conferir(p.parse_args())
